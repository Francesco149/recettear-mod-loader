-- tests/lua/world_deals.lua — mod.game.customers.on_deal (API 1.13) + mod.ui.native.toast over a whole recorded shop
-- session (accepts at three grades of price, counters, an over-budget request, a customer selling), and the
-- rebalance mod's deal line + history built on it:
--   tools/rml up R --movie shop-session-week3 --pace turbo --mods rebalance,deal_log --cfg width=854 height=480 aspect=fill
--   tools/rml wait R 'mod.lockstep.frame() > 8950' --timeout 600 ; tools/rml test R tests/lua/world_deals.lua
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail ~= nil and (' — ' .. tostring(detail)) or '')
end
local D, R, ui = DEALS or {}, rebalance, mod.ui.native
local function sig(e) return ('%d:%s:%d:%d:%d'):format(e.customer, e.outcome, e.price, e.rep, e.round) end
local got = {}
for i, e in ipairs(D) do got[i] = sig(e) end
local want = { '19:accept:5920:1:1', '15:counter:2940:0:1', '15:counter:2940:0:2', '9:accept:1470:2:1', '3:over_budget:2800:0:1',
               '3:over_budget:2800:0:2', '14:accept:2730:1:1', '11:counter:2500:0:1', '11:counter:2420:0:2',
               '11:over_budget:1950:-1:3', '15:counter:4420:0:1', '15:accept:4270:1:2' }
check('12 decisions, in order', table.concat(got, ' ') == table.concat(want, ' '), table.concat(got, ' '))
local a, n, s, last = D[1] or {}, D[4] or {}, D[7] or {}, D[12] or {}
check('request accepted at 130 %: plain grade, first-offer combo 1 → EXP 10 + 2, paid', a.kind == 1 and a.grade == 0 and a.combo == 1
      and a.xp and a.xp.total == 12 and a.xp.combo == 2 and a.gold == 5920 and a.name == 'Alouette', a.xp and a.xp.total)
check('near pin: +2 reputation, EXP 15 + combo', n.grade == 2 and n.rep == 2 and n.xp and n.xp.near == 15 and n.xp.total == 17)
check('a customer selling: gold goes down by the price', s.kind == 0 and s.gold == -2730 and s.outcome == 'accept')
check('a counter ends the streak; the second one runs out of patience (level 0: 2 rounds)',
      D[2] and D[2].combo_lost == 1 and D[2].leaving == false and D[3] and D[3].leaving == true and D[3].combo == 0)
check('third offer: -1 reputation, flagged', D[10] and D[10].third_round and D[10].rep == -1 and D[10].leaving == true)
check('accept on the second offer: no combo, EXP 10', last.round == 2 and last.combo == 0 and last.xp and last.xp.total == 10 and not last.xp.combo)
local pts_ok = true
for _, e in ipairs(D) do
  local r = mod.game.customers.reputation(e.customer)
  if e.frame == nil or e.points == nil or e.level ~= math.min(math.floor(e.points / 10), 10) then pts_ok = false end
end
check('points / level consistent on every event', pts_ok)
check('combo() readable', mod.game.customers.combo() ~= nil)

-- the mod on top
check('deal line of the last decision', R.last_line == 'Deal: Reputation +1, EXP +10', R.last_line)
check('deal line: near pin with combo', R.deal_line(n) == 'Near pin!: Reputation +2, EXP +17, Combo x1', R.deal_line(n))
check('deal line: third offer over budget', R.deal_line(D[10]) == 'More than they can pay: Reputation -1 (third offer), Out of patience', R.deal_line(D[10]))
check('deal line: counter that loses a combo', R.deal_line(D[2]) == 'They haggle: Combo x1 lost', R.deal_line(D[2]))
local h15, h14 = R.history(15), R.history(14)
check('history: Old Man paid 126 % once', h15 and h15.sold == 1 and h15.best == 126 and h15.last == 126, h15 and h15.best)
check('history: Man sold to you at 60 %', h14 and h14.bought == 1 and h14.low == 60, h14 and h14.low)
check('history line', R.history_lines(14)[1] == 'Sold to you: from 60% (1 deal)', R.history_lines(14)[1])
R.cfg.set('deal_history', false)
check('history row off → no line in the ledger', #R.history_lines(14) == 0)
R.cfg.set('deal_history', true)
local rows, found = R.ledger_rows(), false
for _, r in ipairs(rows) do if r.customer == 15 and #r.help == 2 and r.help[2] == 'Paid you: 126% of base (1 deal)' then found = true end end
check('ledger row carries the history', found)

-- 1.15 customers.limit(): retail's budget check, read while the price was confirmed — over ⇔ the customer answered
-- "over budget", on every request / order decision (C6's third round: 2,500 passed in round 1, 1,950 failed in
-- round 3 because the third offer's −1 point lowered her level first)
local lim_ok, lim_n, lim_bad = true, 0, {}
for i, e in ipairs(D) do
  if e.kind == 1 or e.kind == 4 then
    lim_n = lim_n + 1
    if not e.limit or e.limit.over ~= (e.outcome == 'over_budget') or e.limit.ask ~= e.price then
      lim_ok = false; lim_bad[#lim_bad + 1] = i .. ':' .. tostring(e.limit and e.limit.max)
    end
  elseif e.limit then lim_ok = false; lim_bad[#lim_bad + 1] = i .. ':kind' .. e.kind end
end
check('limit(): over ⇔ over budget on every request decision (6)', lim_ok and lim_n == 6, table.concat(lim_bad, ' '))
check('limit(): the third offer lowers the budget first (Woman: 1,950 over, 2,500 not)', D[10].limit and D[10].limit.over
      and D[8].limit and not D[8].limit.over and D[10].limit.budget < D[8].limit.budget,
      D[10].limit and (D[10].limit.budget .. ' < ' .. D[8].limit.budget))
local miss = R.store.get('budget_miss') or {}
check('over-budget hint: the two customers who said so are remembered', miss.c3 and miss.c11 and not miss.c15)

-- toasts: replace by id, stack, expire
local n0 = #ui.toasts()
ui.toast('one', { id = 'x', ticks = 5 }); ui.toast('two', { id = 'x', ticks = 5 }); ui.toast('three', { ticks = 5 })
check('toast: same id replaces, another stacks', #ui.toasts() == n0 + 2, #ui.toasts())
local tp = ui.toast({ 'head', { 'detail', ui.STYLE.menu } }, { ticks = 5, gap = 10 })
check('toast: parts keep their own style', #tp.parts == 2 and tp.parts[2].style == ui.STYLE.menu and tp.text == 'head  detail', tp.text)
local left = 40
mod.on_tick(function()
  if left <= 0 then return end
  left = left - 1
  if left == 0 then
    local live = 0
    for _, t in ipairs(ui.toasts()) do if t.text == 'two' or t.text == 'three' or t.text == 'head  detail' then live = live + 1 end end
    check('toasts expire by themselves', live == 0, live)
    TEST.done = true
  end
end)
return 'started'
