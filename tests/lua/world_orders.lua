-- tests/lua/world_orders.lua — mod.game.orders (API 1.13) over the recorded missed order (Louie's 2 scarves, taken on
-- day 15 for day 18; the shop opens on the day and the slot is cleared), and the rebalance mod's reminders:
--   tools/rml up R --movie order-deadline-missed --pace turbo --mods rebalance,deal_log --cfg width=854 height=480 aspect=fill
--   tools/rml wait R 'mod.lockstep.frame() > 10300' --timeout 900 ; tools/rml test R tests/lua/world_orders.lua
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail ~= nil and (' — ' .. tostring(detail)) or '')
end
local O, M, R = mod.game.orders, MORNINGS or {}, rebalance
local got = {}
for i, m in ipairs(M) do got[i] = m.day .. ':' .. m.frame .. ':' .. m.orders end
check('four mornings, each right after retail\'s countdown (the probe\'s frames)',
      table.concat(got, ' | ') == '16:1682:Louie/2 scarves/d2 | 17:3703:Louie/2 scarves/d1 | 18:5507:Louie/2 scarves/d0 | 19:10219:',
      table.concat(got, ' | '))
check('the mod\'s morning handler ran too (the last morning had nothing to say)', type(R.last_reminders) == 'table' and #R.last_reminders == 0)
local o = O.get(0)
check('slot 0 after the due day: cleared at the opening, fields kept', o and o.active == false and o.kind == 5 and o.kind_name == 'scarves'
      and o.customer == 2 and o.name == 'Louie' and o.qty == 2 and o.days == 0, o and o.days)
check('list() / due(): nothing active', #O.list() == 0 and #O.due() == 0)
check('get() out of range', O.get(10) == nil and O.get(-1) == nil)
local l = R.reminders({ { days = 0, name = 'Louie', qty = 2, kind_name = 'scarves' }, { days = 1, name = 'Woman', qty = 1, kind_name = 'bracelets' },
                        { days = 3, name = 'Man', qty = 1, kind_name = 'hats' }, { days = -1, name = 'Prime', qty = 3, kind_name = 'rings' } })
check('reminder lines: today, tomorrow, overdue; nothing for later ones',
      #l == 3 and l[1] == 'Order due today: Louie, 2 scarves' and l[2] == 'Order due tomorrow: Woman, 1 bracelets' and l[3] == 'Order overdue: Prime, 3 rings',
      table.concat(l, ' / '))
TEST.done = true
return 'started'
