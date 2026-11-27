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
local COLOROP, MODULATE, MODULATE2X = 1, 4, 5

local function dev() local d = ffi.cast(PPV, DEV)[0]; return d ~= nil and d or nil end
local function vt(d, i, T) return ffi.cast(T, ffi.cast(PPPV, d)[0][i]) end
local function colorop(op) local d = dev(); if d then vt(d, 63, SETTSS)(d, 0, COLOROP, op) end end
local function settex(t) local d = dev(); if d then vt(d, 61, SETTEX)(d, 0, ffi.cast(PVOID, t)) end end
local fdst, fsrc = ffi.new('float[4]'), ffi.new('float[4]')

-- one textured quad from a retail slot {tex, w, h}: dst x, y, w, h (virtual 640×480), src l, t, r, b (texels)
function N.quad(slot, x, y, w, h, l, t, r, b, argb)
  if not slot then return false end
  local s = ffi.cast(PINT, slot)
  if s[0] == 0 then return false end
  settex(s[0])
  fdst[0], fdst[1], fdst[2], fdst[3] = x, y, w, h
  fsrc[0], fsrc[1], fsrc[2], fsrc[3] = l, t, r, b
  QUAD(fdst, fsrc, s, bit.tobit(argb or 0xffffffff))
  FLUSH()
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
-- MODULATE2X pair by default (0xff7f7f7f white-ish, 0xff7f7f00 yellow = selected): `op` = 'x2' (default) or 'x1'.
function N.text(x, y, s, argb, scale, align, op)
  s = tostring(s)
  colorop(op == 'x1' and MODULATE or MODULATE2X)
  local c = bit.tobit(argb or 0xff7f7f7f)
  if align == 'c' then TEXTC(x, y, s, c, scale or 1) elseif align == 'r' then TEXTR(x, y, s, c, scale or 1)
  else TEXT(x, y, s, c, scale or 1) end
  colorop(MODULATE)
end
function N.measure(s, scale) return tonumber(MEAS(tostring(s), scale or 1)) end
function N.se(id) SE(id or 0x146) end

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
-- "title.options" / "pause.options" (one host only).
function N.page(menu, title, rows, owner)
  local hosts = (menu == 'title.options' and { title = true }) or (menu == 'pause.options' and { pause = true })
             or { title = true, pause = true }
  local p = { title = title, rows = rows or {}, hosts = hosts, owner = owner }
  pages[#pages + 1] = p
  N.install()
  log(('[ui] page "%s" (%d rows) on %s%s'):format(title, #p.rows, hosts.title and 'title ' or '', hosts.pause and 'pause' or ''))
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
  for _, p in ipairs(pages) do if p.hosts[h] then t[#t + 1] = p end end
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
local function hand(row)
  local x, y = 168, row < 0 and HEADER_Y or 168 + PITCH * (row - st.top)
  if row < 0 then x = math.min(168, 320 - (plate_w[st.page] or 240) / 2 - 26) end
  local k = x * 1000 + y
  if k ~= hand_at then HAND_TWEEN(x, y); hand_at = k end
end
-- a host seen again after a gap = just opened: start on retail's page
local last = {}
local function touch(h)
  local f = frame()
  if f - (last[h] or -100) > 3 then st.page, st.row, st.top, st.header, hand_at = 0, 0, 0, false, nil end
  last[h] = f
end

local function clamp_top(n)
  if st.row >= 0 then
    if st.row < st.top then st.top = st.row end
    if st.row > st.top + VIS - 1 then st.top = st.row - VIS + 1 end
  end
  if st.top > math.max(0, n - VIS) then st.top = math.max(0, n - VIS) end
  if st.top < 0 then st.top = 0 end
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
    if U and (st.row > 0 or nU) then st.row = st.row - 1; SE(0x146)   -- above the first row = the header (fresh press)
    elseif D then st.row = (st.row + 1) % n; SE(0x146)
    elseif (L or R) and enabled(p.rows[st.row + 1]) and p.rows[st.row + 1].step then
      local ok, ch = pcall(p.rows[st.row + 1].step, R and 1 or -1)
      if not ok then log('[ui] step error: ' .. tostring(ch)) elseif ch ~= false then SE(0x146) end
    elseif C and enabled(p.rows[st.row + 1]) and p.rows[st.row + 1].alt then
      local ok, err = pcall(p.rows[st.row + 1].alt)
      if not ok then log('[ui] alt error: ' .. tostring(err)) else SE(0x146) end
    elseif A and enabled(p.rows[st.row + 1]) then
      local r = p.rows[st.row + 1]
      local ok, err = true, nil
      if r.activate then ok, err = pcall(r.activate) elseif r.step then ok, err = pcall(r.step, 1) end
      if not ok then log('[ui] activate error: ' .. tostring(err)) else SE(0x143) end
    end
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
  N.panel(sx + 160, by + 32, 320, 360)
  local n = #p.rows
  for k = 0, VIS - 1 do
    local i = st.top + k
    local r = p.rows[i + 1]
    if not r then break end
    local y = by + 112 + PITCH * k
    local col = not enabled(r) and DIM or (i == st.row and SEL or NORM)
    if r.center or not r.value then
      N.text(sx + 320, y, r.label, col, 1, 'c')
    else
      local ls = 0.9
      N.text(sx + 208, y, r.label, col, ls)
      local v = value_of(r)
      if v then
        v = tostring(v)
        -- the value shrinks to fit between the label (+ room for the ◀) and the right edge
        local room = 440 - (208 + N.measure(r.label, ls) + 30)
        local vs = 0.9
        local w = N.measure(v, vs)
        if w > room and w > 0 then vs = math.max(0.6, vs * room / w); w = N.measure(v, vs) end
        local dy = (0.9 - vs) * 21 * 0.5   -- keep the baseline centred on the row
        N.text(sx + 440, y + dy, v, col, vs, 'r')
        local sw = r.swatch and select(2, pcall(r.swatch))
        if type(sw) == 'number' then N.swatch(sx + 440 - w - 22, y + 3, 14, 14, sw); w = w + 20 end
        if i == st.row and enabled(r) and r.step then
          N.art('arrow_l', sx + 440 - w - 19, y + 4, 15, 11)
          N.art('arrow_r', sx + 444, y + 4, 15, 11)
        end
      end
    end
  end
  if st.top > 0 then N.art('arrow_u', sx + 304, by + 88, 24, 22) end
  if st.top + VIS < n then N.art('arrow_d', sx + 304, by + 358, 24, 22) end
  local r = st.row >= 0 and p.rows[st.row + 1]
  local help = r and r.help
  if type(help) == 'function' then local ok, v = pcall(help); help = ok and v or nil end
  if help then N.text(sx + 320, by + 340, help, NORM, 0.7, 'c') end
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
    end })
  end
  log(('[ui] native pages: hooks on title logic / pause options logic / %d panel site(s) / title render'):format(#sites))
end

function N.state() return { page = st.page, row = st.row, top = st.top, header = st.header, pages = #pages } end
function N.pages() local t = {} for i, p in ipairs(pages) do t[i] = p.title end return t end

return N
