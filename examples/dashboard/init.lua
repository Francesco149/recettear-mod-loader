-- examples/dashboard — every S11 binding live in one dev-overlay window (F10).  Reads only (render_only).
local g, ui = mod.game, mod.ui
local function pct(a, b) return (b and b ~= 0) and ('%d%%'):format(math.floor(a * 100 / b + 0.5)) or '-' end
local function n(v) return v and tostring(v) or '-' end

local function money()
  local K = g.calendar
  local e = K.exp()
  ui.text(('Day %s (%s)   %s pix'):format(n((K.day() or 0) + 1), K.TIMES[K.time()] or n(K.time()), n(K.gold())))
  local due, pday = K.payment_due(), K.payment_day()
  if due and pday then ui.text(('Payment %d pix on day %d'):format(due, pday + 1)) end
  ui.text(('Merchant level %d'):format((K.level() or 0) + 1))
  if e.to and e.from and e.to > e.from then
    ui.progress(((e.exp or 0) - e.from) / (e.to - e.from), ('EXP %d / %d'):format(e.exp or 0, e.to))
  end
end

local function customer()
  local c = g.customers.current()
  if not c then ui.text_disabled('No customer at the counter'); return end
  ui.text(('%s — %s'):format(c.name or ('#' .. c.id), (c.kind_name or n(c.kind)):gsub('_', ' ')))
  ui.text(('Item: %s   state %s'):format(c.item_name or '-', c.state_name or n(c.state)))
  if c.base and c.base > 0 then
    ui.table('haggle', { 'base', 'target', 'offer', 'ask', 'ask/base' },
             { { c.base, c.target, c.offer, c.ask, pct(c.ask or 0, c.base) } })
    if (c.kind == 2) and c.state_name == 'decide' then
      local gr = g.customers.grade()
      ui.text(({ [0] = 'Grade: no deal', 'Grade: accept (+5 closeness)', 'Grade: counter' })[gr] or ('Grade ' .. gr))
    end
  end
  local cl, lvl = g.customers.closeness(c.id)
  ui.text(('Closeness %.1f, level %d'):format(cl or 0, lvl or 0))
end

local function news()
  local h = g.news.headlines()
  if #h == 0 then ui.text_disabled('No news'); return end
  for _, s in ipairs(h) do ui.bullet(s) end
end

local function shelves()
  local rows = {}
  for _, d in ipairs(g.shop.grid()) do
    local r = g.items.get(d.id)
    rows[#rows + 1] = { d.row .. ',' .. d.col, g.items.name(d.raw) or d.name or '?', r and r.price or '-' }
  end
  if #rows == 0 then ui.text_disabled('Nothing on display'); return end
  ui.table('grid', { 'cell', 'item', 'base' }, rows)
end

local function dungeon()
  local D = g.dungeon
  local l = D.leader()
  ui.text(('Dungeon %d, floor %d   HP %.0f  SP %.0f'):format(D.id() or -1, (D.floor() or 0) + 1, l.hp or 0, l.sp or 0))
  local rows = {}
  for _, a in ipairs(g.actors.list()) do
    if #rows < 16 then rows[#rows + 1] = { a.index, a.type, ('%.0f / %.0f'):format(a.hp, a.max_hp), a.level, ('%.1f, %.1f'):format(a.x, a.z) } end
  end
  ui.table('actors', { '#', 'type', 'HP', 'lvl', 'x, z' }, rows)
end

local function scene()
  ui.text(('Scene %s   music %s'):format(g.scene.name(), g.audio.bgm_name() or n(g.audio.bgm())))
  local l = g.dialog.line()
  if l then
    local gr, num = g.dialog.script()
    ui.text(('Script %d/%d'):format(gr or 0, num or 0))
    for _, r in ipairs(l.rows) do ui.text_wrapped(r) end
  end
  if g.guild.here() then ui.text(('%s: %s'):format(g.guild.market() and 'Market' or 'Guild', g.guild.mode_name() or n(g.guild.mode()))) end
end

ui.window('Dashboard', function()
  scene()
  ui.separator()
  if g.scene.id() == 0 then ui.text_disabled('At the title'); return end
  money()
  ui.separator()
  if g.dungeon.here() then dungeon() return end
  customer()
  ui.separator()
  ui.tree('News', news, true)
  ui.tree('Shelves', shelves, true)
end)
ui.open('Dashboard', mod.config.get('open'))
