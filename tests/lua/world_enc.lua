-- tests/lua/world_enc.lua — encyclopedia page + persistent seen flags.  On: rml up R --movie pause-encyclopedia --end-at 1990
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and "ok   " or "FAIL ") .. name .. (detail ~= nil and (" — " .. tostring(detail)) or "")
end
local g = mod.game
local co = coroutine.create(function()
  while (mod.lockstep.frame() or 0) < 1985 do coroutine.yield() end
  local E = g.encyclopedia
  check('page open', E.open() and E.categories() == 33, E.categories())
  local s, t = E.completion()
  check('completion 65 / 538', s == 65 and t == 538, tostring(s) .. '/' .. tostring(t))
  check('seen 1..3, not 4', E.seen(1) and E.seen(2) and E.seen(3) and not E.seen(4))
  check('seen 202, not 201', E.seen(202) and not E.seen(201))
  local n = 0
  for slot = 0, g.items.count() - 1 do local r = g.items.record(slot) if r and E.seen(r.id) then n = n + 1 end end
  check('seen over the catalogue = the page count', n == s, n)
  check('detail box up', E.cursor().detail)
  TEST.done = true
end)
mod.on_tick(function() if coroutine.status(co) ~= 'dead' then
  local ok, err = coroutine.resume(co)
  if not ok then check('raised', false, err); TEST.done = true end
end end)
