-- core/lua/game.lua — the first mod.game bindings (S2): title, save, scene.  Embedded into d3d8.dll;
-- core/recet_bindings.c registers each builder below as a togglable binding (mod.game.<id>).
-- Every address: docs/ENGINE-MAP.md (evidence tags there) → ../openrecet findings.
-- Builders get (mem, sym, hook, log, cfg_get, cfg_set) and return the binding's API table.  Reads are guarded (nil on bad memory).
local B = {}
local ffi = require('ffi')
local bit = require('bit')
local FN_INT = ffi.typeof('int (*)(void)')
local FN_VOID = ffi.typeof('void (__cdecl *)(void)')   -- once: a declaration string per cast mints a new ctype every call

local STRIDE = 0x2dfc8                       -- one save bank (both arenas)
local SAVE_ARENA, SAVE_HEADER = 0x56e5770, 0xb10   -- save.dat = this arena; banks at +0xb10
local WORK = 0x44e3798                       -- the live working banks (slot 0x438b1e0)

-- ── mod.game.title ── title menu (0x49a43d build, 0x49a324 unlock scan, 0x49b4f4 picker filter) [port]
function B.title(mem, sym)
  local T = {}
  local CODES, COUNT, CURSOR, SUB = 0x9643358, 0x9643510, 0x9643540, 0x9643524
  T.CODE = { NEW_GAME = 0, LOAD = 1, OPTIONS = 2, EXIT = 3, NG_PLUS = 4, NEW_GAME_CLEARED = 5, SURVIVAL = 6,
             ENCYCLOPEDIA = 7, SURVIVAL_SCORE = 8 }
  function T.codes()               -- the current rows (codes), top to bottom
    local t = {}
    for i = 0, (mem.read_i32(COUNT) or 0) - 1 do t[#t + 1] = mem.read_i32(CODES + 4 * i) end
    return t
  end
  function T.cursor() return mem.read_i32(CURSOR) end
  function T.page() return mem.read_i32(SUB) end   -- 0 rows, 1 picker, 2 options, 3 encyclopedia, 4 records
  function T.unlock_mask()          -- retail's scan, run now (bit0 a cleared save, bit1 + a clear item)
    local va = sym.va('title_unlock_mask')
    return va and ffi.cast(FN_INT, va)() or nil
  end
  function T.rebuild()              -- re-run the row build (after changing what it reads)
    local va = sym.va('title_build')
    if va then ffi.cast(FN_INT, va)() end
    return T.codes()
  end
  function T.picker()               -- banks listed by the NG+/Survival picker (0x9643380, count 0x5d1bbc)
    local t = {}
    for i = 0, (mem.read_i32(0x5d1bbc) or 0) - 1 do t[#t + 1] = mem.read_i32(0x9643380 + 4 * i) end
    return t
  end
  return T
end

-- ── mod.game.save ── save.dat arena 0x56e5770 + the live working banks [port / probe]
-- 1.14: the run (which game this is: mod.store's identity), the save pickers' first cursor, the overwrite box.
-- Retail (openrecet probes/mod-loader-s15-save-pickers.md): the pause Save page's cursor starts on the header's
-- last-used slot 0x56e578c (init 0x480614 at press animation 15 on a type-3 entry: cursor 0x74b2834[0x74b288c], top row
-- 0x74b2820[..] = cursor − 2, ≥ 0) — after New Game / New Game + / Survival that is another game's slot; the story
-- ending's picker (0x4808e2 from 0x49db8a, scene 7) keeps whatever cursor it finds (slot 001 in both probes); A on an
-- occupied slot asks "Overwriting file. Are you sure?" (0x434def(text, 1, 0) in the nav 0x47f5bc) whatever game it holds.
function B.save(mem, sym, hook, log, cfg_get, cfg_set, extras)
  local S = {}
  local store = extras and extras.store
  local CUR, TOP, PAGE, PRESS, ENT, SEL = 0x74b2834, 0x74b2820, 0x74b288c, 0x74b2870, 0x74b2844, 0x74b2878
  S.ARENA, S.HEADER, S.STRIDE, S.BANKS = SAVE_ARENA, SAVE_HEADER, STRIDE, 100
  S.CHECKSUM = 0xb7f1                -- dword index; sum of dwords [0, 0xb7f0) (tools/craft_survival_save.py)
  function S.finished() return (mem.read_u16(SAVE_ARENA + 0x18) or 0) ~= 0 end   -- header +0x18
  function S.slot() return mem.read_i32(0x438b1e0) end                           -- active working bank
  function S.bank_va(i) return SAVE_ARENA + SAVE_HEADER + i * STRIDE end          -- in the save.dat arena
  function S.work_va(i) return WORK + (i or S.slot()) * STRIDE end              -- live working copy
  function S.bank(i)                -- a summary of save.dat bank i (nil if out of range)
    if i < 0 or i >= 100 then return nil end
    local b = S.bank_va(i)
    return { index = i, occupied = (mem.read_i32(b + 8) or 0) > 0, gold = mem.read_i32(b + 12),
             game_mode = mem.read_i32(b + 4 * 46937), day = mem.read_i32(b + 4 * 0xb0fb),
             clear_item = (mem.read_u8(0x96432f4 + i) or 0) ~= 0 }
  end
  function S.occupied()
    local t = {}
    for i = 0, 99 do if (mem.read_i32(S.bank_va(i) + 8) or 0) > 0 then t[#t + 1] = i end end
    return t
  end
  function S.last_slot() return mem.read_i32(SAVE_ARENA + 0x1c) end   -- header 0x56e578c: the pickers' first cursor
  function S.free(from)             -- the first empty save slot at or after `from` (default 0), nil if none
    for i = from or 0, 99 do if (mem.read_i32(S.bank_va(i) + 8) or 0) == 0 then return i end end
    return nil
  end
  -- the run: { id, start = 'new' | 'ng_plus' | 'survival' | 'continue' | 'unknown', slot (last loaded / saved, nil
  -- before its first save), slots (every slot it was loaded from or saved into this session) }; nil at the title
  function S.run() return store and store.run() or nil end
  function S.slot_run(i) return store and store.slot_run(i) or nil end       -- the run id kept beside slot i
  function S.same_run(i) return store and store.same_run(i) or false end     -- slot i holds this game
  -- write(slot [, {tag}]) (API 1.17): save this game into `slot` now — retail's own write 0x4905a8 (the working bank
  -- copied in, its checksum, save.dat written), then the mod data beside it (mod.store; `tag` kept in it: tag(slot)).
  -- The header (the pickers' last slot, 0x56e578c) is left alone: Continue still starts from the player's own file.
  -- Engine thread, outside a scene change; a free-roam frame in the house is what retail's own Save page uses.
  local SAVE_WRITE = require('ffi').cast('void (__cdecl *)(int)', 0x4905a8)
  function S.write(slot, opts)
    if type(slot) ~= 'number' or slot < 0 or slot > 99 or not store then return false end
    SAVE_WRITE(slot)
    store.write_slot(slot, opts and opts.tag)
    return true
  end
  function S.tag(i) return store and store.slot_tag and store.slot_tag(i) or nil end
  function S.cursor()               -- the save picker's cursor (pause Save page / the ending's picker)
    return mem.read_i32(CUR + 4 * (mem.read_i32(PAGE) or 0))
  end
  function S.set_cursor(i)          -- move it (and its top row, as retail's init does)
    if type(i) ~= 'number' or i < 0 or i >= 100 then return false end
    local p = mem.read_i32(PAGE) or 0
    mem.write_i32(CUR + 4 * p, i)
    mem.write_i32(TOP + 4 * p, math.max(0, math.min(97, i - 2)))
    return true
  end
  -- on_picker(fn(e)): a save picker opened; e = { where = 'pause' | 'ending', cursor = retail's, run = run() };
  -- return a slot number to start there.  on_overwrite(fn(e)): retail is about to ask "Overwriting file. Are you
  -- sure?"; e = { slot, bank = bank(slot), same_run, where, run }; return { text = 'line 1\nline 2', no = true }
  -- (text: up to 2 lines, ASCII; no = the cursor starts on No).  The first handler (in load order) that answers wins.
  local pickers, overwrites, hooked = {}, {}, false
  local TEXT = ffi.new('char[256]')                -- the box's text while ours is up (retail copies it at the call)
  local function ask(list, e)
    for _, fn in ipairs(list) do
      local ok, r = pcall(fn, e)
      if not ok then log('[save] handler error: ' .. tostring(r))
      elseif r ~= nil then return r end
    end
  end
  local function where() return mem.read_i32(0x438b1c0) == 7 and 'ending' or 'pause' end
  local function picked(w)
    if #pickers == 0 then return end
    local c = S.cursor()
    local r = ask(pickers, { where = w, cursor = c, run = S.run() })
    if type(r) == 'number' and r ~= c and S.set_cursor(r) then
      log(('[save] %s picker: cursor %d → %d'):format(w, c, r))
    end
  end
  local function install()
    if hooked or not hook then return end
    hooked = true
    local n = 0
    for _, site in ipairs(hook.calls_to(0x480614)) do          -- the pause nav; its per-type init runs at press 15
      if hook.callsite(site, { post = function()
        if mem.read_i32(PRESS) == 15 and mem.read_i32(ENT + 4 * (mem.read_i32(SEL) or 0)) == 3 then picked('pause') end
      end }) then n = n + 1 end
    end
    for _, site in ipairs(hook.calls_to(0x4808e2)) do          -- the ending's "Save the game?" Yes
      if hook.callsite(site, { post = function() picked('ending') end }) then n = n + 1 end
    end
    for _, site in ipairs(hook.calls_to(0x434def)) do          -- Yes / No box openers inside the picker nav
      if site >= 0x47f5bc and site < 0x47f5bc + 1171 and hook.callsite(site, { pre = function(c)
        if #overwrites == 0 then return end
        local txt = mem.read_cstr(mem.read_u32(c.esp) or 0, 64) or ''
        if txt:sub(1, 16) ~= 'Overwriting file' then return end
        local slot = S.cursor()
        local r = ask(overwrites, { slot = slot, bank = S.bank(slot), same_run = S.same_run(slot), where = where(),
                                     run = S.run() })
        if type(r) ~= 'table' then return end
        if type(r.text) == 'string' and r.text ~= '' then
          local t = r.text:gsub('\n', '<BR>'):sub(1, 250)
          ffi.copy(TEXT, t)
          mem.write_u32(c.esp, tonumber(ffi.cast('uintptr_t', TEXT)))
        end
        if r.no then mem.write_i32(c.esp + 8, 1) end
        log(('[save] overwrite box on slot %d: %s%s'):format(slot, r.text or '(retail text)', r.no and ', starts on No' or ''))
      end }) then n = n + 1 end
    end
    log(('[save] picker hooks: %d call sites'):format(n))
  end
  function S.on_picker(fn) assert(type(fn) == 'function', 'on_picker(fn)'); pickers[#pickers + 1] = fn; install() end
  function S.on_overwrite(fn) assert(type(fn) == 'function', 'on_overwrite(fn)'); overwrites[#overwrites + 1] = fn; install() end
  function S.checksum(i)            -- (stored, computed) for save.dat bank i
    local b = S.bank_va(i)
    local s = 0
    for k = 0, S.CHECKSUM - 2 do s = (s + mem.read_u32(b + 4 * k)) % 4294967296 end
    return mem.read_u32(b + 4 * S.CHECKSUM), s
  end
  return S
end

-- ── mod.game.scene ── what the game is doing [probe: ../openrecet/tools/drive/vars.json]
function B.scene(mem, sym)
  local C = {}
  local NAMES = { [0] = 'title', [1] = 'game', [2] = 'game_over', [6] = 'town', [8] = 'loading', [9] = 'pause',
                  [11] = 'adventurers_guild' }
  function C.id() return mem.read_i32(0x438b1c0) end
  function C.name() return NAMES[C.id()] or tostring(C.id()) end
  function C.dialog() return (mem.read_i32(0x438b1c8) or 0) ~= 0 end
  function C.mode() return mem.read_i32(0x438cc08) end               -- in-scene mode (0 free roam, 4 customer, 10 counter …)
  function C.stage() return mem.read_i32(0x438b4dc) end              -- < 4 shop stages, >= 4 dungeon
  function C.stage_class() return mem.read_i32(0x438b4e8) end        -- 0 follow, 1 event/cinematic, 2/3 pull-backs
  function C.loading() return (mem.read_i32(0x6a49958) or 0) ~= 0 or (mem.read_i32(0x6a49960) or 0) ~= 0 end
  function C.paused() return C.id() == 9 or (mem.read_i32(0x438b150) or 0) ~= 0 end
  function C.in_cinematic() return C.stage_class() == 1 or C.dialog() end
  function C.submenu() return mem.read_i32(0x438cc04) end            -- 1 = a table's display menu (over cc08 1)
  -- the house free roam with control: cc08 1 (shop closed) / 4 (open), no display menu, dialog, pause or cinematic
  -- stage class.  cc08 0 = the counter's choice list (A at the counter: 1 → 0, counter-move-tables f581) and the
  -- opening prologue; 10 counter menu, 15..18 / 30 Tear's pages, 2 / 3 / 0x17 table + decor editors.
  function C.free_roam()
    local m = C.mode()
    return C.id() == 1 and (m == 1 or m == 4) and (C.submenu() or 0) == 0 and not C.dialog()
           and (C.stage_class() or 0) == 0
  end
  return C
end

-- ── mod.game.options ── retail's own settings: save.dat header fields, edited in place by both Options pages
-- (title 0x49a59e, pause 0x47fc44); written to disk by retail's save (openrecet title-settings-submenu.md) [port]
function B.options(mem, sym)
  local O = {}
  local F = { music = { 0x56e5778, 9 }, sound = { 0x56e5774, 9 }, voice = { 0x56e577c, 9 },
              message_speed = { 0x56e5784, 2 }, skip_unread = { 0x56e5782, 1, 16 } }
  O.FIELDS = F
  function O.get(k)
    local f = F[k]; if not f then return nil end
    return f[3] == 16 and mem.read_u16(f[1]) or mem.read_i32(f[1])
  end
  function O.all() local t = {} for k in pairs(F) do t[k] = O.get(k) end return t end
  function O.max(k) return F[k] and F[k][2] end
  return O
end

-- ── mod.game.camera ── the house camera + mod camera modes in retail's Button-4 cycle [doc + probe]
-- (openrecet docs/findings/house-camera-and-modes.md; ENGINE-MAP "Camera").
-- Retail: the render step 0x45bbf9 calls the pose 0x441c3e (eye 0x73de31c / target 0x73de328, ends with the view
-- build 0x40120c → 0x73de29c), then 0x4424e7 (billboard basis from eye/target).  Pose: eye = target + (sin yaw·R,
-- H, −cos yaw·R), R = 0x438b774 + 0x695ef70, H = 0x438b778 + 0x44e2c70, smoothed 0.2 per call.  The yaw 0x73de39c
-- eases (sim, 0x48b850) toward the target 0x56db060; movement is camera-relative (facing = pad angle − yaw).
-- The mode (bank dword +0x2ce0c, 0 / 2) flips in the house tick 0x48670f on a Button-4 (pad 0x80) edge.
-- Mod modes sit after retail's 2: 0 → 2 → mod 1 → mod 2 … → 0.  The bank dword stays 2 the whole time (saves stay
-- vanilla): entering a mod mode = the press is taken from retail at the cycle point; leaving the last one lets it
-- through (retail 2 → 0).  A mode's pose runs right after retail's (so retail's own pose, its rand() shake and its
-- smoothing all run unchanged) and before the billboard basis.  Hooks are installed on the first add_mode.
function B.camera(mem, sym, hook, log, cfg_get, cfg_set, gfx)
  local C = {}
  local EYE, TGT, YAW, YAW_T, FOV = 0x73de31c, 0x73de328, 0x73de39c, 0x56db060, 0x73de3a0
  local PRESSED, STAGE, STAGE_TYPE, STAGE_CLASS = 0x73dddd4, 0x438b4dc, 0x68dd3fc, 0x438b4e8
  local MODE_OFF = 0x2ce0c                                -- bank dword: retail's camera mode (0 / 2)
  local VIEW = ffi.cast(FN_VOID, 0x40120c)
  local log_ = log or function() end
  local function v3(a) return { mem.read_f32(a), mem.read_f32(a + 4), mem.read_f32(a + 8) } end
  function C.eye() return v3(EYE) end
  function C.target() return v3(TGT) end
  function C.yaw() return mem.read_f32(YAW) end
  function C.yaw_target() return mem.read_f32(YAW_T) end
  function C.fov() return mem.read_f32(FOV) end
  function C.distance() return (mem.read_f32(0x438b774) or 0) + (mem.read_f32(0x695ef70) or 0) end
  function C.height() return (mem.read_f32(0x438b778) or 0) + (mem.read_f32(0x44e2c70) or 0) end
  function C.retail_mode() return mem.read_i32(WORK + (mem.read_i32(0x438b1e0) or 0) * STRIDE + MODE_OFF) end
  function C.stage_type() return mem.read_i32(STAGE_TYPE + 4 * 0x6cf * (mem.read_i32(STAGE) or 0)) end
  -- the house camera is the one retail's mode applies to: game scene, stage view type 0..4
  function C.house()
    local t = C.stage_type()
    return mem.read_i32(0x438b1c0) == 1 and t ~= nil and t >= 0 and t <= 4
  end

  local modes, cur = {}, 0                               -- registered mod modes; 0 = retail's own
  local yaw_off, yaw_base, yaw_ours = 0, nil, nil
  local proj, proj_armed = nil, false                    -- set_projection{…}; armed from the pose post to the 3D pass end
  function C.modes() local t = {} for i, m in ipairs(modes) do t[i] = m.name end return t end
  -- 0 / 2 = retail's; a string = the mod mode in charge (while retail's dword is 2)
  function C.mode() if cur > 0 then return modes[cur].name end return C.retail_mode() end
  -- a mod mode is in charge and the game camera is the free-roam one (no cinematic stage class, house)
  function C.active() return cur > 0 and C.house() and mem.read_i32(STAGE_CLASS) == 0 and C.retail_mode() == 2 end
  -- yaw offset (rad) from retail's own yaw target while the mode is active; retail's ease + camera-relative
  -- movement follow it.  Back to retail's value on leave / during cinematics.
  -- snap = also put the yaw itself there (no 0.0628 rad/tick step: mouse look)
  local yaw_snap = false
  function C.set_yaw_offset(r, snap) yaw_off = r or 0; yaw_snap = snap and true or false end
  function C.yaw_offset() return yaw_off end

  local function call(m, f, ...)
    if m[f] then local ok, e = pcall(m[f], ...); if not ok then log_('[camera] ' .. m.name .. '.' .. f .. ': ' .. tostring(e)) end end
  end
  local function leave()
    if cur == 0 then return end
    local m = modes[cur]; cur = 0
    yaw_off = 0; yaw_snap = false; proj = nil
    if yaw_base and yaw_ours then mem.write_f32(YAW_T, yaw_base) end
    yaw_ours = nil
    call(m, 'on_leave')
  end
  local function enter(i)
    cur = i; yaw_off = 0; yaw_snap = false; proj = nil
    call(modes[i], 'on_enter')
    cfg_set('rml.camera_mode', modes[i].name)
  end
  -- jump straight to a mod mode (nil = back to retail's 2); only while retail's own mode is 2 (the dword isn't ours)
  function C.set_mode(name)
    if name ~= nil and C.retail_mode() ~= 2 then return false end
    leave()
    for i, m in ipairs(modes) do if m.name == name then enter(i); return true end end
    cfg_set('rml.camera_mode', '')
    return name == nil
  end

  -- Button 4 at retail's cycle point (0x486c66 tests the pressed byte; reached after the 0x46f621 call at 0x486c42
  -- when 0x73dddb4 == 0, with 0x48960d in between when 0x438b924 == 0).  true = take the press from retail.
  local function cycle()
    if cur > 0 and C.retail_mode() ~= 2 then leave() end
    if cur == 0 then
      if C.retail_mode() ~= 2 or #modes == 0 then return false end
      enter(1); return true
    end
    local nxt = cur + 1
    leave()
    if nxt <= #modes then enter(nxt); return true end
    cfg_set('rml.camera_mode', '')
    return false
  end
  local pend = false
  local function take() mem.write_u8(PRESSED, bit.band(mem.read_u8(PRESSED), 0x7f)) end

  local scratch = { eye = { 0, 0, 0 }, target = { 0, 0, 0 } }
  local restored = false
  local function sim_pre()
    local scene = mem.read_i32(0x438b1c0)
    if scene ~= 1 then restored = false end              -- title / loading: restore the saved mode once back in
    if cur > 0 and scene == 1 and C.retail_mode() ~= 2 then leave() end
    if cur == 0 and not restored and C.house() and C.retail_mode() == 2 then
      restored = true
      local want = cfg_get('rml.camera_mode')
      if want and want ~= '' then for i, m in ipairs(modes) do if m.name == want then enter(i) end end end
    elseif C.house() then restored = true end
    if cur > 0 then call(modes[cur], 'on_tick', C.active()) end   -- before the yaw: an offset set now applies this tick
    -- yaw: track retail's own target (anything it writes), steer it by the offset while active
    local t = mem.read_f32(YAW_T)
    if yaw_ours == nil or t ~= yaw_ours then yaw_base = t end
    if C.active() and yaw_off ~= 0 then
      local v = yaw_base + yaw_off
      local tau = 2 * math.pi
      v = v - tau * math.floor((v + math.pi) / tau)        -- keep it in [-π, π)
      mem.write_f32(YAW_T, v); yaw_ours = mem.read_f32(YAW_T)
      if yaw_snap then mem.write_f32(YAW, yaw_ours) end
    elseif yaw_ours ~= nil then
      if t == yaw_ours then mem.write_f32(YAW_T, yaw_base) end
      yaw_ours = nil
    end
  end
  -- projection override for the house 3D pass while the mode is active: {hfov = deg (horizontal, at the real aspect) |
  -- fov = deg (vertical), near = n}; applies to the projections into 0x73de2dc with zn 1.0 (the pose step 0x45bc5b +
  -- the 3D passes under 0x459dfd: world / characters / effects, far 350 / 2000 / 1100…).  nil = retail's.
  function C.set_projection(t) proj = t end
  function C.projection() return proj end
  local function persp_pre(ctx)
    if not (proj_armed and proj) then return end
    local a = ctx.esp
    if mem.read_u32(a) ~= 0x73de2dc then return end
    if mem.read_f32(a + 12) ~= 1.0 then return end
    local asp = mem.read_f32(a + 8) or (4 / 3)
    if proj.hfov then
      mem.write_f32(a + 4, 2 * math.atan(math.tan(math.rad(proj.hfov) / 2) / asp))
    elseif proj.fov then
      mem.write_f32(a + 4, math.rad(proj.fov))
    end
    if proj.near then mem.write_f32(a + 12, proj.near) end
  end
  -- per-frame poses for the late view (S10.1): {eye, target, yaw} of the last two rendered frames of a mode with late()
  local fr_old, fr_prev, fr_cur = nil, nil, nil
  local function keep_frame(m)
    if not m or not m.late then fr_old, fr_prev, fr_cur = nil, nil, nil; return end
    fr_old, fr_prev = fr_prev, fr_cur
    fr_cur = { eye = v3(EYE), target = v3(TGT), yaw = mem.read_f32(YAW) }
  end
  local late_p = { eye = { 0, 0, 0 }, target = { 0, 0, 0 } }
  -- per display refresh (interpolated presentation): the active mode's late(p) — p.eye / p.target = the mode's pose at
  -- the picture's moment (u in [0, 1] = between the last two frames, [-1, 0) = the two before), p.yaw = the newest
  -- frame's yaw; edit in place, return true.  The loader builds the view as retail does and puts it on every draw
  -- that used the house view.
  local function late(u)
    if cur == 0 or not fr_prev or not fr_cur or not C.active() then return end
    local m = modes[cur]
    if not m.late then return end
    local a, b, alpha = fr_prev, fr_cur, u
    if u < 0 then
      if not fr_old then return end
      a, b, alpha = fr_old, fr_prev, u + 1
    end
    local e, t = late_p.eye, late_p.target
    for k = 1, 3 do
      e[k] = a.eye[k] + (b.eye[k] - a.eye[k]) * alpha
      t[k] = a.target[k] + (b.target[k] - a.target[k]) * alpha
    end
    late_p.yaw, late_p.alpha = fr_cur.yaw, u
    local ok, apply = pcall(m.late, late_p)
    if not ok then log_('[camera] ' .. m.name .. '.late: ' .. tostring(apply)); return end
    if apply then return e[1], e[2], e[3], t[1], t[2], t[3] end
  end
  local function pose_post()
    proj_armed = false
    if cur == 0 or not C.active() then fr_old, fr_prev, fr_cur = nil, nil, nil; return end
    proj_armed = proj ~= nil
    local m = modes[cur]
    if not m.pose then return end
    local e, t = scratch.eye, scratch.target
    for k = 0, 2 do e[k + 1] = mem.read_f32(EYE + 4 * k); t[k + 1] = mem.read_f32(TGT + 4 * k) end
    scratch.yaw, scratch.R, scratch.H = mem.read_f32(YAW), C.distance(), C.height()
    local ok, apply = pcall(m.pose, scratch)
    if not ok or not apply then
      if not ok then log_('[camera] ' .. m.name .. '.pose: ' .. tostring(apply)) end
      fr_old, fr_prev, fr_cur = nil, nil, nil; return
    end
    for k = 0, 2 do mem.write_f32(EYE + 4 * k, e[k + 1]); mem.write_f32(TGT + 4 * k, t[k + 1]) end
    VIEW()
    keep_frame(m)
  end

  local installed = false
  local function install()
    if installed then return true end
    local function one(target, lo, hi)
      for _, s in ipairs(hook.calls_to(target)) do if s >= lo and s < hi then return s end end
    end
    local s_pose = one(0x441c3e, 0x45bbf9, 0x45bc7f)       -- 0x45bc0b
    local s_gate = one(0x46f621, 0x486c42, 0x486c43)       -- 0x486c42
    local s_mid  = one(0x48960d, 0x486c61, 0x486c62)       -- 0x486c61
    local s_sim  = hook.calls_to(0x4536cb)[1]              -- the loop's sim_a call
    if not (s_pose and s_gate and s_mid and s_sim) then
      log_('[camera] call sites not found — mod camera modes off'); return false
    end
    hook.callsite(s_sim, { pre = sim_pre })
    hook.callsite(s_pose, { post = pose_post })
    if gfx and gfx.interp_view then gfx.interp_view(late) end
    hook.callsite(s_gate, { post = function()
      pend = false
      if mem.read_i32(0x73dddb4) ~= 0 or bit.band(mem.read_u8(PRESSED) or 0, 0x80) == 0 then return end
      if cycle() then
        if mem.read_i32(0x438b924) == 0 then pend = true else take() end
      end
    end })
    hook.callsite(s_mid, { post = function() if pend then pend = false; take() end end })
    -- projection override: every PerspectiveFovRH site (after wide.c's aspect, prio -10); disarmed after the 3D pass
    local np = 0
    for _, s in ipairs(hook.calls_to(0x4a3ee8)) do if hook.callsite(s, { pre = persp_pre }) then np = np + 1 end end
    local s_3d = one(0x459dfd, 0x45bbf9, 0x45bc7f)
    if s_3d then hook.callsite(s_3d, { post = function() proj_armed = false end }) end
    log_(('[camera] projection sites: %d, 3D pass 0x%x'):format(np, s_3d or 0))
    -- the house 2D pass (0x40c962(3, 1, 0), render only): a mode's draw() goes on top (help box, reticle)
    local nd = 0
    for _, s in ipairs(hook.calls_to(0x40c962)) do
      nd = nd + 1
      hook.callsite(s, { post = function()
        if cur > 0 and modes[cur].draw and C.active() then call(modes[cur], 'draw') end
      end })
    end
    installed = true
    log_(('[camera] 2D draw sites: %d'):format(nd))
    log_(('[camera] mod modes: pose post 0x%x, cycle 0x%x/0x%x, sim 0x%x'):format(s_pose, s_gate, s_mid, s_sim))
    return true
  end

  -- add_mode{name, on_enter(), on_leave(), on_tick(active) (each game tick, before the sim), pose(p) → true to apply
  -- (p.eye / p.target {x,y,z} = retail's pose this frame, edit in place; p.yaw, p.R, p.H = retail's yaw / distance /
  -- height), draw() (house 2D pass, render; mod.ui.native drawing), order (cycle position: lower first, default 100;
  -- ties keep registration order), late(p) → true (per display refresh above 60 Hz, S10.1: p.eye / p.target = this
  -- mode's pose lerped between the last two frames at p.alpha, p.yaw = the frame's yaw — re-aim from input that came
  -- in since the tick, e.g. mouse.pending(); render-only)}.
  function C.add_mode(m)
    assert(type(m) == 'table' and m.name, 'add_mode{name=…}')
    if not install() then return false end
    -- the cycle order: m.order (default 100), then registration order (mods load in folder order)
    local at = #modes + 1
    while at > 1 and (modes[at - 1].order or 100) > (m.order or 100) do at = at - 1 end
    if cur >= at then cur = cur + 1 end
    table.insert(modes, at, m)
    log_('[camera] mode added: ' .. m.name .. ' (#' .. at .. ' of ' .. #modes .. ')')
    return true
  end
  -- project(x, y, z) (API 1.16): a world point → the 640×480 virtual screen through retail's own 0x490c78 (the HUD uses
  -- it for the bag-full notice and the enemy plate; the widescreen remap sits on its inner call): sx, sy, in_front.
  -- Call it while the frame renders (the view is rebuilt per frame).  openrecet probes/mod-loader-s17-dungeon-hud.md.
  -- (a C function in mem: an FFI call here broke the Lua stack when retail's inner call re-entered Lua from a hook)
  function C.project(x, y, z)
    local sx, sy, vz = mem.project(x, y, z)
    return sx, sy, vz < 0
  end
  return C
end

-- ── mod.game.party ── Recette (party slot 0): position, facing, hiding her own billboard + shadow [doc + probe]
-- (openrecet docs/findings/house-camera-and-modes.md "Party").  Facing 0x56db05c (rad): she walks along (sin f, cos f);
-- camera-relative movement = pad angle − yaw (pad Up = 0, Right = −π/2), so the camera's forward (−sin yaw, cos yaw)
-- is facing −yaw.  The octant 0x56dab00 follows the facing every tick.
-- Sprite: walker 0x4552d0's party loop calls the billboard leaf 0x45a56f at 0x4564d4 (arg0 = 0x56daae8 + 0x2c·slot);
-- the shadow loop in 0x45aa36 builds each slot's quad at 0x45ae17 (0x40d11b(0x64bd88, colour); ebx = slot) and draws
-- it with DrawPrimitiveUP(TRIANGLESTRIP, 2, buf, 24).  Sprite top: 0x438cedc[char·0x5058] px × scale/100 × 0.03
-- (Recette 114 px → 3.42).
function B.party(mem, sym, hook, log)
  local C = {}
  local log_ = log or function() end
  local POS, FACE, OCT, REC0 = 0x56da1d8, 0x56db05c, 0x56dab00, 0x56daae8
  function C.pos(slot) local a = POS + 12 * (slot or 0) return { mem.read_f32(a), mem.read_f32(a + 4), mem.read_f32(a + 8) } end
  function C.facing() return mem.read_f32(FACE) end
  function C.set_facing(r) mem.write_f32(FACE, r) end
  function C.octant() return mem.read_i32(OCT) end
  function C.sprite_top(slot)   -- world units above the feet
    local idx = mem.read_i32(0x56da1cc + 4 * (slot or 0))
    if not idx or idx < 0 then return nil end
    return (mem.read_i32(0x438cedc + 0x5058 * idx) or 0) * ((mem.read_i32(0x438ced8 + 0x5058 * idx) or 100) / 100) * 0.03
  end
  local hidden, installed, ok = false, false, false
  local alpha = { [0] = 255, 255, 255 }      -- per party slot (API 1.16 set_alpha); 0 = not drawn
  local SETRS = ffi.typeof('long (__stdcall *)(void *, unsigned, unsigned)')    -- IDirect3DDevice8 vtable 50
  local PPV, PPPV = ffi.typeof('void **'), ffi.typeof('void ***')
  local function zwrite(on)
    local d = ffi.cast(PPV, 0x73dfcbc)[0]
    if d == nil then return end
    ffi.cast(SETRS, ffi.cast(PPPV, d)[0][50])(d, 14, on and 1 or 0)        -- D3DRS_ZWRITEENABLE
  end
  local function slot_of(rec) local k = (rec - REC0) / 0x2c return (k >= 0 and k <= 2 and k == math.floor(k)) and k or nil end
  local function eff(k) if k == 0 and hidden then return 0 end return alpha[k] or 255 end
  local zoff = false
  local function install()
    if installed then return ok end
    installed = true
    local function one(target, lo, hi)
      for _, s in ipairs(hook.calls_to(target)) do if s >= lo and s < hi then return s end end
    end
    local s_leaf = one(0x45a56f, 0x4564d4, 0x4564d5)
    local s_glow = one(0x45a56f, 0x4571c7, 0x4571c8)
    local s_shad = one(0x40d11b, 0x45ae17, 0x45ae18)
    if not (s_leaf and s_shad) then log_('[party] call sites not found — hide_self / set_alpha off'); return false end
    -- the billboard: alpha into its colour (retail passes 255 for slots 1..2), depth writes off while translucent (a
    -- faded companion in front of an enemy must not cut the enemy out: enemies are drawn after the party)
    hook.callsite(s_leaf, { pre = function(ctx)
      local k = slot_of(mem.read_u32(ctx.esp) or 0)
      if not k then return end
      local a = eff(k)
      if a >= 255 then return end
      if a <= 0 then ctx.skip = true return end
      local c = mem.read_u32(ctx.esp + 0x10) or 0xffffffff
      local ca = bit.rshift(c, 24)
      mem.write_u32(ctx.esp + 0x10, bit.bor(bit.lshift(math.floor(ca * a / 255), 24), bit.band(c, 0xffffff)))
      zwrite(false); zoff = true
    end, post = function() if zoff then zwrite(true); zoff = false end end })
    if s_glow then      -- Tear's glow (additive ONE / ONE): fade = scale the RGB
      hook.callsite(s_glow, { pre = function(ctx)
        local a = eff(2)
        if a >= 255 then return end
        if a <= 0 then ctx.skip = true return end
        local c = mem.read_u32(ctx.esp + 0x10) or 0
        local r, g, b = bit.band(bit.rshift(c, 16), 255), bit.band(bit.rshift(c, 8), 255), bit.band(c, 255)
        local f = a / 255
        mem.write_u32(ctx.esp + 0x10, bit.bor(bit.band(c, 0xff000000), bit.lshift(math.floor(r * f), 16), bit.lshift(math.floor(g * f), 8), math.floor(b * f)))
        zwrite(false); zoff = true
      end, post = function() if zoff then zwrite(true); zoff = false end end })
    end
    -- the floor shadow (dest × src colour: gray 255 = none): fade = lerp the gray toward 255; hidden = a degenerate strip
    hook.callsite(s_shad, { pre = function(ctx)
      local a = eff(ctx.ebx)
      if a >= 255 or a <= 0 then return end
      local c = mem.read_u32(ctx.esp + 4) or 0
      local g = bit.band(c, 255)
      g = math.floor(g + (255 - g) * (1 - a / 255))
      mem.write_u32(ctx.esp + 4, bit.bor(bit.band(c, 0xff000000), g * 0x10101))
    end, post = function(ctx)
      if eff(ctx.ebx) <= 0 then
        local b = ctx.edi
        for i = 0, 3 do for k = 0, 2 do mem.write_f32(b + 24 * i + 4 * k, 0) end end   -- a degenerate strip
      end
    end })
    ok = true
    log_(('[party] billboard sites: leaf 0x%x, glow %s, shadow 0x%x'):format(s_leaf, s_glow and ('0x%x'):format(s_glow) or 'none', s_shad))
    return true
  end
  -- render only: her billboard + floor shadow are skipped while on (what she does in the sim is untouched)
  function C.hide_self(on)
    if on and not install() then return false end
    hidden = on and true or false
    return true
  end
  -- set_alpha(slot, a) (API 1.16): party slot 0..2 drawn at alpha a (0..255; 0 = not drawn, 255 = as retail), with its
  -- shadow (and Tear's glow) faded alike; render only.  In a dungeon slot 0 = the adventurer, 1 = Recette, 2 = Tear.
  function C.set_alpha(slot, a)
    if slot < 0 or slot > 2 then return false end
    a = math.max(0, math.min(255, math.floor(a or 255)))
    if a < 255 and not install() then return false end
    alpha[slot] = a
    return true
  end
  function C.alpha(slot) return alpha[slot] end
  function C.hidden() return hidden end
  return C
end

return B
