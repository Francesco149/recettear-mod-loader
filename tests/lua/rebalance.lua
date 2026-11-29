-- tests/lua/rebalance.lua — the Rebalance + QoL mod on the REAL exe (settings page, customer ledger):
--   tools/rml up R --save 64d43650865f --mods rebalance --cfg width=854 height=480 aspect=fill ; tools/rml test R tests/lua/rebalance.lua
-- The banner's live check: tests/lua/rebalance_banner.lua on a shop movie.
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local P = mod.input.PAD
local function press(b) mod.input.inject(b); frames(10) end
local ui, m, R, C = mod.ui.native, mod.mem, rebalance, mod.game.customers
local function wait(f, n) for _ = 1, n or 900 do if f() then return true end frames(1) end return false end
local ESC = require('ffi').cast('void (__cdecl *)(void)', 0x45337b)
local ENT, CNT, SEL, SUB = 0x74b2844, 0x73e154c, 0x74b2878, 0x74b2880
local function entries() local t = {} for i = 0, m.read_i32(CNT) - 1 do t[#t + 1] = m.read_i32(ENT + 4 * i) end return t end
local function goto_entry(type_)
  local idx
  for i, t in ipairs(entries()) do if t == type_ then idx = i - 1 end end
  for _ = 1, 8 do if m.read_i32(SEL) == idx then break end press(P.D) end
  return m.read_i32(SEL) == idx
end
local function pause()
  for _ = 1, 20 do
    frames(30)
    if mod.game.scene.id() == 9 then frames(30); return true end
    if mod.game.scene.id() == 1 and m.read_i32(0x6a49998) == 0 then ESC() end
  end
  return false
end
local function unpause()
  if m.read_i32(SUB) > 0 then press(P.B); wait(function() return m.read_i32(SUB) == 0 end, 120); frames(5) end
  press(P.B)
  return wait(function() return mod.game.scene.id() == 1 end, 300)
end

local co = coroutine.create(function()
  local cfg = R.cfg
  local titles = table.concat(ui.pages(), '|')
  local lf = io.open('rml.log', 'rb'); local ltxt = lf and lf:read('*a') or ''; if lf then lf:close() end
  check('every call-site hook installed (no "table full")', not ltxt:find('table full', 1, true))
  check('settings page + ledger page registered', titles:find('Rebalance + QoL', 1, true) and titles:find('Customers', 1, true), titles)
  check('default preset = Rebalanced', cfg.preset() == 'rebalanced' and cfg.get('ledger') == 'hearts' and cfg.get('deal_banner') == true, cfg.preset())
  check('no banner at the title', R.banner() == nil)

  wait(function() return mod.game.scene.id() == 0 and mod.game.title.page() == 0 and m.read_i32(0x9643520) == 0 end); frames(30)
  press(P.A)                                   -- Continue (the cursor starts there with a save)
  wait(function() return mod.game.title.page() == 1 end, 300); frames(20)
  press(P.A)
  check('in the house', wait(function() return mod.game.scene.id() == 1 and mod.game.scene.free_roam() end, 1800))

  -- the roster binding against the bank
  local roster, by_name = C.roster(), {}
  for _, c in ipairs(roster) do by_name[c.name] = c end
  check('16 customers in use, slots as retail\'s scan', #roster == 16 and by_name.Louie.slot == 0 and by_name.Woman.slot == 9
        and by_name.Man.slot == 12 and by_name.Euria.slot == 21 and by_name.Prime.slot == 23, tostring(#roster))
  local ok = true
  for _, c in ipairs(roster) do
    local pts = select(1, C.closeness(c.slot)) * 10
    local want = c.budget_lo + math.floor(math.min(math.floor(pts / 10), 10) * (c.budget_hi - c.budget_lo) / 10)
    if math.abs(pts - c.points) > 0.01 or c.budget ~= want then ok = false end
  end
  check('points = the slot\'s closeness, budget = retail\'s 0x45ecc0', ok)
  local g = by_name.Guildmaster
  check('Guildmaster on this save: 10 points → Lv 1', g.points == 10 and g.level == 1 and g.budget == 1500 + math.floor(998500 / 10),
        ('%d pts, %d pix'):format(g.points, g.budget))

  -- the pause page
  check('pause', pause())
  local e = entries()
  check('the ledger entry is in the pause list', e[#e - 1] == 7, table.concat(e, ' '))
  goto_entry(7); press(P.A)
  check('opens', wait(function() return m.read_i32(SUB) == 10 end, 120)); frames(5)
  local rows = R.ledger_rows()
  local met = 0
  for _, c in ipairs(roster) do if c.points > 0 or c.hearts > 0 then met = met + 1 end end
  check('one row per customer dealt with', #rows == met and met == 9 and rows[1].label == 'Louie', ('%d rows, %d met'):format(#rows, met))
  -- the selected customer's portrait (API 1.16: customers.portrait + assets.load / free)
  check('portrait path from the record', C.portrait(rows[1].customer) == 'bmp/ivent/03lui_00.tga', tostring(C.portrait(rows[1].customer)))
  frames(3)
  local pt = R.portrait(rows[1].customer)
  check('portrait loaded, framed on the figure', pt and pt.v0 > 20 and pt.v0 < 120 and pt.side >= 150 and m.read_u32(pt.slot) ~= 0,
        pt and ('v0 %d side %d u0 %d'):format(pt.v0, pt.side, pt.u0))
  local s2, err = mod.assets.load('bmp/ivent/no_such_picture.tga', 512, 512)
  check('a missing picture: nil, no MessageBox', s2 == nil and err == 'no such file', tostring(err))
  while TEST_HOLD do frames(10) end            -- rml lua R 'TEST_HOLD = true' before the test: hold here for a shot
  check('row text', rows[1].value() == 'Lv 0  7/10' and rows[1].help[1] == '3 more points to Lv 1' and #rows[1].help == 1, rows[1].value() .. ' / ' .. tostring(rows[1].help[1]))
  for _ = 1, 7 do press(P.D) end
  frames(5)
  local n = 0
  for _, id in ipairs({ 2, 3, 4, 11, 13, 20 }) do if R.portrait(id) then n = n + 1 end end
  local live = 0
  for i = 0, 199 do if m.read_i32(0x73a97e8 + 4 * i) ~= 0 then live = live + 1 end end
  check('portraits: six loaded through the last four (LRU), retail\'s table not grown past it', n == 6 and live < 190, ('%d loaded, %d in the table'):format(n, live))
  check('the list scrolls (four rows shown)', ui.state().row == 7 and ui.state().top == 4, ('row %d top %d'):format(ui.state().row, ui.state().top))
  cfg.set('ledger', 'full')
  rows = R.ledger_rows()
  check('Rep. + Budget: the help line names the budget', rows[3].label == 'Guildmaster' and rows[3].help[1] == 'Budget: 101,350 pix (1,000,000 at Lv 10)',
        tostring(rows[3].help[1]))
  check('custom preset after an edit', cfg.preset() == 'custom')
  check('unpause', unpause())

  -- ledger + order tracker off: no entry
  check('two pause pages share one entry, labelled Notebook', ui.pause_label == 'Notebook' and table.concat(ui.pages(), '|'):find('Orders', 1, true) ~= nil, tostring(ui.pause_label))
  cfg.set('ledger', 'off')
  check('one page left: the entry takes its title again', ui.pause_label == nil)
  cfg.set('order_tracker', false)
  check('pause (ledger off)', pause())
  e = entries()
  local has = false
  for _, t in ipairs(e) do if t == 7 then has = true end end
  check('both off → retail\'s own list', not has and m.read_i32(0x5cc678) == (11 - #e) * 12, table.concat(e, ' '))
  check('unpause again', unpause())
  cfg.apply_preset('rebalanced')
  check('preset back', cfg.preset() == 'rebalanced' and cfg.get('ledger') == 'hearts')
  cfg.apply_preset('classic')
  check('two presets that agree: the one picked last is shown', cfg.preset() == 'classic')
  cfg.apply_preset('vanilla')
  check('Off preset: every row off', cfg.preset() == 'vanilla' and cfg.get('ledger') == 'off' and cfg.get('deal_banner') == false)
  cfg.apply_preset('rebalanced')
  check('no banner in free roam', R.banner() == nil)
  -- 4.12 save protection: the policy (the pickers + the box live: tests/lua/save.lua, save_ending.lua)
  local fr = mod.game.save.free()
  check('save pick: ending → the first empty file', fr ~= nil and R.save_pick({ where = 'ending', cursor = 0 }) == fr, tostring(fr))
  check('save pick: a game not saved yet → the first empty file', R.save_pick({ where = 'pause', cursor = 0, run = { slots = {} } }) == fr)
  check('save pick: a game with its own file → that file', R.save_pick({ where = 'pause', cursor = 0, run = { slot = 19 } }) == 19
        and R.save_pick({ where = 'pause', cursor = 19, run = { slot = 19 } }) == nil)
  local b = R.overwrite_box({ slot = 5, bank = { day = 1 }, same_run = false })
  check('overwrite box: another game, starts on No', b and b.no and b.text == 'File 006 holds another game (Day 2).\nOverwrite it?', b and b.text)
  check('overwrite box: this game = retail\'s', R.overwrite_box({ slot = 5, same_run = true }) == nil)
  cfg.set('save_protection', false)
  check('row off: retail\'s cursor and box', R.save_pick({ where = 'ending', cursor = 0 }) == nil
        and R.overwrite_box({ slot = 5, same_run = false }) == nil)
  cfg.set('save_protection', true)
  local run = mod.game.save.run()
  check('the continued game is a run with its file', run and run.start == 'continue' and run.slot == mod.game.save.last_slot(), run and tostring(run.slot))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
