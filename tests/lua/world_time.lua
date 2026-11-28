-- tests/lua/world_time.lua — mod.game.time (API 1.13) + the map draw pass + the rebalance mod's trip line, on the town
-- map after one stop (the Market; week 3, morning):
--   tools/rml up R --movie town-rounds-week3 --cut 392 --pace turbo --mods rebalance --cfg width=854 height=480 aspect=fill
--   tools/rml wait R 'mod.lockstep.frame() > 450' ; tools/rml test R tests/lua/world_time.lua
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail ~= nil and (' — ' .. tostring(detail)) or '')
end
local T, R, m = mod.game.time, rebalance, mod.mem
local bank = 0x44e3798 + (m.read_i32(0x438b1e0) or 0) * 0x2dfc8
local function owe(v) m.write_i32(bank + 4 * 0xb382, v) end
local function period(v) m.write_i32(bank + 4 * 0xb0fc, v) end
local function cursor(d) m.write_i32(0x9643684, d) end
check('on the map, morning, the Market under the cursor, a stop owed', T.on_map() and T.period() == 0 and T.cursor() == 1 and T.owed() == true,
      tostring(T.cursor()) .. '/' .. tostring(T.owed()))
local st, closed = T.dest(4)
check('the Pub is off in the morning; the Market is open', st == 0 and (T.dest(1)) >= 1 and closed == false, st)
local c = T.cost(1)
check('a second stop adds nothing', c.now == 0 and c.later == 0 and R.trip_line() == 'No extra time: the walk home already takes 1 period', R.trip_line())
check('home costs the owed period (retail\'s own box says so: no line)', T.cost(0).now == 1 and (function() cursor(0) local l = R.trip_line() cursor(1) return l == nil end)())
cursor(6)
check('a dungeon run after a stop: 3 periods', T.cost(6).dungeon == 3 and R.trip_line() == 'A dungeon run from here takes 3 periods. 2 for the run, 1 for the stop you made', R.trip_line())
-- the same map with nothing owed (the flag is put back below; nothing runs in between: this is one engine-thread call)
owe(0)
check('nothing owed: a dungeon run takes 2', T.cost(6).dungeon == 2 and R.trip_line() == 'A dungeon run takes 2 periods. A stop on the way back takes 1 more', R.trip_line())
cursor(1)
check('nothing owed: the first stop makes the walk home cost 1', T.cost(1).later == 1 and T.cost(0).now == 0
      and R.trip_line() == 'Free to enter. The walk home will then take 1 period', R.trip_line())
period(3)
check('in the evening the line says the day ends', R.trip_line() == 'Free to enter. The walk home will then take 1 period and ends the day', R.trip_line())
period(0)
cursor(4)
check('a destination that is off has no line', R.trip_line() == nil)
cursor(1)
R.cfg.set('time_cost', false)
check('row off → no line', R.trip_line() == nil)
R.cfg.set('time_cost', true)
owe(1)
check('state put back', T.owed() and T.cursor() == 1 and T.period() == 0)
-- the map pass draws: a toast put up here ages on the map
local t = mod.ui.native.toast('map toast', { ticks = 1000 })
local left = 30
mod.on_tick(function()
  if left <= 0 then return end
  left = left - 1
  if left == 0 then
    check('the map draw pass runs (a toast aged there)', t.age >= 20, t.age)
    t.ticks = 0
    TEST.done = true
  end
end)
return 'started'
