-- tests/lua/dungeon_hud.lua — API 1.16 dungeon bindings + the rebalance mod's dungeon rows on the REAL exe:
--   tools/rml up R --movie dungeon1-charme --pace turbo --mods rebalance ; tools/rml test R tests/lua/dungeon_hud.lua --timeout 9000
-- Frames (openrecet probes/mod-loader-s17-dungeon-hud.md): item 3110+2 at rest f59588, in reach f59660..59692, taken
-- ≈ f59696; companions behind Louie f60000; Charme's floor (15F) intro f63100..64900, plate after a hit f65000.
-- Pictures: <run>/dh_*.bmp (drop labels f59670, companions f60000, boss bar f65000).
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local D, P, CAM, R = mod.game.dungeon, mod.game.party, mod.game.camera, rebalance
local function frame() return mod.lockstep.frame() end
local function wait_frame(f) for _ = 1, 400000 do if frame() >= f then return true end frames(1) end return false end
local drawn, PJ, LABELS = 0, nil, {}
mod.ui.native.on_draw(function()       -- projection + labels are render-time reads: taken in the dungeon pass
  drawn = drawn + 1
  local l = P.pos(0)
  if l[1] then PJ = { CAM.project(l[1], l[2], l[3]) } end
  LABELS = R.drop_labels()
end, 'dungeon')

local co = coroutine.create(function()
  check('reached f59600', wait_frame(59600))
  check('in a dungeon, not a boss floor', D.here() and not D.boss_floor(), tostring(D.floor()))
  check('on_draw "dungeon" runs', drawn > 100, tostring(drawn))
  local item
  for _, d in ipairs(D.drops()) do if d.id == 3110 then item = d end end
  check('drops(): item 3110 +2 lying at rest', item and item.plus == 2 and item.state == 1 and not item.unappraised and item.slot == 13,
        item and ('slot %d state %d plus %d'):format(item.slot, item.state, item.plus))
  local sx, sy, front = PJ and PJ[1], PJ and PJ[2], PJ and PJ[3]
  check('project(): the leader on screen, in front', front and sx > 100 and sx < 540 and sy > 100 and sy < 460, ('%.0f %.0f'):format(sx or -1, sy or -1))
  check('reached f59670', wait_frame(59670))
  local labels = LABELS
  local lab
  for _, x in ipairs(labels) do if x.text:find('+2', 1, true) then lab = x end end
  check('drop label for it, marked as the one A takes', lab and lab.reach, lab and lab.text)
  mod.screen.shot('dh_drops.bmp')
  check('reached f59720', wait_frame(59720))
  local gone = true
  for _, d in ipairs(D.drops()) do if d.slot == 13 and d.id == 3110 then gone = false end end
  check('taken: no longer in drops()', gone)

  check('reached f60000', wait_frame(60000))
  mod.screen.shot('dh_party.bmp')
  local a1, a2 = P.alpha(1), P.alpha(2)
  check('companions: an alpha per frame (faded mode)', a1 and a2 and a1 >= 0 and a2 <= 255, ('%d %d'):format(a1 or -1, a2 or -1))
  R.cfg.set('companions', 'hidden'); frames(3)
  check('hidden → alpha 0', P.alpha(1) == 0 and P.alpha(2) == 0)
  mod.screen.shot('dh_hidden.bmp'); frames(2)
  R.cfg.set('companions', 'faded')

  check('reached f64000', wait_frame(64000))
  check('boss floor', D.boss_floor(), tostring(D.floor()))
  local bs = D.bosses()
  check('bosses(): Charme (type 25)', #bs >= 1 and bs[1].type == 25, bs[1] and ('type %d hp %.0f/%.0f ai %d'):format(bs[1].type, bs[1].hp, bs[1].max_hp, bs[1].ai))
  check('no bar during the intro', #R.boss_rows() == 0)
  check('reached f65000', wait_frame(65000))
  local rows = R.boss_rows()
  check('the boss after the intro', #rows >= 1 and rows[1].hp > 0 and rows[1].max_hp >= rows[1].hp, rows[1] and ('%.0f/%.0f'):format(rows[1].hp, rows[1].max_hp))
  frames(3)
  check("the game's plate pinned on the boss", rows[1] and mod.mem.read_i32(0x438b904) == rows[1].index and (mod.mem.read_i32(0x438b908) or 0) > 0,
        ('actor %s ticks %s'):format(tostring(mod.mem.read_i32(0x438b904)), tostring(mod.mem.read_i32(0x438b908))))
  mod.screen.shot('dh_boss.bmp')
  frames(3)
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
