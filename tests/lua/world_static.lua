-- tests/lua/world_static.lua — S11 bindings that read save data: items, inventory, shop, news, calendar, customer
-- records, audio names.  On: rml up R --movie market-buy-display --cut 1640 (day 15 morning save, slot 0).
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and "ok   " or "FAIL ") .. name .. (detail ~= nil and (" — " .. tostring(detail)) or "")
end
local g = mod.game
local function wait_shop() return g.scene.id() == 1 and g.calendar.day() == 15 and not g.scene.loading() end
local co = coroutine.create(function()
  while not wait_shop() do coroutine.yield() end
  for _ = 1, 30 do coroutine.yield() end
  local I = g.items
  check('item count', I.count() == 571, I.count())
  local s = I.get(3)
  check('Steel Sword record', s and s.name == 'Steel Sword' and s.price == 3000 and s.rank == 3 and s.category == 0 and s.plural == 'Steel Swords', s and s.name)
  check('description line', s and s.desc[1]:find('^A heavy blade') ~= nil, s and s.desc[1])
  check('slot lookup', I.slot(3105) == 384 and I.slot(9999) == nil, I.slot(3105))
  check('find', table.concat(I.find('^apple'), ',') == '4001,4011', table.concat(I.find('^apple'), ','))
  check('name +N as retail prints it', I.name(I.make(3105, 2)) == 'Slime Fluid+2', I.name(I.make(3105, 2)))
  check('unappraised shows its ??? record', I.name(I.make(3, 0) + 16) == I.record(0).name, I.name(I.make(3, 0) + 16))
  check('category name', I.category_name(10) == 'Clothes', I.category_name(10))
  local V = g.inventory
  local st = V.storage()
  check('storage count', V.count() >= 30 and #st == V.count(), V.count())
  check('storage[1]', st[1].id == 3105 and st[1].plus == 2 and st[1].name == 'Slime Fluid', st[1].name)
  check('has', V.has(3105) >= 1, V.has(3105))
  check('bag size', V.bag_size() == 20, V.bag_size())
  local S = g.shop
  local gr = S.grid()
  local named = true
  for _, d in ipairs(gr) do if not d.name or S.cell(d.row, d.col) ~= d.raw or d.cell ~= d.row * 20 + d.col then named = false end end
  check('display grid', #gr >= 10 and named, #gr .. ' first ' .. tostring(gr[1] and gr[1].name) .. '@' .. tostring(gr[1] and gr[1].cell))
  check('tables / tier', S.tables() == 3 and S.tier() == 0, S.tables())
  local N = g.news
  local a = N.active()
  check('news active', #a == 3 and a[1].id == 17 and a[1].trend == -1 and a[1].body:find('longswords') ~= nil, #a)
  local h = N.headlines()
  check('headlines', #h == 3 and h[3] == "Today's Dungeon Index: 70%", h[3])
  check('booms', #N.booms() == 5 and N.booms()[1].item == 4025, #N.booms())
  check('trend: longsword down', N.trend(I.make(2)) == -1, N.trend(I.make(2)))
  local K = g.calendar
  check('calendar', K.day() == 15 and K.level() == 5 and K.payment_day() == 21 and K.payment_due() == 80000, K.day())
  local e = K.exp()
  check('exp', e.exp == 1179 and e.from == 1000 and e.to == 1350, e.exp)
  local C = g.customers
  check('customer records', C.record(2).name == 'Louie' and C.record(11).name == 'Guildmaster' and C.record(15).name == 'Old Man', C.record(2).name)
  check('no customer in service', C.current() == nil)
  check('bgm file', g.audio.bgm_file(1) == 'bgm/town.wav', g.audio.bgm_file(1))
  check('dialog idle', g.dialog.line() == nil and not g.dialog.active())
  check('not in a dungeon / guild', not g.dungeon.here() and not g.guild.here())
  local list = g.list()
  check('bindings registered', #list >= 18, #list)
  TEST.done = true
end)
mod.on_tick(function() if coroutine.status(co) ~= 'dead' then
  local ok, err = coroutine.resume(co)
  if not ok then check('raised', false, err); TEST.done = true end
end end)
