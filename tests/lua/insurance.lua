-- tests/lua/insurance.lua — dungeon.on_leave / keep (API 1.17) through the rebalance Dungeon Insurance row on
-- dungeon1-run with a defeat forced on the first floor (no recording has one: floor end 0x438be98 = 1, HP 0; the
-- movie's own A presses carry it through the result screen): the fee taken on the way in, and after the defeat's own pick up to 3 more bag items stored.
--   tools/rml up R --movie dungeon1-run --pace turbo --mods rebalance --modcfg rebalance.insurance=true … ;
--   tools/rml test R tests/lua/insurance.lua --timeout 3600
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local D, I, K, R = mod.game.dungeon, mod.game.inventory, mod.game.calendar, rebalance
local leave
D.on_leave(function(e) leave = e; leave.storage = I.count() end)
local co = coroutine.create(function()
  local gold0
  for _ = 1, 100000 do if not D.here() then gold0 = K.gold() else break end frames(1) end
  frames(5)
  local fee = R.INSURANCE_FEE[D.id()] or -1      -- (the guild's own hire fee is taken at the same departure)
  check('the fee was taken on the way in', gold0 and gold0 - K.gold() >= fee, ('%s → %s, fee %d'):format(tostring(gold0), tostring(K.gold()), fee))
  for _ = 1, 3000 do if D.heal_state().can then break end frames(1) end
  frames(200)
  local apple = mod.game.items.find('^Apple$')[1]
  for i = 0, 3 do mod.mem.write_i32(0x438b5ec + 4 * i, mod.game.items.make(apple, i)) end   -- something to lose
  mod.mem.write_f32(0x56db0bc, 0); mod.mem.write_i32(0x438be98, 1)
  for _ = 1, 20000 do if leave then break end frames(1) end
  check("a defeat's leave", leave and leave.kind == 1 and not leave.keep_all, leave and tostring(leave.kind))
  frames(10)
  local more = R.last_insurance and R.last_insurance.kept or {}
  local bag_other = #(leave and leave.bag or {}) - #(leave and leave.kept or {})
  check('up to 3 more kept', #more == math.min(3, math.max(0, bag_other)), ('%d (bag %d, picked %d)'):format(#more, #(leave and leave.bag or {}), #(leave and leave.kept or {})))
  local found = 0
  for _, h in ipairs(more) do
    local want = bit.band(h, bit.bnot(0x10))
    for i = 0, I.count() - 1 do if I.raw(i) == want then found = found + 1 break end end
  end
  check('they are in storage', found == #more, ('%d of %d'):format(found, #more))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
