-- tests/lua/world_guild.lua — the Merchants' Guild binding over probe guild-sell-expansion (sell Tough Clothes, buy
-- the store Expansion).  On: rml up R --movie guild-sell-expansion
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and "ok   " or "FAIL ") .. name .. (detail ~= nil and (" — " .. tostring(detail)) or "")
end
local g = mod.game
local modes, opts0, opts1, gold, t0 = {}, nil, nil, {}, nil
local co = coroutine.create(function()
  local last
  while (mod.lockstep.frame() or 0) < 1040 do
    if g.guild.here() then
      local m = g.guild.mode_name() or tostring(g.guild.mode())
      if m ~= last then modes[#modes + 1] = m; last = m; gold[#gold + 1] = g.calendar.gold() end
      if not opts0 then opts0 = g.guild.options() end
      opts1 = g.guild.options()
      if not t0 then t0 = g.shop.tier() end
    end
    coroutine.yield()
  end
  local s = table.concat(modes, ' ')
  check('mode sequence', s == 'main list quantity list main expansion main', s)
  check('options before', table.concat(opts0, ',') == '0,1,3,6,2,4', table.concat(opts0, ','))
  check('options after (no expansion)', table.concat(opts1, ',') == '0,1,3,2,4', table.concat(opts1, ','))
  check('sold +420', gold[4] - gold[3] == 420, gold[4] - gold[3])
  check('expansion −10000', gold[7] - gold[6] == -10000 and g.guild.expansion_cost(0) == 10000, gold[7] - gold[6])
  check('shop tier 0 → 1', t0 == 0 and g.shop.tier() == 1, g.shop.tier())
  check('market flag off', not g.guild.market())
  TEST.done = true
end)
mod.on_tick(function() if coroutine.status(co) ~= 'dead' then
  local ok, err = coroutine.resume(co)
  if not ok then check('raised', false, err); TEST.done = true end
end end)
