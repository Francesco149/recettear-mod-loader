-- tests/lua/text_events.lua — mod.game.text (Tear's lesson records) + mod.game.events (seen, loop, fast_forward) with
-- the rebalance mod's 1.4 / 3.3 rows, on the REAL exe (API 1.16).  Sim rows off (the movies must replay as recorded):
--   tools/rml up R --movie tear-menu-pages --pace turbo --mods rebalance --modcfg rebalance.combo_keep=false rebalance.late_orders=false
--   tools/rml lua R 'CASE = "lecture"' ; tools/rml test R tests/lua/text_events.lua --timeout 3000
--   CASE = "lecture" (tear-menu-pages: tuto1 record 97 in the Selling Lecture at f8773; picture <run>/te_lecture.bmp)
--   CASE = "loop"    (week5-gameover: script 2/6 on loop 2 from f24605, seen → fast-forwarded; retail ≈ 660 ticks)
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local T, EV, m, R = mod.game.text, mod.game.events, mod.mem, rebalance
local function frame() return mod.lockstep.frame() end
local function wait_frame(f) for _ = 1, 400000 do if frame() >= f then return true end frames(1) end return false end
local CASES = {}
function CASES.lecture()
  check('reached f600', wait_frame(600))
  local r = T.tuto(0, 97)
  check('record 97 replaced by the mod', r and r.op == 1 and r.text:find('Here is a secret', 1, true) == 1, r and r.text)
  check('a wrong expect writes nothing', T.tuto_set(0, 50, 'x', 'Not the shipped line') == false and T.tuto(0, 50).text:find('Remember what I said', 1, true) == 1)
  check('reached f8780', wait_frame(8780))
  local shown = T.tuto_shown()
  check('the lecture shows record 97 (our text)', shown == T.tuto_addr(0, 97) or m.read_cstr(shown, 256):find('Here is a secret', 1, true) ~= nil,
        m.read_cstr(shown, 256))
  mod.screen.shot('te_lecture.bmp')
  frames(2)
  R.cfg.set('honest_tutorial', false); frames(2)
  check('row off: the shipped line is back', T.tuto(0, 97).text:find('A large number of stores', 1, true) == 1)
  R.cfg.set('honest_tutorial', true); frames(2)
  check('row on again', T.tuto(0, 97).text:find('Here is a secret', 1, true) == 1)
end
function CASES.loop()
  check('reached f24600', wait_frame(24600))
  check('loop count 1 after the game over', EV.loop() == 1, tostring(EV.loop()))
  check('2/6 seen in this game', EV.seen(2, 6))
  local start
  for _ = 1, 3000 do
    local c = EV.current()
    if c and c.group == 2 and c.sub == 6 then start = start or frame() end
    if start and not c then break end
    frames(1)
  end
  local took = start and frame() - start
  check('2/6 fast-forwarded (retail with A presses ≈ 660 ticks)', took and took < 200, tostring(took))
end
local co = coroutine.create(function()
  local f = CASES[CASE or '']
  check('case ' .. tostring(CASE), f ~= nil)
  if f then f() end
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
