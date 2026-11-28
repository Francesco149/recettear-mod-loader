-- tests/lua/classic_rest.lua — API 1.15 (S16): items.stats / stats_text / on_window, news.text + active().text,
-- on_draw(fn, "guild"), and the rebalance rows built on them (1.9 news lines, 1.10 the stat line), in the Market:
--   tools/rml up R --movie market-buy-display --cut 480 --pace turbo --mods rebalance
--   tools/rml wait R 'mod.lockstep.frame() >= 480' --timeout 600 ; tools/rml test R tests/lua/classic_rest.lua
-- (f480+: the Buy list's confirm box over the Treeseed Necklace, its item window up; news of day 16 = longswords
-- down, last day / shields down, 3 days / the walnut bread fad.)
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail ~= nil and (' — ' .. tostring(detail)) or '')
end
local I, N, ui, R = mod.game.items, mod.game.news, mod.ui.native, rebalance

-- stats: retail's 0x48093f against the rule read from it (record stats; +N on the largest positive one, ties to
-- the earliest), over every gear record at +0 and +3
local bad, n = {}, 0
for s = 0, I.count() - 1 do
  local r = I.record(s)
  if r and r.id > 0 and r.id < 3000 then
    for _, plus in ipairs({ 0, 3 }) do
      local st = I.stats(I.make(r.id, plus))
      local want = { r.atk, r.def, r.matk, r.mdef }
      local best, bi = 0, nil
      for k = 1, 4 do if want[k] > best then best, bi = want[k], k end end
      if bi then want[bi] = want[bi] + plus end
      n = n + 1
      if not st or st.atk ~= want[1] or st.def ~= want[2] or st.matk ~= want[3] or st.mdef ~= want[4] then bad[#bad + 1] = r.id .. '+' .. plus end
    end
  end
end
check('stats(): retail = record + N on the largest stat, every gear record', #bad == 0 and n > 200, n .. ' / bad ' .. table.concat(bad, ','))
local neck = I.find('^treeseed necklace$')[1]
check('stats_text: the Item Details wording', neck and I.stats_text(I.make(neck)) == 'DEF+2 MDEF+2', neck and I.stats_text(I.make(neck)))
check('stats_text: +N lands on the largest (tie → DEF first)', neck and I.stats_text(I.make(neck, 2)) == 'DEF+4 MDEF+2', neck and I.stats_text(I.make(neck, 2)))
local apple = I.find('^apple$')[1]
check('stats: a bad handle → nil', I.stats(-1) == nil and I.stats(I.make(9999)) == nil)
check('stats_text: food is ATK = HP here, so only gear rows use it (gear = id < 3000)', apple and apple >= 3000)

-- news
local act = N.active()
local fad
for _, a in ipairs(act) do if a.rate == 0 then fad = a end end
check('active(): three entries, last_day on the 1-day one', #act == 3 and act[1].last_day and not act[2].last_day, #act)
check('text(): the fad names its item (the plural spliced in)', fad and fad.text ==
      'The new diet centered on Walnut Bread Loaves has taken off with housewives!', fad and fad.text)
check('text(): line ends trimmed', act[1] and act[1].text == 'The price of longswords has decreased.', act[1] and act[1].text)
local lines = {}
for _, l in ipairs(R.news_lines()) do lines[#lines + 1] = l.text end
check('mod: news lines', table.concat(lines, ' / ') == 'Longswords: price down (last day) / Shields: price down (3 days) / '
      .. 'The new diet centered on Walnut Bread Loaves has taken off with housewives (2 days)', table.concat(lines, ' / '))
R.cfg.set('news', false)
check('mod: news row off → no lines', #R.news_lines() == 0)
R.cfg.set('news', true)

-- the item window event + the guild draw site: count over some drawn frames
local wins, guild, last = 0, 0, nil
I.on_window(function(e) wins = wins + 1; last = e end)
ui.on_draw(function() guild = guild + 1 end, 'guild')
local left = 30
mod.on_tick(function()
  if left <= 0 then return end
  left = left - 1
  if left == 0 then
    check('on_window fires with the box drawn', wins > 0 and last ~= nil, wins)
    check('on_window: the necklace, gear, appraised, box origin', last and last.id == neck and last.gear and last.priced
          and type(last.x) == 'number' and type(last.y) == 'number' and last.colour ~= nil, last and (last.x .. ',' .. last.y))
    check('on_draw "guild" runs in the Market', guild > 0, guild)
    check('over-budget hint: nothing outside a deal', R.over_budget() == nil)
    TEST.done = true
  end
end)
return 'started'
