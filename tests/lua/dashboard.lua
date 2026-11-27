-- tests/lua/dashboard.lua — the dashboard example's window builds from the bindings.
-- On: rml up R --movie market-buy-display --cut 1640 --mods dashboard
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail ~= nil and (' — ' .. tostring(detail)) or '')
end
local g = mod.game
local co = coroutine.create(function()
  while not (g.scene.id() == 1 and g.calendar.day() == 15 and not g.scene.loading()) do coroutine.yield() end
  for _ = 1, 30 do coroutine.yield() end
  mod.ui.show(true)
  for _ = 1, 10 do coroutine.yield() end
  local w = mod.ui.last('Dashboard')
  check('window builds', w and w.builds >= 5 and not w.dead, w and w.builds)
  local all = table.concat(w and w.lines or {}, '\n')
  check('day + gold', all:find('Day 16') ~= nil and all:find('pix') ~= nil, w and w.lines[2])
  check('payment', all:find('Payment 80000 pix on day 22') ~= nil)
  check('level + exp', all:find('Merchant level 6') ~= nil and all:find('EXP 1179 / 1350') ~= nil)
  check('news', all:find("Dungeon Index") ~= nil)
  check('shelves', all:find('Big Shield') ~= nil)
  for _ = 1, 3 do coroutine.yield() end
  TEST.log[#TEST.log + 1] = 'lines: ' .. table.concat(w and w.lines or {}, ' | ')
  TEST.done = true
end)
mod.on_tick(function() if coroutine.status(co) ~= 'dead' then
  local ok, err = coroutine.resume(co)
  if not ok then check('raised', false, err); TEST.done = true end
end end)
