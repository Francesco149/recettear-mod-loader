-- tests/lua/quick_heal.lua — dungeon.heal_state / heals / use_item (API 1.17) through the rebalance Quick Heal row:
-- on a floor with HP lowered and an Apple put in the bag, Button 4 eats it (HP up, the Apple gone, the bag compacted).
--   tools/rml up R --movie dungeon1-run --pace turbo --mods rebalance --modcfg rebalance.quick_heal=true … ;
--   tools/rml test R tests/lua/quick_heal.lua --timeout 3600
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local D, m, I = mod.game.dungeon, mod.mem, mod.game.items
local function bag() local t = {} for i = 0, (m.read_i32(0x5c5a98) or 0) - 1 do local h = m.read_i32(0x438b5ec + 4 * i) if not h or h == -1 then break end t[#t + 1] = h end return t end
local co = coroutine.create(function()
  for _ = 1, 100000 do if D.here() and D.heal_state().can then break end frames(1) end
  frames(120)
  for _ = 1, 3000 do if D.heal_state().can then break end frames(1) end
  local st = D.heal_state()
  check('on a floor, Use allowed', st.can == true, ('hp %s / %s'):format(tostring(st.hp), tostring(st.max_hp)))
  local apple = I.find('^Apple$')[1]
  check('an Apple id', apple ~= nil)
  local b0 = bag()
  local h = I.make(apple, 0)
  m.write_i32(0x438b5ec + 4 * #b0, h)
  check('the Apple is food that heals', D.is_food(h) and select(1, D.heals(h)) > 0, tostring(select(1, D.heals(h))))
  m.write_f32(0x56db0bc, 5)
  local n0 = #bag()
  mod.input.inject(mod.input.PAD.X); frames(3)
  local st2 = D.heal_state()
  check('Button 4 healed', st2.hp > 5, tostring(st2.hp))
  check('the Apple left the bag, compacted', #bag() == n0 - 1 and rebalance.last_heal and rebalance.last_heal.handle == h, ('%d → %d'):format(n0, #bag()))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
