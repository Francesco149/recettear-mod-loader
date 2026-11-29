-- tests/lua/discard.lua — inventory.discard_at_home (API 1.17) through the rebalance row: the house pause Items page
-- offers retail's Use / Throw Away, Throw Away takes the item out of storage, and nothing is left in the dungeon drop
-- queue.  tools/rml up R --save 64d43650865f --mods rebalance ; tools/rml test R tests/lua/discard.lua --timeout 900
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local m, I, P = mod.mem, mod.game.inventory, mod.input.PAD
local function press(b) mod.input.inject(b); frames(12) end
local function wait(f, n) for _ = 1, n or 900 do if f() then return true end frames(1) end return false end
local co = coroutine.create(function()
  check('row on: patched', I.discard_at_home_on() == true and m.read_u8(0x47ffbe) == 0x90)
  wait(function() return mod.game.scene.id() == 0 and mod.game.title.page() == 0 and m.read_i32(0x9643520) == 0 end); frames(30)
  press(P.A); wait(function() return mod.game.title.page() == 1 end, 300); frames(20); press(P.A)
  check('in the house', wait(function() return mod.game.scene.id() == 1 and mod.game.scene.free_roam() end, 1800))
  frames(30)
  local n0, h0 = I.count(), I.raw(0)
  require('ffi').cast('void(__cdecl*)(void)', 0x45337b)()          -- ESC: the pause menu
  frames(90); press(P.D); frames(30); press(P.A); frames(60)         -- Status → Items
  press(P.A); frames(30)                                            -- the first item: Use / Throw Away
  check('the choice opened in the house', m.read_i32(0x74b28a4) == 1, tostring(m.read_i32(0x74b28a4)))
  press(P.D); press(P.A); frames(20)                                -- Throw Away
  check('one item fewer in storage', I.count() == n0 - 1, ('%d → %d'):format(n0, I.count()))
  press(P.A); press(P.B); frames(20); press(P.B); frames(20); press(P.B)
  check('back in free roam', wait(function() return mod.game.scene.free_roam() end, 600))
  frames(10)
  check('drop queue empty at home', m.read_i32(0x438b550) == 0 and m.read_i32(0x438b554) == -1, ('%d 0x%x'):format(m.read_i32(0x438b550), m.read_i32(0x438b554)))
  I.discard_at_home(false)
  check('off: retail\'s bytes', m.read_u8(0x47ffbe) == 0x0f and m.read_u8(0x4819a5) == 0x7c and m.read_u8(0x4819db) == 0x0f)
  I.discard_at_home(true)
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  elseif coroutine.status(co) == 'dead' then TEST.done = true end
end)
return 'started'
