-- tests/mods/gear_log — observe adventurers' shelf picks and sales: rml.log "[want]" / "[equip]", tables WANTS / EQUIPS.
-- Every handler answers nil, so retail decides; each equip is checked after the call: retail's slot vs the mirror.
local C = mod.game.customers
WANTS, EQUIPS = {}, {}
local function f() return mod.lockstep and mod.lockstep.frame and mod.lockstep.frame() or mod.frame() end
C.on_want(function(e)
  WANTS[#WANTS + 1] = { f = f(), customer = e.customer, adventurer = e.adventurer, handle = e.handle }
  mod.log(("[want] f%d customer %d handle 0x%x %s"):format(f(), e.customer, e.handle or -1, tostring(mod.game.items.name(e.handle))))
end)
C.on_equip(function(e)
  e.f = f()
  EQUIPS[#EQUIPS + 1] = e
  mod.log(("[equip] f%d adv %d %s 0x%x %s hint %s mirror %s (%s)"):format(e.f, e.adventurer, e.path or "?", e.handle,
          tostring(mod.game.items.name(e.handle)), tostring(e.hint), tostring(e.retail), tostring(e.why)))
end)
mod.on_tick(function()          -- the post check fills e.actual after retail's call
  for _, e in ipairs(EQUIPS) do
    if e.actual ~= nil and not e.logged then
      e.logged = true
      mod.log(("[equip] f%d actual %s mirror %s %s"):format(e.f, tostring(e.actual), tostring(e.retail),
              ((e.actual or nil) == e.retail) and "MATCH" or "MISMATCH"))
    end
  end
end)
