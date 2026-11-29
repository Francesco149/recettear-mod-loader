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
check('reminder lines: today (overdue included), tomorrow; nothing for later ones',
      #l == 2 and l[1] == '2 orders due today: Louie, Prime' and l[2] == 'Order due tomorrow: Woman, 1 bracelets', table.concat(l, ' / '))
local five = {}
for i = 1, 5 do five[i] = { days = 0, name = 'C' .. i, qty = 1, kind_name = 'rings' } end
l = R.reminders(five)
check('five due today: one line, three names', #l == 1 and l[1] == '5 orders due today: C1, C2, C3, +2', table.concat(l, ' / '))
l = R.reminders({ { days = -1, name = 'Prime', qty = 3, kind_name = 'rings' } })
check('one overdue', #l == 1 and l[1] == 'Order overdue: Prime, 3 rings', table.concat(l, ' / '))
-- the tracker (indicator text + pause page rows)
check('no active order: no indicator, the page says so', #R.tracker_lines() == 0 and R.order_rows()[1].label == 'No orders')
local b = 0x44e3798 + (mod.mem.read_i32(0x438b1e0) or 0) * 0x2dfc8 + 173560
local w = mod.mem
local keep = { w.read_i32(b), w.read_i32(b + 8), w.read_i32(b + 20), w.read_i32(b + 24), w.read_i32(b + 28), w.read_i32(b + 32), w.read_i32(b + 36) }
w.write_i32(b, 1); w.write_i32(b + 8, 2)                                   -- Louie's slot active again, in 2 days
w.write_i32(b + 20, 1); w.write_i32(b + 24, 3); w.write_i32(b + 28, 0); w.write_i16(b + 32, 11); w.write_i16(b + 34, 13); w.write_i32(b + 36, 1)
w.write_i32(b + 40, 1); w.write_i32(b + 44, 3); w.write_i32(b + 48, 1); w.write_i16(b + 52, 12); w.write_i16(b + 54, 14); w.write_i32(b + 56, 1)
local tl, txt = R.tracker_lines(), {}
for i, l in ipairs(tl) do txt[i] = l.text end
check('indicator: the two soonest by name, then where the rest is', table.concat(txt, ' / ') == 'Today: Woman / Tomorrow: Man / +1 more, Pause: Notebook'
      and tl[1].days == 0 and tl[3].hint == true, table.concat(txt, ' / '))
check('nothing is coming in while the store is closed', #O.coming() == 0)
local rows = R.order_rows()
check('page rows, soonest first', #rows == 3 and rows[1].label == 'Woman: 1 bracelets' and rows[1].value() == 'Today'
      and rows[2].value() == 'Tomorrow' and rows[3].label == 'Louie: 2 scarves' and rows[3].value() == 'In 2 days', rows[1] and rows[1].label)
R.cfg.set('order_tracker', false)
check('row off → no indicator', #R.tracker_lines() == 0)
R.cfg.set('order_tracker', true)
w.write_i32(b, keep[1]); w.write_i32(b + 8, keep[2]); w.write_i32(b + 20, keep[3]); w.write_i32(b + 24, keep[4]); w.write_i32(b + 28, keep[5])
w.write_i32(b + 32, keep[6]); w.write_i32(b + 36, keep[7]); w.write_i32(b + 40, 0)
check('slots put back', #O.list() == 0)
TEST.done = true
return 'started'
