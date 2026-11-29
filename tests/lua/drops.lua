-- tests/lua/drops.lua — dungeon.on_drop (API 1.17) with the rebalance Completion Odds row at x3: each kill's roll is
-- seen, the unfound items' chances are tripled for that roll (all five within 100 %), retail's come back after it.
--   tools/rml up R --movie dungeon0-wipe --pace turbo --mods rebalance --modcfg rebalance.completion=x3 … ;
--   tools/rml test R tests/lua/drops.lua --timeout 3600
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local D, R = mod.game.dungeon, rebalance
local rolls, bad, tripled, after_ok = {}, nil, 0, true
D.on_drop(function(e)                   -- registered after the mod's: sees retail's weights, runs before it
  rolls[#rolls + 1] = { type = e.type, w = e.weights, items = e.items }
end)
local chests = {}
D.on_chest(function(e) chests[#chests + 1] = e end)       -- after the mod's handler: sees retail's pick
local co = coroutine.create(function()
  -- the chest re-pick on its own: two equal items, one unfound, x3 → about 3 in 4 picks
  local a, n = 0, 4000
  for i = 1, n do
    if R.chest_pick({ { id = 1, w = 1 }, { id = 2, w = 1 } }, 3, function(id) return id == 1 end, i * 7919) == 1 then a = a + 1 end
  end
  check('chest re-pick: x3 for the unfound one ≈ 75 %', a > n * 0.70 and a < n * 0.80, ('%.1f %%'):format(100 * a / n))
  local last = 0
  for _ = 1, 200000 do
    if #rolls > last then
      last = #rolls
      local r, m = rolls[last], R.last_drop
      frames(1)
      local now = D.drop_weights()
      if m and m.type == r.type then
        local sum = 0
        for k = 0, 4 do sum = sum + m.after[k] end
        if sum > 1.0001 then bad = bad or ('sum %.4f'):format(sum) end
        if m.after[2] > m.before[2] or m.after[3] > m.before[3] or m.after[4] > m.before[4] then tripled = tripled + 1 end
        for k = 2, 4 do if math.abs(now[k] - m.after[k]) < 1e-9 and m.after[k] ~= m.before[k] then after_ok = false end end
      end
      R.last_drop = nil
    end
    if #rolls >= 6 and (#chests >= 1 or (CHESTS or 0) == 0) then break end
    frames(1)
  end
  check('kill rolls seen', #rolls >= 3, tostring(#rolls))
  check('unfound items\' chances raised on some', tripled >= 1, tostring(tripled))
  check('never over 100 %', bad == nil, bad)
  check('the raised chances do not outlive the roll', after_ok)
  if (CHESTS or 0) > 0 then
    local ok = #chests >= 1 and R.last_chest ~= nil
    if ok then
      local inl = false
      for _, c in ipairs(chests[#chests].candidates) do if c.id == R.last_chest.id then inl = true end end
      ok = inl
    end
    check('a chest\'s item redrawn within its tier', ok, ('%d chests, last %s → %s'):format(#chests, tostring(R.last_chest and R.last_chest.retail), tostring(R.last_chest and R.last_chest.id)))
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
