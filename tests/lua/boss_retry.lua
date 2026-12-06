-- tests/lua/boss_retry.lua — dungeon floor_end / hold_floor_end / snapshot / restore / reload_floor + ui.native yes_no
-- (API 1.19) through the rebalance Boss Retry row, on crown-slime-wipe (Jade Way 5F, the crown slime wipes the party; the
-- movie is cut before its own A presses at the defeat).  Arm 1: the box comes up over the defeat, the result screen is
-- held, Yes reloads the floor with the floor-start bag / HP / record, the boss back at full HP, control back after the
-- intro.  Arm 2: a second (forced) defeat, No → the game's own result screen as a defeat.
--   tools/rml up R --movie crown-slime-wipe --cut 36200 --pace turbo --mods rebalance --modcfg rebalance.boss_retry=true ;
--   tools/rml test R tests/lua/boss_retry.lua --timeout 3600        (pictures: <run>/br_*.bmp)
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local D, R, ui, PAD = mod.game.dungeon, rebalance, mod.ui.native, mod.input.PAD
local function until_(f, n) for _ = 1, n do if f() then return true end frames(1) end return false end
local function press(bits) mod.input.inject(bits); frames(2); mod.input.inject(0); frames(6) end
local function shot(name) mod.screen.shot(name .. '.bmp') end
local co = coroutine.create(function()
  check('API 1.19 pieces', D.snapshot and D.reload_floor and ui.yes_no and true or false)
  check('reached the boss floor', until_(function() return D.boss_floor() and R.retry.snap end, 400000))
  local snap = R.retry.snap
  check('floor start saved', snap and snap.hp and snap.hp > 0, snap and ('dungeon %d floor %d HP %.1f'):format(snap.dungeon, snap.floor + 1, snap.hp))
  check('the party falls', until_(function() return (D.floor_end()) == 1 end, 60000))
  local f0 = mod.lockstep.frame()
  check('the box comes up', until_(function() return ui.yes_no_up() end, 400), tostring(mod.lockstep.frame() - f0))
  frames(60)
  shot('br_box')
  local kind, timer = D.floor_end()
  check('the result screen is held', kind == 1 and timer < 118 and mod.mem.read_i32(0x438b1c0) ~= 9, ('kind %d timer %d'):format(kind, timer))
  local bag_before = {}
  for i = 0, 37 do bag_before[i] = mod.mem.read_i32(0x438b5ec + 4 * i) end
  press(PAD.A)                                                   -- Yes (the box starts on it)
  check('reload requested', until_(function() return (D.floor_end()) == 0 end, 200), tostring((D.floor_end())))
  check('the floor loads', until_(function() return (mod.mem.read_i32(0x6a49964) or 1) == 0 and (mod.mem.read_i32(0x6a49954) or 1) == 0 end, 2000))
  check('snapshot kept for the next try', R.retry.snap == snap and R.retry.box == nil)
  check('same floor', D.floor() == snap.floor and D.id() == snap.dungeon, ('%s/%s'):format(D.id(), D.floor()))
  local hp = D.leader().hp
  check('HP as the floor began', math.abs((hp or -1) - snap.hp) < 0.01, ('%.1f vs %.1f'):format(hp or -1, snap.hp))
  local same, changed = true, 0
  for i = 0, 37 do
    local h = mod.mem.read_i32(0x438b5ec + 4 * i)
    if h ~= snap.bag[i] then same = false end
    if bag_before[i] ~= snap.bag[i] then changed = changed + 1 end
  end
  check('bag as the floor began', same, ('%d slots had changed on the floor'):format(changed))
  local rec = mod.mem.read_bytes(0x44e3798 + (mod.mem.read_i32(0x438b1e0) or 0) * 0x2dfc8 + 0x2ceb0 + 0x6c * snap.chara, 0x6c)
  check('chara record as the floor began', rec == snap.record)
  check('control back after the intro', until_(function() return D.control() and (D.floor_end()) == 0 and (D.hud_slide() or 1) < 0.5 and #D.bosses() > 0 end, 6000))
  frames(2)
  shot('br_again')
  local b = D.bosses()[1]
  check('the boss is back, full HP', b and b.hp == b.max_hp, b and ('%.0f / %.0f'):format(b.hp, b.max_hp))
  frames(60)
  check("the game's plate pinned on the boss (no hit yet)", b and mod.mem.read_i32(0x438b904) == b.index and (mod.mem.read_i32(0x438b908) or 0) > 0,
        ('actor %s ticks %s'):format(tostring(mod.mem.read_i32(0x438b904)), tostring(mod.mem.read_i32(0x438b908))))
  check('the party is up', mod.mem.read_i32(0x56db048) == 0 and (D.floor_end()) == 0, tostring(mod.mem.read_i32(0x56db048)))
  -- arm 2: fall again, answer No → the game's own result screen as a defeat (0x74b2f64 = 1, the pause scene 9)
  mod.mem.write_i32(0x74b2f64, 0)
  mod.mem.write_f32(0x56db0bc, 0); mod.mem.write_i32(0x438be98, 1)
  check('the box again', until_(function() return ui.yes_no_up() end, 400))
  frames(40)
  press(PAD.R)                                                   -- to No
  press(PAD.A)
  check('No: the box gone, the defeat runs on', until_(function() return not ui.yes_no_up() and select(2, D.floor_end()) >= 118 end, 200))
  for _ = 1, 120 do                                              -- Tear's first-defeat lecture (~900 ticks) / the Button-1 wait
    if mod.mem.read_i32(0x74b2f64) == 1 and mod.mem.read_i32(0x438b1c0) == 9 then break end
    press(PAD.A) frames(12)
  end
  frames(60)
  shot('br_no')
  check("No: the game's own result screen (a defeat)", mod.mem.read_i32(0x74b2f64) == 1 and mod.mem.read_i32(0x438b1c0) == 9,
        ('kind %s scene %s'):format(tostring(mod.mem.read_i32(0x74b2f64)), tostring(mod.mem.read_i32(0x438b1c0))))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
