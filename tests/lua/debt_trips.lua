-- tests/lua/debt_trips.lua — mod.game.debt.on_quota and time.short_trips (API 1.17) through the rebalance mod's rows.
--   CASE "debt":  tools/rml up R --movie payday-week2-paid --pace turbo --mods rebalance … ; CASE = "debt"
--                 (the game's size set to Relaxed in its mod data: the week-2 payment 30,000 → 22,500)
--   CASE "trips": tools/rml up R --movie MOVIE --pace turbo --mods rebalance --modcfg rebalance.short_trips=true … ;
--                 CASE = "trips" (a guild departure: the period does not move until the exit)
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local D, T, K, m = mod.game.debt, mod.game.time, mod.game.calendar, mod.mem
local R = rebalance
local CASES = {}
-- the week-2 night of gameover-loop-dungeon0 (11,846 of 30,000 in the movie): gold raised to 25,000 (≥ 75 %) before
-- the night, Tear's Extension on → forgiven, 5,000 × 1.25 = 6,250 carried, the next amount 80,000 + 6,250
function CASES.extension()
  for _ = 1, 20000 do if mod.game.scene.id() == 1 and (R.store.info().loads or 0) > 0 then break end frames(1) end
  frames(30)
  R.cfg.set('extension', true)
  local b = 0x44e3798 + (m.read_i32(0x438b1e0) or 0) * 0x2dfc8
  local raised = false
  local forgiven, carry, verdict
  for _ = 1, 20000 do
    if not raised and (m.read_i32(0x74b2f0c) or 0) == 0 and (D.due() or 0) == 30000 then   -- the summary began: before the Z press
      m.write_i32(b + 12, 25000); raised = true
    end
    if (D.due() or 0) > 0 and (m.read_i32(0x74b2f0c) or 0) ~= 0 and (D.paid() or 0) > 0 and (m.read_i32(0x74b2f54) or 0) == 0 and (R.store.get('carry') or 0) > 0 then
      forgiven = true; carry = R.store.get('carry'); break
    end
    frames(1)
  end
  check('gold raised before the night', raised)
  check('the short night was forgiven', forgiven == true, tostring(forgiven))
  check('carried: (30,000 − 25,000) × 1.25 = 6,250', carry == 6250, tostring(carry))
  local q = require('ffi').cast('int (__cdecl *)(void)', 0x48d997)()
  check('the amounts now include it', select(3, D.scale_now()) == 6250, tostring(q))
  for _ = 1, 3000 do if (m.read_i32(0x438b1c0) or 0) == 2 or mod.game.scene.id() == 2 then verdict = 'gameover' break end frames(1) end
  check('no game over', verdict == nil, tostring(verdict))
  R.cfg.set('extension', false)
end
function CASES.debt()
  check('the mod is loaded', R ~= nil and R.debt_size ~= nil)
  for _ = 1, 20000 do if mod.game.scene.id() == 1 and (R.store.info().loads or 0) > 0 then break end frames(1) end
  frames(30)
  R.store.set('debt', 'relaxed'); R.debt_sync()
  check('native scale 3/4', select(1, D.scale_now()) == 3 and select(2, D.scale_now()) == 4)
  check('this game: relaxed', R.debt_size() == 'relaxed', R.debt_size())
  -- wait for the collection: the cache set and the countdown running
  local due, gold0, paid_end, broke
  for _ = 1, 60000 do
    local d, p = D.due() or 0, D.paid() or 0
    if d > 0 and p == 0 and not gold0 then gold0 = K.gold() end
    if d > 0 and p > 0 then due = d end
    if due and p >= due then paid_end = p; broke = m.read_i32(0x74b2f54); frames(5); break end
    frames(1)
  end
  check('the night\'s amount: 22,500 (30,000 × 0.75)', due == 22500, tostring(due))
  check('paid in full', paid_end == 22500, tostring(paid_end))
  check('gold went down by the amount', gold0 and (gold0 - K.gold()) == 22500, ('%s → %s'):format(tostring(gold0), tostring(K.gold())))
  check('not broke', broke == 0, tostring(broke))
  R.store.set('debt', 'standard'); R.debt_sync()
  check('standard: retail\'s exit bytes', m.read_u8(0x48da6c) == 0x8b and m.read_u8(0x48da6d) == 0xc7)
end
function CASES.trips()
  check('short trips on', T.short_trips_on() == true)
  local before, inside, after
  for _ = 1, 200000 do
    local here = mod.game.dungeon.here()
    if not inside and not here then before = T.period() end
    if here and not inside then inside = T.period() end
    if inside and not here and T.on_map() or (inside and not here and (m.read_i32(0x438b1c0) or 0) ~= 6 and K.time() ~= inside) then after = T.period() break end
    frames(1)
  end
  check('entered a dungeon', inside ~= nil, tostring(before))
  check('the departure took no period', inside == before, ('%s → %s'):format(tostring(before), tostring(inside)))
  if after then check('the exit took one (or two with a stop owed)', after == inside + 1 or after == inside + 2 or after >= 4, ('%s → %s'):format(tostring(inside), tostring(after))) end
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
