-- tests/lua/world_dungeon.lua — dungeon + actors + event scripts over dungeon0-wipe.
-- On: rml up R --movie dungeon0-wipe
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and "ok   " or "FAIL ") .. name .. (detail ~= nil and (" — " .. tostring(detail)) or "")
end
local g = mod.game
local scripts, best, bgm = {}, nil, {}
local co = coroutine.create(function()
  while (mod.lockstep.frame() or 0) < 1300 do
    local gr, n = g.dialog.script()
    if g.dialog.active() then scripts[gr .. '/' .. n] = true end
    if g.dungeon.here() then
      bgm[g.audio.bgm()] = true
      local a = g.actors.list()
      if not best or #a > #best.list then best = { list = a, floor = g.dungeon.floor(), id = g.dungeon.id(), leader = g.dungeon.leader() } end
    end
    coroutine.yield()
  end
  check('event scripts 2/7, 2/8', scripts['2/7'] and scripts['2/8'])
  check('dungeon 0 floor 0', best and best.id == 0 and best.floor == 0, best and best.id)
  check('actors', best and #best.list >= 5, best and #best.list)
  local ok = true
  for _, a in ipairs(best and best.list or {}) do if not (a.hp and a.hp > 0 and a.max_hp >= a.hp and a.type) then ok = false end end
  check('actor fields sane', ok)
  check('leader HP', best and best.leader.hp > 0, best and best.leader.hp)
  check('dungeon BGM 5', bgm[5])
  TEST.done = true
end)
mod.on_tick(function() if coroutine.status(co) ~= 'dead' then
  local ok, err = coroutine.resume(co)
  if not ok then check('raised', false, err); TEST.done = true end
end end)
