-- core/lua/ui.lua — mod.ui.native (S5): pages in the game's own Options, drawn with the game's panel, plate and glyphs.
-- Embedded into d3d8.dll; ONE instance shared by every mod (built once by lua_host.c with mem, sym, hook, log).
--
-- Hosts (both use retail's shared config-panel render 0x49c050(slide_x, base_y, row, saving); openrecet
-- docs/findings/title-settings-submenu.md + options-page-hosts.md):
--   title  — title logic 0x49a59e (sim_a), options sub-page 0x9643524 == 2, ramp 0x9643520 (10 = open), modal
--            0x9643548, exit state 0x9643560, cursor 0x9643530 (6 rows); panel from the title render 0x49c644
--   pause  — options logic 0x47fc44 (from the pause update 0x47fa76), cursor dword [0x74b2834 + 4·level 0x74b288c]
--            (5 rows), slide 0x74b2880; panel from 0x48150c (pause render 0x4820ba)
-- Both: hand cursor tween 0x435710(x, y) at (168, 168 + 40·row); SE 0x499519(id) (0x146 move / change).
--
-- With at least one mod page registered the Options page grows a header row (the item_win.tga arrow plate over the
-- panel top): Up from the first row reaches it, Left / Right there switch pages.  On a mod page the host's own
-- logic sees only Button 2 (B: retail closes Options as usual); our rows take Up / Down / Left / Right / Button 1.
-- Everything here is render + menu state: no sim global is written except the pad edges, which are put back
-- right after the host's logic call.
local mem, sym, hook, log, assets, frame = ...
local ffi = require('ffi')
local bit = require('bit')

local N = {}
N.HOSTS = { 'title', 'pause' }

-- ── retail drawing (cdecl / COM vtable via FFI; engine thread inside retail's scene only) ──
local DEV = 0x73dfcbc
local QUAD, FLUSH = ffi.cast('void (__cdecl *)(float *, float *, int *, int)', 0x404efc),
                    ffi.cast('void (__cdecl *)(void)', 0x405354)
local TEXT  = ffi.cast('double (__cdecl *)(float, float, const char *, int, float)', 0x47ca05)
local TEXTC = ffi.cast('void (__cdecl *)(float, float, const char *, int, float)', 0x47d14c)
local TEXTR = ffi.cast('void (__cdecl *)(float, float, const char *, int, float)', 0x47d2db)
local MEAS  = ffi.cast('double (__cdecl *)(const char *, float)', 0x47d0ea)
local HAND_TWEEN, HAND_SET = ffi.cast('void (__cdecl *)(float, float)', 0x435710),
                             ffi.cast('void (__cdecl *)(float, float)', 0x435693)
local SE = ffi.cast('void (__cdecl *)(int)', 0x499519)
-- ctypes made ONCE: a declaration string per ffi.cast mints a new ctype each call and fills LuaJIT's ctype table
local SETTSS = ffi.typeof('long (__stdcall *)(void *, unsigned, unsigned, unsigned)')   -- vtable 63
local SETTEX = ffi.typeof('long (__stdcall *)(void *, unsigned, void *)')               -- vtable 61
local PPV, PPPV, PINT, PVOID = ffi.typeof('void **'), ffi.typeof('void ***'), ffi.typeof('int *'), ffi.typeof('void *')
local COLOROP, MODULATE, MODULATE2X, ADDSIGNED = 1, 4, 5, 8

local function dev() local d = ffi.cast(PPV, DEV)[0]; return d ~= nil and d or nil end
local function vt(d, i, T) return ffi.cast(T, ffi.cast(PPPV, d)[0][i]) end
local function colorop(op) local d = dev(); if d then vt(d, 63, SETTSS)(d, 0, COLOROP, op) end end
local function settex(t) local d = dev(); if d then vt(d, 61, SETTEX)(d, 0, ffi.cast(PVOID, t)) end end
local fdst, fsrc = ffi.new('float[4]'), ffi.new('float[4]')

-- one textured quad from a retail slot {tex, w, h}: dst x, y, w, h (virtual 640×480), src l, t, r, b (texels).
-- A mod's quad is centred in widescreen like a fill (outside anchored()): retail's HUD table keys on the texture, and
-- a mod drawing a retail picture somewhere else (a standee as a face in a menu) must not take that picture's rule.
local anchor_side = nil
function N.quad(slot, x, y, w, h, l, t, r, b, argb)
  if not slot then return false end
  local s = ffi.cast(PINT, slot)
  if s[0] == 0 then return false end
  settex(s[0])
  fdst[0], fdst[1], fdst[2], fdst[3] = x, y, w, h
  fsrc[0], fsrc[1], fsrc[2], fsrc[3] = l, t, r, b
  if not anchor_side then assets.anchor('C') end
  QUAD(fdst, fsrc, s, bit.tobit(argb or 0xffffffff))
  FLUSH()
  if not anchor_side then assets.anchor(nil) end
  return true
end
-- a solid rectangle (no texture: the diffuse colour)
local white = ffi.new('int[4]', 0, 1, 1, 0)
function N.fill(x, y, w, h, argb)
  settex(0)
  fdst[0], fdst[1], fdst[2], fdst[3] = x, y, w, h
  fsrc[0], fsrc[1], fsrc[2], fsrc[3] = 0, 0, 1, 1
  QUAD(fdst, fsrc, white, bit.tobit(argb))
  FLUSH()
end
-- glyph text (ASCII / Shift-JIS).  align 'l' | 'c' (x = centre) | 'r' (x = right edge).  Colours are retail's
-- MODULATE2X pair by default (0xff7f7f7f white-ish, 0xff7f7f00 yellow = selected): `op` = 'x2' (default), 'x1', or
-- 'add' (1.24: ADDSIGNED, the dark ink of retail's paper menus — the guild's rows: grey 0x7f7f7f = the font as drawn).
function N.text(x, y, s, argb, scale, align, op)
  s = tostring(s)
  colorop(op == 'x1' and MODULATE or op == 'add' and ADDSIGNED or MODULATE2X)
  local c = bit.tobit(argb or 0xff7f7f7f)
  if align == 'c' then TEXTC(x, y, s, c, scale or 1) elseif align == 'r' then TEXTR(x, y, s, c, scale or 1)
  else TEXT(x, y, s, c, scale or 1) end
  colorop(MODULATE)
end
function N.measure(s, scale) return tonumber(MEAS(tostring(s), scale or 1)) end
function N.se(id) SE(id or 0x146) end

-- ── painted labels (API 1.12; core/label.c): text as a texture in the style of the game's menu art ──
-- label(text, style) → { slot, w, h } (cached per text + style; nil before the device exists).  style: face (GDI
-- name, default "Arial Black"), px (letter height, virtual pixels), weight, italic, top / bottom (fill gradient,
-- 0xRRGGBB), edge_rgb, edge (width), shadow (offset), fat (0..4: strokes thicker by fat/3 px).  draw_label(l, cx, cy [, argb, scale]) centres it on (cx, cy).
N.STYLE = {
  menu     = { face = 'Comic Sans MS', px = 20, weight = 900, top = 0xfbfdff, bottom = 0x8595d1, edge_rgb = 0x14151c, edge = 2, shadow = 2, fat = 1 },
  menu_sel = { face = 'Comic Sans MS', px = 26, weight = 900, top = 0xfff23c, bottom = 0xff8a00, edge_rgb = 0x2a0a00, edge = 2, shadow = 2, fat = 1 },
}
local labels = {}
function N.label(text, style)
  style = style or N.STYLE.menu
  local key = table.concat({ text, style.face or '', style.px or 0, style.weight or 0, style.top or 0, style.bottom or 0,
                             style.edge_rgb or 0, style.edge or -1, style.shadow or -1, style.italic and 1 or 0, style.fat or 0 }, '|')
  local l = labels[key]
  if l == nil then
    if not dev() then return nil end
    local slot, w, h = assets.label(text, style)
    l = slot and { slot = slot, w = w, h = h } or false
    labels[key] = l
  end
  return l or nil
end
function N.draw_label(l, cx, cy, argb, scale)
  if not l then return false end
  scale = scale or 1
  local w, h = l.w * scale, l.h * scale
  return N.quad(l.slot, cx - w / 2, cy - h / 2, w, h, 0, 0, l.w, l.h, argb)
end

-- ── art (retail textures, by path through the asset layer) ──
local slots = {}
local function slot(path)
  local s = slots[path]
  if s and mem.read_u32(s) ~= 0 then return s end
  s = assets.slot(path)
  slots[path] = s
  return s
end
N.slot = function(path) return slot(path) end
local ART = {   -- texel rects (findings: options-page-hosts.md)
  panel  = { 'bmp/dungeonbord.tga', 0, 0, 320, 360 },
  plate_l = { 'bmp/item_win.tga', 448, 736, 520, 816 },    -- the arrow oval, 3-sliced: left cap with its ◀
  plate_m = { 'bmp/item_win.tga', 520, 736, 616, 816 },
  plate_r = { 'bmp/item_win.tga', 616, 736, 688, 816 },
  oval    = { 'bmp/item_win.tga', 448, 816, 688, 896 },    -- the plain oval (retail's OPTIONS plate)
  arrow_l = { 'bmp/item_win.tga', 488, 766, 508, 782 },
  arrow_r = { 'bmp/item_win.tga', 631, 766, 652, 782 },
  arrow_u = { 'bmp/item_win.tga', 465, 908, 496, 938 },
  arrow_d = { 'bmp/item_win.tga', 530, 908, 561, 938 },
}
function N.art(name, x, y, w, h, argb)
  local a = ART[name]
  if not a then return false end
  return N.quad(slot(a[1]), x, y, w or (a[4] - a[2]), h or (a[5] - a[3]), a[2], a[3], a[4], a[5], argb)
end
-- the panel: retail's 320×360 dungeonbord at any size (stretched; the frame is soft enough)
-- Where retail hasn't loaded it (the shop / dungeon: dungeonbord.tga is a menu texture) a dark translucent box with a
-- gold edge stands in.
function N.panel(x, y, w, h)
  w, h = w or 320, h or 360
  if N.art('panel', x, y, w, h) then return true end
  N.fill(x, y, w, h, 0xb0180c04)
  N.fill(x, y, w, 2, 0xffc89a48); N.fill(x, y + h - 2, w, 2, 0xffc89a48)
  N.fill(x, y, 2, h, 0xffc89a48); N.fill(x + w - 2, y, 2, h, 0xffc89a48)
  return false
end
-- a title plate of width w centred on cx (≥ 160), with the page arrows; text in it
function N.plate(cx, y, w, title, arrows)
  w = math.max(w or 240, 160)
  local x = cx - w / 2
  if arrows ~= false then
    N.art('plate_l', x, y, 72, 80); N.art('plate_m', x + 72, y, w - 144, 80); N.art('plate_r', x + w - 72, y, 72, 80)
  else
    N.art('oval', x, y, w, 80)
  end
  if title then N.text(cx, y + 30, title, 0xff7f7f7f, 1, 'c') end
end
-- a boxed multi-line help text (lines: array of strings) at x, y
function N.help_box(x, y, lines, w, scale)
  scale = scale or 0.8
  local lh = 26 * scale
  w = w or 0
  if w == 0 then for _, l in ipairs(lines) do w = math.max(w, N.measure(l, scale)) end; w = w + 32 end
  N.panel(x, y, w, #lines * lh + 28)
  for i, l in ipairs(lines) do N.text(x + 16, y + 14 + (i - 1) * lh, l, 0xff7f7f7f, scale) end
end
-- ── retail's paper list menu (API 1.24): the Merchants' Guild / Market main menu's look (0x49404b: the item_win.tga
-- panel src (0, 0, 400, 320) at (256, −8); rows 34 px apart in the dark font under ADDSIGNED, the selected one larger
-- (1.0769 vs 0.8615, others 2 px lower); a sparkling "New" badge; the white hand at (328, 84 + 34·row), bobbing as
-- retail's (0x435747: hand.tga src (192, 0, 232, 40), x − 8·sin(t / 10))).  Render only; the mod owns the state.
-- list_menu{rows = {label | {label, new = bool, dim = bool}…}, sel (1-based), open (0..1: the panel slides in from
-- the right), tick (for the bob / sparkle), x, y (panel origin, default 256, −8), title}
local HAND_SLOT = 0x73cc770
function N.hand(x, y, tick)
  return N.quad(HAND_SLOT, x - math.sin((tick or 0) * 0.1) * 8, y - 20, 40, 40, 192, 0, 232, 40, 0xffffffff)
end
function N.list_menu(o)
  local open = math.max(0, math.min(1, o.open or 1))
  local px, py = (o.x or 256) + (1 - open) * (1 - open) * 420, o.y or -8
  local tick = o.tick or 0
  local ok = N.quad(slot('bmp/item_win.tga'), px, py, 400, 320, 0, 0, 400, 320, 0xffffffff)
  if not ok then N.panel(px + 60, py + 40, 300, 60 + 34 * #o.rows) end
  local ink = ok and 'add' or 'x2'
  if o.title then N.text(px + 200, py + 44, o.title, 0xff7f7f7f, 0.7, 'c', ink) end
  for i = #o.rows, 1, -1 do
    local r = o.rows[i]
    local label = type(r) == 'table' and (r.label or r[1]) or r
    local sel = i == o.sel
    local rx, ry = px + 120, py + 72 + (i - 1) * 34 + (o.title and 20 or 0)
    local a = type(r) == 'table' and r.dim and 0x70 or 0xff
    N.text(rx, ry + 12 + (sel and 0 or 2), label, a * 0x1000000 + 0x7f7f7f, sel and 1.0769231 or 0.8615385, 'l', ink)
    if type(r) == 'table' and r.new then
      local sp = math.sin(tick * 0.1)
      local col = 0xff000000 + math.floor(sp * 64 + 191) * 0x10000 + math.floor(sp * 32 + 159) * 0x100 + 0x7f
      N.text(rx - 38, ry + 16, 'New', col, 0.5, 'l', ink)   -- in the margin (retail's sits on the label's corner)
    end
  end
  if o.sel and open >= 1 then N.hand(px + 72, py + 92 + (o.sel - 1) * 34 + (o.title and 20 or 0), tick) end
end
-- a colour swatch (argb) with a frame
function N.swatch(x, y, w, h, argb)
  N.fill(x - 1, y - 1, w + 2, h + 2, 0xff2a1a08)
  N.fill(x, y, w, h, argb)
end

-- ── pages ──
local pages = {}          -- { title, rows, owner }
local st = { page = 0, row = 0, top = 0, header = false, drew = {}, slide = 0, base = 48 }
local VIS, PITCH, HEADER_Y = 6, 40, 88
local SEL, NORM, DIM = 0xff7f7f00, 0xff7f7f7f, 0xff383838

-- page{title=, rows={row...}}; row = { label=, value=fn → string | nil, step=fn(dir), activate=fn, help=string|fn,
-- enabled=fn → bool, swatch=fn → argb | nil (a colour box left of the value), alt=fn (Button 3) }.  The returned
-- page's .draw = fn(slide_x, base_y, row) draws extra art while the page shows (API 1.8).  Returns the page table (rows may be edited later).  `menu`: "options" (title + pause) or
-- "title.options" / "pause.options" (one host only), or "pause" = a page under the pause menu's own "Mods" entry
-- (API 1.12; below).  Any page: .width (panel width, default 320), .on_open = fn() each time the page comes up
-- (rebuild .rows there for a list that follows the game).
function N.page(menu, title, rows, owner)
  local hosts = (menu == 'title.options' and { title = true }) or (menu == 'pause.options' and { pause = true })
             or (menu == 'pause' and { hub = true }) or { title = true, pause = true }
  local p = { title = title, rows = rows or {}, hosts = hosts, owner = owner }
  pages[#pages + 1] = p
  N.install()
  log(('[ui] page "%s" (%d rows) on %s%s%s'):format(title, #p.rows, hosts.title and 'title ' or '', hosts.pause and 'pause ' or '',
      hosts.hub and 'the pause menu' or ''))
  return p
end
-- a value row over a fixed list: values = { v1, v2, ... }, labels = { "...", ... } (default tostring(v)),
-- get() → current value, set(v).  wrap = true cycles.
function N.choice(t)
  local r = { label = t.label, help = t.help, enabled = t.enabled }
  local function idx()
    local cur = t.get()
    for i, v in ipairs(t.values) do if v == cur then return i end end
    return nil
  end
  function r.value()
    local i = idx()
    if not i then return t.unknown or tostring(t.get()) end
    return (t.labels and t.labels[i]) or tostring(t.values[i])
  end
  function r.step(dir)
    local i, n = idx(), #t.values
    if not i then i = dir > 0 and 0 or n + 1 end
    local j = i + dir
    if t.wrap then j = (j - 1) % n + 1 elseif j < 1 or j > n then return false end
    t.set(t.values[j])
    return true
  end
  return r
end
-- a button row (activate on Button 1)
function N.button(t) return { label = t.label, activate = t.activate, help = t.help, enabled = t.enabled, center = t.center } end

local function host_pages(h)
  local t = {}
  for _, p in ipairs(pages) do if p.hosts[h] and not p.hidden then t[#t + 1] = p end end   -- .hidden: off for now
  return t
end

-- ── host specifics ──
local PRESSED, REPEAT = 0x73dddd4, 0x73dddd6
local H = {
  title = { rows = 6, cursor = function() return 0x9643530 end, logic = 'title_logic', open = function()
              return mem.read_i32(0x438b1c0) == 0 and mem.read_i32(0x9643524) == 2 and mem.read_i32(0x9643520) == 10
                 and mem.read_i32(0x9643548) == 0 and (mem.read_i32(0x9643560) or 0) < 2 end },   -- 1 = changed (dirty), 2 / 3 = leaving
  pause = { rows = 5, cursor = function() return 0x74b2834 + 4 * (mem.read_i32(0x74b288c) or 0) end,
            open = function() return (mem.read_i32(0x74b2880) or 0) >= 10 end },
}

local function enabled(r) return not r.enabled or r.enabled() end
local hand_at
local plate_w = { [0] = 240 }   -- header plate width per page (set when drawn): the hand sits at its left end
local cur_w = 320         -- the shown page's panel width (the hand follows its left edge)
local function hand(row)
  local x, y = 168 - (cur_w - 320) / 2, row < 0 and HEADER_Y or 168 + PITCH * (row - st.top)
  if row < 0 then x = math.min(168, 320 - (plate_w[st.page] or 240) / 2 - 26) end
  local k = x * 1000 + y
  if k ~= hand_at then HAND_TWEEN(x, y); hand_at = k end
end
-- a host seen again after a gap = just opened: start on retail's page
local last = {}
local function touch(h)
  local f = frame()
  if f - (last[h] or -100) > 3 then st.page, st.row, st.top, st.header, hand_at, cur_w = 0, 0, 0, false, nil, 320 end
  last[h] = f
end

local function opened(p)
  cur_w = p and p.width or 320
  if p and p.on_open then
    local ok, err = pcall(p.on_open, p)
    if not ok then log('[ui] on_open error: ' .. tostring(err)) end
  end
end

local function clamp_top(n)
  if st.row >= 0 then
    if st.row < st.top then st.top = st.row end
    if st.row > st.top + (st.vis or VIS) - 1 then st.top = st.row - (st.vis or VIS) + 1 end
  end
  if st.top > math.max(0, n - (st.vis or VIS)) then st.top = math.max(0, n - (st.vis or VIS)) end
  if st.top < 0 then st.top = 0 end
end

-- the rows of a mod page: Up / Down move (Up above the first row = -1, the header), Left / Right step, Button 1
-- activates, Button 3 = the row's alt
local function rows_input(p, U, D, L, R, A, C)
  local n = #p.rows
  local r = p.rows[st.row + 1]
  if U then st.row = st.row - 1; SE(0x146)
  elseif D and n > 0 then st.row = (st.row + 1) % n; SE(0x146)
  elseif not r then return
  elseif (L or R) and enabled(r) and r.step then
    local ok, ch = pcall(r.step, R and 1 or -1)
    if not ok then log('[ui] step error: ' .. tostring(ch)) elseif ch ~= false then SE(0x146) end
  elseif C and enabled(r) and r.alt then
    local ok, err = pcall(r.alt)
    if not ok then log('[ui] alt error: ' .. tostring(err)) else SE(0x146) end
  elseif A and enabled(r) then
    local ok, err = true, nil
    if r.activate then ok, err = pcall(r.activate) elseif r.step then ok, err = pcall(r.step, 1) end
    if not ok then log('[ui] activate error: ' .. tostring(err)) else SE(0x143) end
  end
end

-- one tick of our input on host h (called before the host's options logic).  Returns the pressed/repeat words the
-- host logic should see (nil = leave them).
local function input(h)
  local list = host_pages(h)
  if #list == 0 then return nil end
  local pr, rp = mem.read_u16(PRESSED) or 0, mem.read_u16(REPEAT) or 0
  local dirs = bit.bor(pr, rp)
  local U, D, L, R = bit.band(dirs, 4) ~= 0, bit.band(dirs, 8) ~= 0, bit.band(dirs, 2) ~= 0, bit.band(dirs, 1) ~= 0
  -- fresh presses only (no auto-repeat): onto / off the header and page switches, so a held direction stops at the
  -- header instead of repeating through it (retail re-fires a held bit after 12 ticks, then every 4: quirk #44)
  local nU, nD, nL, nR = bit.band(pr, 4) ~= 0, bit.band(pr, 8) ~= 0, bit.band(pr, 2) ~= 0, bit.band(pr, 1) ~= 0
  local A, B, C = bit.band(pr, 0x10) ~= 0, bit.band(pr, 0x20) ~= 0, bit.band(pr, 0x40) ~= 0
  local HS = H[h]
  local npages = #list
  local function switch(dir)
    st.page = (st.page + dir) % (npages + 1)
    st.top = 0
    opened(list[st.page])
    SE(0x146)
    hand(-1)
  end
  if st.page == 0 then   -- retail's own page: only the header row is ours
    local cva = HS.cursor()
    if st.header then
      if nL then switch(-1) elseif nR then switch(1)
      elseif nD then st.header = false; mem.write_i32(cva, 0); st.top = 0; hand(0); SE(0x146)
      elseif nU then st.header = false; mem.write_i32(cva, HS.rows - 1); st.top = 0; hand(HS.rows - 1); SE(0x146)
      end
      if st.page ~= 0 then st.row = -1 end
      return B and 0x20 or 0, 0                      -- the host sees only Button 2 while the hand is on the header
    end
    if U and mem.read_i32(cva) == 0 then
      if not nU then   -- a held Up reaching row 0: stop there (no wrap to the bottom, no header)
        return bit.band(pr, bit.bnot(4)), bit.band(rp, bit.bnot(4))
      end
      st.header = true; hand(-1); SE(0x146)
      return bit.band(pr, bit.bnot(4)), bit.band(rp, bit.bnot(4))
    end
    return nil
  end
  -- a mod page
  local p = list[st.page]
  local n = #p.rows
  if st.row < 0 then
    if nL then switch(-1) elseif nR then switch(1)
    elseif nD and n > 0 then st.row = 0; SE(0x146)
    elseif nU and n > 0 then st.row = n - 1; SE(0x146) end
    if st.page == 0 then   -- back on retail's page: hand on the header, retail's cursor where it was
      st.header = true
    end
  else
    rows_input(p, U and (st.row > 0 or nU), D, L, R, A, C)   -- above the first row = the header (fresh press)
  end
  clamp_top(n)
  hand(st.row)
  return B and 0x20 or 0, 0
end

local function value_of(r)
  if not r.value then return nil end
  local ok, v = pcall(r.value)
  if not ok then return '?' end
  return v
end

-- our page instead of retail's panel (the 0x49c050 call skipped)
local function render_page(h, sx, by)
  local list = host_pages(h)
  local p = list[st.page]
  if not p then return end
  local w0 = p.width or 320
  local x0 = sx + 320 - w0 / 2            -- the panel's left edge; label at +48, value right-aligned at w0 - 40
  local xl, xr = x0 + 48, x0 + w0 - 40
  N.panel(x0, by + 32, w0, 360)
  local n = #p.rows
  st.vis = math.max(1, math.min(p.visible or VIS, VIS))   -- page.visible (1.13): fewer rows, room for a taller help
  for k = 0, st.vis - 1 do
    local i = st.top + k
    local r = p.rows[i + 1]
    if not r then break end
    local y = by + 112 + PITCH * k
    local col = not enabled(r) and DIM or (i == st.row and SEL or NORM)
    if r.center or not r.value then
      N.text(sx + 320, y, r.label, col, 1, 'c')
    else
      local ls = 0.9
      N.text(xl, y, r.label, col, ls)
      local v = value_of(r)
      if v then
        v = tostring(v)
        -- the value shrinks to fit between the label (+ room for the ◀) and the right edge
        local room = xr - (xl + N.measure(r.label, ls) + 30)
        local vs = 0.9
        local w = N.measure(v, vs)
        if w > room and w > 0 then vs = math.max(0.6, vs * room / w); w = N.measure(v, vs) end
        local dy = (0.9 - vs) * 21 * 0.5   -- keep the baseline centred on the row
        N.text(xr, y + dy, v, col, vs, 'r')
        local sw = r.swatch and select(2, pcall(r.swatch))
        if type(sw) == 'number' then N.swatch(xr - w - 22, y + 3, 14, 14, sw); w = w + 20 end
        if i == st.row and enabled(r) and r.step then
          N.art('arrow_l', xr - w - 19, y + 4, 15, 11)
          N.art('arrow_r', xr + 4, y + 4, 15, 11)
        end
      end
    end
  end
  if st.top > 0 then N.art('arrow_u', sx + 304, by + 88, 24, 22) end
  if st.top + st.vis < n then N.art('arrow_d', sx + 304, by + 358, 24, 22) end
  local r = st.row >= 0 and p.rows[st.row + 1]
  local help = r and r.help
  if type(help) == 'function' then local ok, v = pcall(help); help = ok and v or nil end
  if type(help) == 'table' then          -- several lines (1.13): the last one where a single line goes, the others above
    for i, h in ipairs(help) do N.text(sx + 320, by + 338 - (#help - i) * 18, h, NORM, 0.8, 'c') end
  elseif help then N.text(sx + 320, by + 340, help, NORM, 0.7, 'c') end
  if p.draw then   -- the page's own drawing (outside the panel: x < 160 or > 480 is free in the 4:3 view)
    local ok, err = pcall(p.draw, sx, by, st.row)
    if not ok then log('[ui] page draw error: ' .. tostring(err)) end
  end
end

local function render_header(h, sx)
  local list = host_pages(h)
  if #list == 0 then return end
  if st.page == 0 and not st.header then   -- how to reach the pages: a hint under retail's rows
    N.text(sx + 320, 400, 'Up from the top row: more pages', NORM, 0.7, 'c')
  end
  local title = st.page == 0 and 'Options' or list[st.page].title
  local w = math.max(240, N.measure(title, 1) + 150)
  plate_w[st.page] = w
  N.plate(sx + 320, 48, w, title, true)
  if #list > 0 then   -- page dots under the plate
    local cnt = #list + 1
    for i = 0, cnt - 1 do
      N.fill(sx + 320 - cnt * 6 + i * 12 + 2, 118, 6, 6, i == st.page and 0xffe0a020 or 0xff806040)
    end
  end
end

-- ── the pause menu's own entry (API 1.12): pages registered on menu "pause" ──
-- Retail's pause list (0x47f2f6 builds it; openrecet src/scene_pause.c): entry types dword[8] 0x74b2844, count
-- 0x73e154c (7 at most: Status / Items / Equip / Encyclopedia / Options / Save / Exit), cursor 0x74b2878, press
-- animation 0x74b2870 (commits at 15), page slide 0x74b2880 (0..10) + direction 0x74b2884, row pitch 0x5cc678 =
-- (11 − count)·12.  We add ONE entry of type 7 before Exit Game: its label cell in pause.tga ((384 | 544, 281)–
-- (+160, 320)) is transparent, the update 0x47fa76 and the render 0x4820ba dispatch nothing for it, and the nav
-- 0x480614 would close the pause one tick after the press animation — so the commit tick is ours: it opens the
-- slide exactly as retail's own entries do (0x74b2880 = 1, direction 1), and Button 2 closes it the way the
-- Encyclopedia closes (direction 0, animation 0, hand hidden).  Only pause-menu state is written.
local HUB_T = 7
local P_ENT, P_CNT, P_SEL, P_SELA, P_SUB, P_DIR, P_PITCH, P_IDX = 0x74b2844, 0x73e154c, 0x74b2878, 0x74b2870, 0x74b2880,
                                                                    0x74b2884, 0x5cc678, 0x74b288c
local HAND_HIDE = ffi.cast('void (__cdecl *)(void)', 0x435612)
N.pause_label = nil       -- the entry's label; default: the page's title when there is one page, else "Mods"
local function hub_label()
  local list = host_pages('hub')
  return N.pause_label or (#list == 1 and list[1].title) or 'Mods'
end
local function hub_index()         -- the entry's index in retail's list (nil = not there)
  for i = 0, math.min(mem.read_i32(P_CNT) or 0, 8) - 1 do
    if mem.read_i32(P_ENT + 4 * i) == HUB_T then return i end
  end
end
local function hub_selected() return mem.read_i32(P_ENT + 4 * (mem.read_i32(P_SEL) or 0)) == HUB_T end
local function hub_add()           -- after retail's list build
  local n = mem.read_i32(P_CNT) or 0
  if #host_pages('hub') == 0 or n < 1 or n > 7 or hub_index() then return end
  if mem.read_i32(P_ENT + 4 * (n - 1)) ~= 4 then return end      -- Exit Game stays last
  mem.write_i32(P_ENT + 4 * (n - 1), HUB_T)
  mem.write_i32(P_ENT + 4 * n, 4)
  mem.write_i32(P_CNT, n + 1)
  mem.write_i32(P_PITCH, (11 - (n + 1)) * 12)
end
local function hub_open()          -- the press animation's commit tick, instead of retail's nav
  st.page, st.row, st.top, st.header, hand_at = 1, 0, 0, false, nil
  local p = host_pages('hub')[1]
  opened(p)
  if #p.rows == 0 then st.row = -1 end
  mem.write_i32(P_SELA, 15)
  mem.write_i32(P_IDX, 0)
  mem.write_i32(P_SUB, 1); mem.write_i32(P_DIR, 1)
  if st.row >= 0 then HAND_SET(168 - (cur_w - 320) / 2, 168) end
end
local function hub_close()
  mem.write_i32(P_DIR, 0); mem.write_i32(P_SELA, 0)
  HAND_HIDE()
  SE(0x13d)
end
local function hub_input()         -- one tick with the page fully open
  local list = host_pages('hub')
  local n = #list
  local p = list[st.page]
  if not p then hub_close(); return end
  local pr, rp = mem.read_u16(PRESSED) or 0, mem.read_u16(REPEAT) or 0
  local dirs = bit.bor(pr, rp)
  local U, D, L, R = bit.band(dirs, 4) ~= 0, bit.band(dirs, 8) ~= 0, bit.band(dirs, 2) ~= 0, bit.band(dirs, 1) ~= 0
  local nU, nD, nL, nR = bit.band(pr, 4) ~= 0, bit.band(pr, 8) ~= 0, bit.band(pr, 2) ~= 0, bit.band(pr, 1) ~= 0
  local A, B, C = bit.band(pr, 0x10) ~= 0, bit.band(pr, 0x20) ~= 0, bit.band(pr, 0x40) ~= 0
  if B then hub_close(); return end
  local function switch(dir)
    st.page = (st.page - 1 + dir) % n + 1
    st.top = 0
    p = list[st.page]
    opened(p)
    SE(0x146)
  end
  local nrows = #p.rows
  if st.row < 0 then                 -- the header (several pages), or a page with no rows
    if n > 1 and nL then switch(-1) elseif n > 1 and nR then switch(1)
    elseif nD and nrows > 0 then st.row = 0; SE(0x146)
    elseif nU and nrows > 0 then st.row = nrows - 1; SE(0x146) end
  elseif n > 1 then
    rows_input(p, U and (st.row > 0 or nU), D, L, R, A, C)
  else                               -- one page: no header row, Up wraps
    if U and st.row == 0 then st.row = nrows - 1; SE(0x146) else rows_input(p, U, D, L, R, A, C) end
  end
  clamp_top(#p.rows)
  if st.row >= #p.rows then st.row = #p.rows - 1 end
  if st.row < 0 and n == 1 then HAND_HIDE(); hand_at = nil else hand(st.row) end
end
local function hub_render()        -- before the pause render's hand: the entry's label, then the open page
  local i = hub_index()
  if not i then return end
  local sel, sub = mem.read_i32(P_SEL) or 0, mem.read_i32(P_SUB) or 0
  local x, y = (i % 2) * 0x50 + 0x1b0, (mem.read_i32(P_PITCH) or 0) * i + 0x20      -- retail's row position
  local a = 0xff
  if i == sel then
    if sub > 0 then x = (32 - x) * sub / 10 + x; y = (-8 - y) * sub / 10 + y end
  else
    a = 0xff - sub * 0x20
  end
  if a > 0 then
    -- retail's label cell is 160 × 39 at (x − 32, y + 29); ours is painted the same way (white → periwinkle, or
    -- yellow → orange and larger when selected), shrunk to the cell when the text is long
    local l = N.label(hub_label(), i == sel and N.STYLE.menu_sel or N.STYLE.menu)
    if l then
      N.draw_label(l, x + 48, y + 49, bit.bor(bit.lshift(a, 24), 0xffffff), math.min(1, (i == sel and 190 or 156) / l.w))
    else
      N.text(x + 48, y + 38, hub_label(), bit.bor(bit.lshift(a, 24), i == sel and 0x7f7f00 or 0x7f7f7f), 1, 'c')
    end
  end
  if i ~= sel or sub <= 0 then return end
  local list = host_pages('hub')
  local p = list[st.page]
  if not p then return end
  local sx = sub * 64 - 640
  render_page('hub', sx, 48)
  local w = math.max(240, N.measure(p.title, 1) + 150)
  plate_w[st.page] = w
  N.plate(sx + 320, 48, w, p.title, #list > 1)
  if #list > 1 then
    for k = 1, #list do N.fill(sx + 320 - #list * 6 + (k - 1) * 12 + 2, 118, 6, 6, k == st.page and 0xffe0a020 or 0xff806040) end
  end
end
local function guard(name, f, ...)
  local ok, err = pcall(f, ...)
  if not ok then log('[ui] ' .. name .. ' error: ' .. tostring(err)) end
end

-- ── HUD drawing (API 1.12): fn() after the house's 2D pass 0x40c962 (shop, counter, haggle; render only) ──
-- 1.13: on_draw(fn, "map") = after the town map's own render 0x49e3a3 (its markers, before the clock HUD).
-- 1.15: on_draw(fn, "guild") = after the Market / Merchants' Guild scene render 0x494a73 (scene 6: backdrop, menus
-- 0x49404b, item window, bubble, HUD).
-- 1.16: on_draw(fn, "dungeon") = before the dungeon HUD (a pre on 0x40a765's call of 0x407cac at 0x40a9e0: the 3D scene
-- done, 2D states set, minimap / enemy plate / chain counter not drawn yet).
-- 1.20: on_draw(fn, "adventurers") = after the Adventurers' Guild scene render 0x45cc85 (scene 11: portrait, list,
-- bag, dungeon map, floor list).
-- 1.23: on_draw(fn, "place") = after the place scene render 0x45e353 (scene 16: a mod's town place, mod.game.town).
local SITES = { house = 0x40c962, map = 0x49e3a3, guild = 0x494a73, dungeon = { 0x407cac, 0x40a9e0 }, adventurers = 0x45cc85,
                place = 0x45e353 }
local hud = {}
function N.on_draw(fn, where)
  where = where or 'house'
  local target = assert(SITES[where], 'on_draw: where = "house" | "map" | "guild" | "dungeon" | "adventurers" | "place"')
  local only, phase = nil, 'post'
  if type(target) == 'table' then only, phase, target = target[2], 'pre', target[1] end
  local list = hud[where]
  if list then list[#list + 1] = fn return end
  list = { fn }
  hud[where] = list
  local n = 0
  for _, s in ipairs(hook.calls_to(target)) do
    if only and s ~= only then goto next end
    n = n + 1
    hook.callsite(s, { [phase] = function()
      for i = 1, #list do
        local ok, err = pcall(list[i])
        if not ok then log('[ui] on_draw error (handler removed): ' .. tostring(err)); table.remove(list, i); break end
      end
    end })
    ::next::
  end
  log(('[ui] on_draw: %d %s 2D site(s)'):format(n, where))
end

-- anchored(side, fn, ...) (API 1.13): run fn with every quad it draws anchored to the "L" / "R" screen edge in
-- widescreen, as retail's own HUD pieces are (virtual coordinates stay 640×480: x 630 is 10 px from the right edge at
-- any aspect).  The side is put back whatever fn does.
function N.anchored(side, fn, ...)
  local prev = anchor_side
  anchor_side = side
  assets.anchor(side)
  local ok, err = pcall(fn, ...)
  anchor_side = prev
  assets.anchor(prev)
  if not ok then error(err, 0) end
end

-- ── toasts (API 1.13): short lines over the house HUD that fade by themselves (a deal's result, a reminder) ──
-- toast(text | parts [, { ticks = 210, x = 320, y = 96, style = STYLE.toast, id, gap = 14 }]) → the toast.  Painted
-- labels, centred on x, newest at y and older ones pushed up; a toast with the `id` of a live one replaces it.
-- parts = { "text" | { text, style }, … }: several labels on one line, each in its own style, `gap` pixels apart
-- (a headline and its numbers in different colours, with no separator characters).  Drawn in on_draw's passes
-- (shop / counter / haggle, and the town map), one step per drawn game frame; render only.
N.STYLE.toast = { face = 'Comic Sans MS', px = 16, weight = 900, top = 0xffffff, bottom = 0xc9d4ff, edge_rgb = 0x14151c, edge = 2, shadow = 2, fat = 1 }
local toasts, toast_installed = {}, false
local function toast_draw()
  local y, below
  for i = #toasts, 1, -1 do
    local t = toasts[i]
    t.age = t.age + 1
    if t.age > t.ticks then table.remove(toasts, i)
    else
      local a = math.min(1, t.age / 8, (t.ticks - t.age) / 20)
      local argb = bit.bor(bit.lshift(math.floor(a * 255 + 0.5), 24), 0xffffff)
      local ls, w, h = {}, 0, 0
      for k, p in ipairs(t.parts) do
        local l = N.label(p.text, p.style)
        if l then ls[#ls + 1] = l; w = w + l.w; if l.h > h then h = l.h end end
      end
      if #ls ~= #t.parts then                       -- no device yet: plain glyph text
        y = y and y - 20 or t.y
        N.text(t.x, y - 8, t.text, 0xff7f7f7f, 1, 'c')
        below = 20
      else
        w = w + t.gap * (#ls - 1)
        y = y and y - math.floor((h + below) / 2) + 4 or t.y     -- rows overlap by their shadow margins
        local x = t.x - w / 2
        for _, l in ipairs(ls) do N.draw_label(l, x + l.w / 2, y, argb); x = x + l.w + t.gap end
        below = h
      end
    end
  end
end
function N.toast(text, o)
  o = o or {}
  local style = o.style or N.STYLE.toast
  local parts, plain = {}, {}
  if type(text) == 'table' then
    for _, p in ipairs(text) do
      if type(p) == 'table' then parts[#parts + 1] = { text = tostring(p.text or p[1]), style = p.style or p[2] or style }
      else parts[#parts + 1] = { text = tostring(p), style = style } end
      plain[#plain + 1] = parts[#parts].text
    end
  else
    parts[1] = { text = tostring(text), style = style }; plain[1] = parts[1].text
  end
  local t = { text = table.concat(plain, '  '), parts = parts, ticks = o.ticks or 210, x = o.x or 320, y = o.y or 96,
              gap = o.gap or 14, id = o.id, age = 0 }
  if t.id ~= nil then
    for i = #toasts, 1, -1 do if toasts[i].id == t.id then table.remove(toasts, i) end end
  end
  toasts[#toasts + 1] = t
  if not toast_installed then toast_installed = true; N.on_draw(toast_draw); N.on_draw(toast_draw, 'map') end
  return t
end
function N.toasts() return toasts end
-- yes_no(text [, sel]) (API 1.19) — retail's own Yes / No box (0x434def(text, 1, sel): the scroll banner, rows split at
-- <BR>, ≤ 255 bytes; drawn by the HUD tail, the dungeon's included).  yes_no_poll(mask) → nil while it is up, true =
-- Yes, false = No or Button 2 (0x434ed2(1)).  Poll once per tick from on_tick with mask = mod.input.mask() (the buttons
-- the game got this tick): retail's edge word 0x73dddd4 is only live inside its own tick, so the edges are made here
-- from the mask and handed to the poll.  Only where retail polls no box of its own.  yes_no_up() = a box (any) is up.
local BOX_OPEN = ffi.cast('int (__cdecl *)(const char *, int, int)', 0x434def)
local BOX_POLL = ffi.cast('int (__cdecl *)(int)', 0x434ed2)
local box_prev = 0xffff
function N.yes_no(text, sel) box_prev = 0xffff; BOX_OPEN(tostring(text):sub(1, 255), 1, sel or 0) end
function N.yes_no_poll(mask)
  mask = mask or 0
  local edge = bit.band(mask, bit.bnot(box_prev))
  box_prev = mask
  local keep = mem.read_u16(PRESSED) or 0
  mem.write_u16(PRESSED, edge)
  local r = BOX_POLL(1)
  mem.write_u16(PRESSED, keep)
  if r == 1 then return true elseif r == 2 then return false end
  return nil
end
function N.yes_no_up() return (mem.read_i32(0x438af34) or 0) > 0 end

-- ── hooks (installed on the first page) ──
local installed = false
local saved = {}   -- host → { pr, rp } put back after the host's logic call
function N.install()
  if installed then return end
  installed = true
  local function wrap_logic(h, target)
    if not target then log('[ui] ' .. h .. ': logic symbol unverified — no pages there'); return end
    for _, site in ipairs(hook.calls_to(target)) do
      hook.callsite(site, {
        pre = function()
          saved[h] = nil
          if not H[h].open() then return end
          touch(h)
          local ok, pr, rp = pcall(input, h)
          if not ok then log('[ui] input error: ' .. tostring(pr)); return end
          if pr then
            saved[h] = { mem.read_u16(PRESSED), mem.read_u16(REPEAT) }
            mem.write_u16(PRESSED, pr); mem.write_u16(REPEAT, rp)
          end
        end,
        post = function()
          local s = saved[h]
          if s then mem.write_u16(PRESSED, s[1]); mem.write_u16(REPEAT, s[2]); saved[h] = nil end
        end })
    end
  end
  wrap_logic('title', sym.va('title_logic'))
  wrap_logic('pause', 0x47fc44)
  -- the panel render: our page instead of retail's on a mod page; the header after it
  local sites = hook.calls_to(0x49c050)
  for _, site in ipairs(sites) do
    local h = (site >= 0x481500 and site < 0x481580) and 'pause' or 'title'
    hook.callsite(site, {
      pre = function(c)
        touch(h); st.drew[h] = true
        st.slide = mem.read_f32(c.esp) or 0
        st.base = mem.read_f32(c.esp + 4) or 48
        if st.page == 0 and st.header then mem.write_i32(c.esp + 8, -1) end   -- retail's rows unlit while on the header
        if st.page > 0 and #host_pages(h) > 0 then
          c.skip = true
          local ok, err = pcall(render_page, h, st.slide, st.base)
          if not ok then log('[ui] render error: ' .. tostring(err)) end
        end
      end,
      post = function()
        if h == 'pause' and #host_pages(h) > 0 then
          st.drew.pause = false
          local ok, err = pcall(render_header, h, st.slide)
          if not ok then log('[ui] header error: ' .. tostring(err)) end
        end
      end })
  end
  -- title: retail draws its OPTIONS plate after the panel (inside 0x49c644) — our header goes over it after that
  local tr = sym.va('title_render') or 0x49c644
  for _, site in ipairs(hook.calls_to(tr)) do
    hook.callsite(site, { post = function()
      local drew = st.drew.title
      st.drew.title = false
      if drew and #host_pages('title') > 0 and mem.read_i32(0x438b1c0) == 0 and mem.read_i32(0x9643524) == 2 then
        local ok, err = pcall(render_header, 'title', st.slide)
        if not ok then log('[ui] header error: ' .. tostring(err)) end
      end
      -- the loader's line, bottom-left of the title screen (assets.watermark: nil when rml_loader.cfg watermark = 0)
      local w1, w2 = assets.watermark()
      if w1 then
        pcall(N.anchored, 'L', function()
          N.text(8, 452, w1, 0xb07f7f7f, 0.5)
          N.text(8, 464, w2, 0x907f7f7f, 0.5)
        end)
      end
    end })
  end
  -- the pause menu's entry: list build post, the nav's commit tick, the update post, the render's hand pre
  local nhub = 0
  for _, site in ipairs(hook.calls_to(0x47f2f6)) do nhub = nhub + 1; hook.callsite(site, { post = function() guard('hub add', hub_add) end }) end
  for _, site in ipairs(hook.calls_to(0x480614)) do
    nhub = nhub + 1
    hook.callsite(site, { pre = function(c)
      if #host_pages('hub') > 0 and hub_selected() and mem.read_i32(P_SELA) == 14 then
        c.skip = true
        guard('hub open', hub_open)
      end
    end })
  end
  for _, site in ipairs(hook.calls_to(0x47fa76)) do
    nhub = nhub + 1
    hook.callsite(site, { post = function()
      if #host_pages('hub') > 0 and hub_selected() and mem.read_i32(P_SUB) == 10 and mem.read_i32(P_DIR) == 1 then
        guard('hub input', hub_input)
      end
    end })
  end
  for _, site in ipairs(hook.calls_to(0x435747)) do
    if site >= 0x4820ba and site < 0x4820ba + 2455 then
      nhub = nhub + 1
      hook.callsite(site, { pre = function() if #host_pages('hub') > 0 then guard('hub render', hub_render) end end })
    end
  end
  log(('[ui] pause menu entry: %d site(s)'):format(nhub))
  log(('[ui] native pages: hooks on title logic / pause options logic / %d panel site(s) / title render'):format(#sites))
end

function N.state() return { page = st.page, row = st.row, top = st.top, header = st.header, pages = #pages } end
function N.pages() local t = {} for i, p in ipairs(pages) do t[i] = p.title end return t end

return N
