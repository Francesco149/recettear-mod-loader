-- tests/lua/store.lua — mod.store, mod.config (presets, per-save scope, generated page), the pause menu's mod entry
-- on the REAL exe:
--   tools/rml up R --save 64d43650865f --mods store_demo --cfg width=854 height=480 aspect=fill ; tools/rml test R tests/lua/store.lua
-- From the title: Continue (slot 19) → pause → the mod entry's page (rows, store) → Save to slot 20 → Exit Game →
-- Continue slot 20 (the saved table, not the later edit) → the same with the file's checksum broken (stale → empty).
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local P = mod.input.PAD
local function press(b) mod.input.inject(b); frames(10) end
local ui, m, D = mod.ui.native, mod.mem, store_demo
local function wait(f, n) for _ = 1, n or 900 do if f() then return true end frames(1) end return false end
local ESC = require('ffi').cast('void (__cdecl *)(void)', 0x45337b)
local ENT, CNT, SEL, SELA, SUB = 0x74b2844, 0x73e154c, 0x74b2878, 0x74b2870, 0x74b2880
local function entries() local t = {} for i = 0, m.read_i32(CNT) - 1 do t[#t + 1] = m.read_i32(ENT + 4 * i) end return t end
local function goto_entry(type_)
  local idx
  for i, t in ipairs(entries()) do if t == type_ then idx = i - 1 end end
  for _ = 1, 8 do if m.read_i32(SEL) == idx then break end press(P.D) end
  return m.read_i32(SEL) == idx
end
local function title_ready() return mod.game.scene.id() == 0 and mod.game.title.page() == 0 and m.read_i32(0x9643520) == 0 end
local function continue_slot(slot)        -- title → Continue → the picker on `slot` → in the house
  wait(title_ready); frames(30)
  local codes = mod.game.title.codes()
  for i, c in ipairs(codes) do if c == 1 then for _ = 1, 8 do if mod.game.title.cursor() == i - 1 then break end press(P.D) end end end
  press(P.A)
  wait(function() return mod.game.title.page() == 1 end, 300); frames(20)
  for _ = 1, 100 do
    local c = m.read_i32(0x9643530)
    if c == slot then break end
    press(c < slot and P.D or P.U)
  end
  press(P.A)
  return wait(function() return mod.game.scene.id() == 1 and mod.game.scene.free_roam() end, 1800)
end
local function pause()      -- ESC is refused while the load's fade still runs: ask until the ramp starts
  for _ = 1, 20 do
    frames(30)
    if mod.game.scene.id() == 9 then frames(30); return true end
    if mod.game.scene.id() == 1 and m.read_i32(0x6a49998) == 0 then ESC() end
  end
  return false
end
local function exit_to_title()
  if m.read_i32(SUB) > 0 then press(P.B); wait(function() return m.read_i32(SUB) == 0 end, 120); frames(5) end
  goto_entry(4); press(P.A)
  wait(function() return m.read_i32(0x74b2830) > 20 end, 300)
  press(P.A)
  return wait(title_ready, 900)
end

local co = coroutine.create(function()
  -- ── mod.config: schema, presets, the generated page ──
  local cfg = D.cfg
  check('choice / bool defaults', cfg.get('mode') == 'hearts' and cfg.get('flag') == false and cfg.get('count') == 3)
  check('presets in menu order', #cfg.presets() == 2 and cfg.presets()[2].label == 'Fancy' and cfg.preset() == 'plain', cfg.preset())
  cfg.apply_preset('fancy')
  check('apply_preset sets every row', cfg.get('mode') == 'full' and cfg.get('flag') == true and cfg.preset() == 'fancy')
  cfg.set('mode', 'off')
  check('an edited row = custom', cfg.preset() == 'custom')
  cfg.apply_preset('plain')
  local page = D.cfg_page
  check('generated page: preset row + 3 settings (hidden left out)', #page.rows == 4 and page.rows[1].label == 'Preset'
        and page.rows[2].label == 'Mode', ('%d rows'):format(#page.rows))
  page.rows[1].step(1)
  check('preset row steps the preset', cfg.preset() == 'fancy' and page.rows[1].value() == 'Fancy' and page.rows[2].value() == 'Full')
  check('preset row stops at the ends', page.rows[1].step(1) == false)
  page.rows[1].step(-1)
  page.rows[3].step(1)
  check('bool row toggles', cfg.get('flag') == true and page.rows[3].value() == 'ON')
  page.rows[3].step(1)
  page.rows[4].step(1); page.rows[4].step(1); page.rows[4].step(1)
  check('int row clamps at max', cfg.get('count') == 5 and page.rows[4].step(1) == false)
  check('scope = "save" at the title: the global value', next(D.store.all()) == nil and not D.store.active())
  cfg.set('count', 3)

  -- ── load a save: the store starts empty for a slot without a file ──
  local info = mod.store.info()
  check('title: empty store', info.reason == 'new' and next(D.store.all()) == nil, info.reason)
  check('Continue slot 19', continue_slot(19))
  info = mod.store.info()
  check('load event + slot', D.loads[#D.loads] == 'load:19' and info.slot == 19 and not info.stale, D.loads[#D.loads])

  -- ── the pause menu's entry ──
  check('pause', pause())
  local e = entries()
  check('the mod entry sits before Exit Game', e[#e] == 4 and e[#e - 1] == 7 and m.read_i32(0x5cc678) == (11 - #e) * 12,
        table.concat(e, ' '))
  check('cursor reaches it', goto_entry(7))
  press(P.A)
  check('Button 1 opens its page (retail\'s slide)', wait(function() return m.read_i32(SUB) == 10 end, 120) and m.read_i32(SELA) == 15
        and mod.game.scene.id() == 9)
  frames(5)
  local s = ui.state()
  check('page 1, row 0, rows built by on_open', s.page == 1 and s.row == 0 and #D.page.rows == 3, ('page %d row %d'):format(s.page, s.row))
  press(P.R); press(P.R)
  check('Right steps a row → mod.store', D.store.get('visits') == 2, tostring(D.store.get('visits')))
  press(P.U)
  check('one page: Up from the first row wraps (no header row)', ui.state().row == 2, tostring(ui.state().row))
  press(P.A)
  check('Button 1 activates', D.pressed == 1)
  cfg.set('count', 5)
  check('scope = "save": the value goes to the save\'s data', (D.store.get('config') or {}).count == 5 and cfg.get('count') == 5)
  press(P.B)
  check('Button 2 closes the page, pause stays', wait(function() return m.read_i32(SUB) == 0 end, 120) and m.read_i32(SELA) == 0
        and mod.game.scene.id() == 9)
  frames(5)

  -- ── save to slot 20: the file follows retail's commit ──
  goto_entry(3); press(P.A)
  wait(function() return m.read_i32(SUB) == 10 end, 120); frames(5)
  for _ = 1, 100 do local c = m.read_i32(0x74b2834); if c == 20 then break end press(c < 20 and P.D or P.U) end
  local saves0 = mod.store.info().saves
  press(P.A)
  wait(function() return m.read_i32(0x74b28a4) ~= 0 or mod.store.info().saves > saves0 end, 120)
  if mod.store.info().saves == saves0 then press(P.A) end        -- an occupied slot asks "Overwriting file." (Yes first)
  check('retail\'s save wrote the slot\'s file', wait(function() return mod.store.info().saves > saves0 end, 300) and mod.store.info().slot == 20)
  local path = mod.store.info().dir .. 'slot_20.txt'
  local f = io.open(path, 'rb')
  local text = f and f:read('*a'); if f then f:close() end
  check('file names the bank checksum', text ~= nil and text:find(tostring(select(1, mod.game.save.checksum(20))), 1, true) ~= nil)
  frames(70)
  D.store.set('visits', 7)                  -- after the save: must not come back
  D.store.set('nested', { a = { 1, 2, 'x' }, ['odd key'] = true })
  check('exit to the title', exit_to_title())
  check('title: store emptied', D.loads[#D.loads] == 'new:nil' and next(D.store.all()) == nil and cfg.get('count') == 3)
  check('Continue slot 20', continue_slot(20))
  check('the saved table is back', D.store.get('visits') == 2 and D.store.get('nested') == nil and cfg.get('count') == 5
        and D.loads[#D.loads] == 'load:20', tostring(D.store.get('visits')))

  -- ── a save written without its mod data: the file is ignored ──
  check('pause again', pause())
  check('exit again', exit_to_title())
  f = io.open(path, 'wb'); f:write((text:gsub('%["checksum"%] = (%d+)', '["checksum"] = 1'))); f:close()
  check('Continue slot 20 (checksum broken)', continue_slot(20))
  check('stale file → empty store', mod.store.info().stale and D.store.get('visits') == nil)
  f = io.open(path, 'wb'); f:write(text); f:close()

  -- ── the file format (data only) ──
  local v = { a = 1, b = 'two\n"q"\\', c = { true, false, 3.5, -7 }, [5] = 'five' }
  D.store.set('rt', v)
  local got = D.store.get('rt')
  check('values are copied in', got ~= v and got.c[3] == 3.5 and got[5] == 'five' and got.b == v.b)
  check('functions refused', not pcall(D.store.set, 'f', function() end))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
