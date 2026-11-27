-- tests/lua/world_haggle.lua — customers + haggle + audio over a played session.
-- On: rml up R --movie buy-35pct-accept (the Guildmaster sells Taiyaki; Recette asks 390 of 1100, he accepts).
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and "ok   " or "FAIL ") .. name .. (detail ~= nil and (" — " .. tostring(detail)) or "")
end
local g = mod.game
local seen, decide, gold0, gold1, bgms = {}, nil, nil, nil, {}
local co = coroutine.create(function()
  while (mod.lockstep.frame() or 0) < 4000 do
    local c = g.customers.current()
    if c and c.id == 11 then
      seen[c.state_name or c.state] = true
      if c.state_name == 'price' and not gold0 then gold0 = g.calendar.gold() end
      if c.state_name == 'decide' and not decide then decide = c end
    end
    bgms[g.audio.bgm()] = true
    if gold0 and not c and not gold1 then gold1 = g.calendar.gold() end
    coroutine.yield()
  end
  check('Guildmaster seen: greeting, price, decide, accept', seen.greeting and seen.price and seen.decide and seen.accept)
  check('decide snapshot', decide and decide.name == 'Guildmaster' and decide.kind_name == 'sell_to_you' and decide.item_name == 'Taiyaki'
        and decide.base == 1100 and decide.target == 765 and decide.ask == 390, decide and decide.ask)
  check('paid the ask', gold0 and gold1 and gold0 - gold1 == 390, (gold0 or 0) - (gold1 or 0))
  check('bgm: opening + closing tracks seen', bgms[8] and bgms[9])
  check('queue / served readable', type(g.customers.queue()) == 'table' and g.customers.served() ~= nil)
  -- acts: swap the BGM (play_bgm lasts until the selector's next call; override holds)
  local b0 = g.audio.bgm()
  g.audio.play_bgm(3)
  check('play_bgm swaps now', g.audio.bgm() == 3, g.audio.bgm())
  check('override', g.audio.override(4))
  for _ = 1, 30 do coroutine.yield() end
  check('override holds', g.audio.bgm() == 4 and g.audio.overridden() == 4, g.audio.bgm())
  g.audio.override(nil)
  for _ = 1, 30 do coroutine.yield() end
  check('override off → retail\'s pick', g.audio.bgm() == b0, tostring(g.audio.bgm()) .. ' vs ' .. tostring(b0))
  TEST.done = true
end)
mod.on_tick(function() if coroutine.status(co) ~= 'dead' then
  local ok, err = coroutine.resume(co)
  if not ok then check('raised', false, err); TEST.done = true end
end end)
