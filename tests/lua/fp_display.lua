-- tests/lua/fp_display.lua — first person at a table: left click opens retail's display menu (cc04 = 1 over cc08 1),
-- the mouse is released there and right click backs out (Button 2, not the pause menu); the counter by left click.  From market-buy-display's
-- end (Recette beside the left shelf):
--   tools/rml up R --movie market-buy-display --cut 1640 --mods free-camera,first-person --cfg width=854 height=480 aspect=fill
--   tools/rml test R tests/lua/fp_display.lua
TEAR = { [15] = true, [16] = true, [17] = true, [18] = true, [30] = true }   -- 0x438cc08: Tear's menu pages
FREE_MODE = function(md) return md == 1 or md == 4 end
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local P = mod.input.PAD
local function press(b) mod.input.inject(b); frames(12) end
local function wait(f, n) for _ = 1, n or 600 do if f() then return true end frames(1) end return false end
local c, party, sc = mod.game.camera, mod.game.party, mod.game.scene
local fp = _G.first_person
local m = mod.mem
local ffi = require('ffi')
pcall(ffi.cdef, 'int PostMessageA(void *h, unsigned m, unsigned w, long l);')
local hwnd = ffi.cast('void *', m.read_u32(0x73dfc7c))
local function post(msg, w, l) ffi.C.PostMessageA(hwnd, msg, w, l or 0) end
local function key(vk, down) post(down and 0x100 or 0x101, vk, down and 0 or 0xC0000001) end
local function click(right) post(right and 0x204 or 0x201, right and 2 or 1); post(right and 0x205 or 0x202, 0) end
local function proj() return m.read_f32(0x73de2dc), m.read_f32(0x73de2dc + 20), m.read_f32(0x73de2dc + 40), m.read_f32(0x73de2dc + 56) end
local function wrap(a) return a - 2 * math.pi * math.floor((a + math.pi) / (2 * math.pi)) end
local function fmt(v) return ('(%.3f, %.3f, %.3f)'):format(v[1], v[2], v[3]) end
-- point the view at slot 2 (Tear): forward (−sin L, cos L) → L = atan2(−dx, dz); the offset is from retail's target
local function face_tear()
  local me, t = party.pos(0), party.pos(2)
  local dx, dz = t[1] - me[1], t[3] - me[3]
  fp.yaw = wrap(math.atan2(-dx, dz) - (c.yaw_target() - c.yaw_offset()))
  return math.sqrt(dx * dx + dz * dz)
end

local co = coroutine.create(function()
  wait(function() return mod.lockstep.frame() >= 1640 end, 20000)   -- the movie's input ends at --cut 1640
  check('house free roam', wait(function() return sc.free_roam() end, 600), ('mode %s'):format(tostring(sc.mode())))
  for _ = 1, 4 do if c.mode() == 2 then break end press(P.X) end
  check('set_mode first person', c.set_mode('first_person'))
  frames(20)
  check('free roam: mouse captured', fp.free == true and fp.captured == true)
  fp.yaw = wrap(math.pi / 2 - (c.yaw_target() - c.yaw_offset()))     -- look −x (the left shelf)
  frames(5)
  key(0x57, true); frames(3); key(0x57, false); frames(10)
  click(); frames(60)
  check('left click opens the display menu', sc.submenu() == 1, ('cc04 %s'):format(tostring(sc.submenu())))
  check('menu: mouse released, view kept', fp.free == false and fp.captured == false and c.active())
  for _ = 1, 6 do if sc.submenu() == 0 then break end click(true); frames(40) end
  check('right click backs out', sc.submenu() == 0 and sc.id() == 1, ('cc04 %s scene %s'):format(tostring(sc.submenu()), tostring(sc.id())))
  frames(10)
  check('free roam again', sc.free_roam() and fp.free == true)
  -- the counter (retail's own spot: counter-move-tables f581, facing −x): left click → its prompt / menu
  local function put(x, z) m.write_f32(0x56da1d8, x); m.write_f32(0x56da1e0, z) end   -- test setup: place Recette
  local function look(Lw) fp.yaw = wrap(Lw - (c.yaw_target() - c.yaw_offset())) end
  put(-0.08, 8.89); look(math.pi / 2); frames(10)
  m.write_f32(0x56da1f0, 3.0); m.write_f32(0x56da1f8, 3.0); frames(2)   -- Tear (slot 2) aside: she wins when closer
  click()
  check('left click at the counter (its prompt / menu, not Tear)', wait(function() return not sc.free_roam() end, 90) and not TEAR[sc.mode()],
        ('mode %s dlg %s'):format(tostring(sc.mode()), tostring(sc.dialog())))
  frames(30)
  for _ = 1, 6 do if FREE_MODE(sc.mode()) and not sc.dialog() then break end click(true); frames(40) end
  check('right click backs out of it', wait(function() return sc.free_roam() end, 120), ('mode %s'):format(tostring(sc.mode())))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
