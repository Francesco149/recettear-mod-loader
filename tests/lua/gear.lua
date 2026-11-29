-- tests/lua/gear.lua — customers.gear / retail_equip / can_wear (API 1.17) against retail: crafted gear states, then
-- retail's own sale decision 0x460b93 called directly; the slot it writes must be the mirror's.  Any save in the house:
--   tools/rml up R --save 64d43650865f ; tools/rml test R tests/lua/gear.lua --timeout 900
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local m, C, I = mod.mem, mod.game.customers, mod.game.items
local ffi = require('ffi')
local SALE = ffi.cast('int (__cdecl *)(void)', 0x460b93)
local co = coroutine.create(function()
  for _ = 1, 600 do if mod.game.save.bank_va and (m.read_i32(0x438b1c0) or 0) ~= 0 or m.read_i32(0x95d37d0) ~= 0 then break end frames(1) end
  frames(60)
  local g0 = C.gear(0)
  check('gear(0): Louie has a weapon', g0 and g0.slots[1] >= 0, g0 and ('0x%x'):format(g0.slots[1]))
  -- the wearable gear per adventurer: every item record retail lets them wear in some slot
  local wear = {}
  for adv = 0, 7 do wear[adv] = {} end
  for slot = 0, I.count() - 1 do
    local r = I.record(slot)
    if r and r.equip and r.equip > 0 and r.id then
      local h = I.make(r.id, 0)
      for adv = 0, 7 do if C.can_wear(adv, -1, h) then local t = wear[adv]; t[#t + 1] = r.id end end
    end
  end
  local nw = 0
  for adv = 0, 7 do nw = nw + #wear[adv] end
  check('wearable items found for every adventurer', nw > 40, tostring(nw))
  -- save what the cases touch
  local cust0, b5a4, bc8, hint0 = m.read_i32(0x730b56c), m.read_i32(0x730b5a4), m.read_i32(0x5c6bc8), m.read_i32(0x5c6c34)
  local bank = 0x44e3798 + (m.read_i32(0x438b1e0) or 0) * 0x2dfc8 + 183768
  local saved = {}
  for adv = 0, 7 do saved[adv] = {} for k = 0, 9 do saved[adv][k] = m.read_i32(bank + 108 * (adv + 2) + 4 + 4 * k) end end
  math.randomseed(1234)
  local n, bad, worn, hints, firstbad = 0, 0, 0, 0, nil
  policy = { worn = 0, bad = 0, retail_down = 0 }
  for case = 1, 400 do
    local adv = case % 8
    local W = wear[adv]
    if #W > 0 then
      local base = bank + 108 * (adv + 2)
      for k = 0, 4 do                       -- each slot: empty or a random wearable item (live = kept)
        local h = math.random() < 0.25 and -1 or I.make(W[math.random(#W)], math.random(0, 9))
        m.write_i32(base + 4 + 4 * k, h); m.write_i32(base + 0x18 + 4 * k, h)
      end
      local h = I.make(W[math.random(#W)], math.random(0, 12))
      local hint = math.random() < 0.2 and math.random(0, 4) or -1
      m.write_i32(0x730b56c, adv + 2); m.write_i32(0x730b5a4, h); m.write_i32(0x5c6bc8, -1); m.write_i32(0x5c6c34, hint)
      local before = C.gear(adv)
      local want = C.retail_equip(adv, h, hint)
      local ans
      if rebalance and rebalance.equip_answer then   -- asked as on_equip asks: before the sale
        ans = rebalance.equip_answer({ adventurer = adv, handle = h, gear = before, hint = hint ~= -1 and hint or nil, retail = want })
      end
      SALE()
      local after = C.gear(adv)
      local got
      for k = 1, 5 do if after.slots[k] ~= before.slots[k] or after.keep[k] ~= before.keep[k] then got = k - 1 end end
      n = n + 1
      if got then worn = worn + 1 end
      if hint ~= -1 then hints = hints + 1 end
      if got ~= want then bad = bad + 1; firstbad = firstbad or ('adv %d h 0x%x hint %d retail %s mirror %s'):format(adv, h, hint, tostring(got), tostring(want)) end
      if got and after.slots[got + 1] ~= bit.bor(h, 0x20) then bad = bad + 1; firstbad = firstbad or 'the worn value is not h|0x20' end
      local R = rebalance                   -- with the rebalance mod: its answer on the same state never wears worse
      if R and R.equip_answer then
        if want ~= nil and want == got then
          local old = before.keep[want + 1]
          if old >= 0 and R.gear_total(h) <= R.gear_total(old) then policy.retail_down = policy.retail_down + 1 end
        end
        if want ~= nil and want == got and type(ans) ~= 'number' then
          local old = before.keep[want + 1]
          if old < 0 or R.gear_total(h) > R.gear_total(old) then
            policy.missed = (policy.missed or 0) + 1
            if (policy.missed or 0) <= 6 then
              local sl = {}
              for k = 1, 5 do sl[k] = ('%x:%d'):format(before.slots[k], before.slots[k] >= 0 and R.gear_total(before.slots[k]) or -1) end
              TEST.log[#TEST.log + 1] = ('  missed: adv %d h %x(%d) hint %d retail %d slots %s ans %s'):format(adv, h, R.gear_total(h), hint, want, table.concat(sl, ' '), tostring(ans))
            end
          end
        end
        if type(ans) == 'number' then
          policy.worn = policy.worn + 1
          local old = before.keep[ans + 1]
          if old >= 0 and R.gear_total(h) <= R.gear_total(old) then policy.bad = policy.bad + 1 end
        end
      end
    end
  end
  -- restore
  m.write_i32(0x730b56c, cust0); m.write_i32(0x730b5a4, b5a4); m.write_i32(0x5c6bc8, bc8); m.write_i32(0x5c6c34, hint0)
  for adv = 0, 7 do for k = 0, 9 do m.write_i32(bank + 108 * (adv + 2) + 4 + 4 * k, saved[adv][k]) end end
  check(('mirror = retail on %d crafted sales (%d worn, %d with a hint)'):format(n, worn, hints), bad == 0 and n >= 300 and worn > 20, firstbad)
  if rebalance and rebalance.equip_answer then
    check(('rebalance: never worse (%d worn; retail wore %d downgrades)'):format(policy.worn, policy.retail_down),
          policy.bad == 0 and (policy.missed or 0) == 0 and policy.worn > 10 and policy.retail_down > 0, ('worse %d, upgrades refused %d'):format(policy.bad, policy.missed or 0))
  end
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
