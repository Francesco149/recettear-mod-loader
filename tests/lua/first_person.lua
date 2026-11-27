-- tests/lua/first_person.lua — the first-person mod (+ mod.game.camera 1.6, mod.game.party) on the REAL exe, from the
-- shop's morning (Tear beside Recette, the greeting dialog up):
--   tools/rml up R --movie tear-menu-pages --cut 195 --mods free-camera,first-person --cfg width=854 height=480 aspect=fill
--   tools/rml test R tests/lua/first_person.lua
-- Cycle 0 → 2 → free → first person → 0 (dword 0 / 2), eye at Recette's head, own billboard hidden, horizontal FOV +
-- near through the projection override, snapped yaw, idle facing = the view, W walks along the view (retail's W = the
-- pause button is swallowed), left click talks to Tear / leaves by the door, right click backs
-- out of menus, Tab = pause, leave restores retail's projection + billboard.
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

-- DirectInput stand-in: wine's headless DInput sees no keyboard, so a post on the poll (posts run in reverse prio: this
-- one before the loader's filter at -100) ORs in what retail's own bindings would: W (DIK 0x11 = binding 36) = button E (0x100) = the pause menu
mod.hook.callsite(mod.hook.calls_to(0x47b73c)[1], { prio = 100, post = function()
  if mod.input.key(0x57) then m.write_u16(0x73dddd0, bit.bor(m.read_u16(0x73dddd0), 0x100)) end
end })
local co = coroutine.create(function()
  wait(function() return mod.lockstep.frame() >= 195 end, 20000)   -- the movie's input ends at --cut 195
  check('modes registered in order', fp ~= nil and c.modes()[1] == 'free' and c.modes()[2] == 'first_person',
        table.concat(c.modes(), ','))
  check('greeting dialog', wait(function() return sc.dialog() end, 300))
  for _ = 1, 20 do if not sc.dialog() then break end press(P.A); frames(20) end
  check('house free roam', wait(function() return c.house() and not sc.dialog() and sc.stage_class() == 0 end, 300))
  -- the stand-in is real: without first person, W opens retail's pause menu
  key(0x57, true); local paused = wait(function() return sc.id() == 9 end, 60); key(0x57, false)
  check('(stand-in) W = pause without first person', paused, tostring(sc.id()))
  frames(30)
  for _ = 1, 6 do if sc.id() == 1 then break end press(P.B); frames(30) end
  wait(function() return sc.free_roam() end, 200)
  for _ = 1, 4 do if c.mode() == 0 then break end press(P.X) end
  press(P.X); press(P.X)
  check('0 → 2 → free', c.mode() == 'free' and c.retail_mode() == 2, tostring(c.mode()))
  press(P.X)
  check('→ first person (dword stays 2)', c.mode() == 'first_person' and c.retail_mode() == 2 and c.active(), tostring(c.mode()))
  frames(30)
  local me, e = party.pos(0), c.eye()
  check('eye at the head', math.abs(e[1] - me[1]) < 1e-3 and math.abs(e[3] - me[3]) < 1e-3 and math.abs(e[2] - me[2] - 2.6) < 1e-3,
        fmt(e) .. ' vs ' .. fmt(me))
  check('own billboard + shadow hidden', party.hidden())
  local m00, m11, m22, m32 = proj()
  local zn = m32 / m22
  check('horizontal FOV 100°', math.abs(m00 - 1 / math.tan(math.rad(50))) < 1e-3, ('m00 %.4f'):format(m00))
  check('near plane', math.abs(zn - (mod.screen.info().depth24 and 0.1 or 0.3)) < 1e-3, ('zn %.4f m11 %.4f'):format(zn, m11))
  -- look
  fp.yaw = 1.0; fp.pitch = 0.3
  frames(3)
  check('yaw snapped (no ease)', math.abs(c.yaw() - c.yaw_target()) < 1e-5 and math.abs(c.yaw_offset() - 1.0) < 1e-6,
        ('%.4f / %.4f'):format(c.yaw(), c.yaw_target()))
  local t = c.target(); e = c.eye()
  local fx, fz = -math.sin(c.yaw()), math.cos(c.yaw())
  local dx, dy, dz = t[1] - e[1], t[2] - e[2], t[3] - e[3]
  local n = math.sqrt(dx * dx + dy * dy + dz * dz)
  check('view = yaw + pitch', math.abs(dx / n - fx * math.cos(0.3)) < 1e-3 and math.abs(dz / n - fz * math.cos(0.3)) < 1e-3
        and math.abs(dy / n - math.sin(0.3)) < 1e-3, fmt({ dx / n, dy / n, dz / n }))
  check('standing still faces the view', math.abs(wrap(party.facing() + c.yaw())) < 1e-3,
        ('facing %.4f yaw %.4f'):format(party.facing(), c.yaw()))
  -- talk to Tear: face her, walk up with W, left click
  fp.pitch = -0.12
  local talked = false
  for _ = 1, 300 do
    local d = face_tear()
    if TEAR[sc.mode()] then talked = true; break end
    if d > 1.6 then key(0x57, true) else key(0x57, false); click() ; frames(8) end
    frames(1)
  end
  key(0x57, false)
  check('left click talks to Tear (her menu)', talked, ('mode %s'):format(tostring(sc.mode())))
  frames(10)
  check('menu: mouse released, view kept', fp.free == false and fp.captured == false and c.active(),
        ('free %s cap %s'):format(tostring(fp.free), tostring(fp.captured)))
  for _ = 1, 6 do if not TEAR[sc.mode()] then break end click(true); frames(30) end
  check('right click backs out of the menu', wait(function() return FREE_MODE(sc.mode()) and not sc.dialog() end, 120),
        ('mode %s'):format(tostring(sc.mode())))
  frames(20)
  -- W walks along the view; retail's W (button E = pause) never fires
  local best, bdot = 0, 0                              -- four headings: furniture blocks some
  for k = 0, 3 do
    fp.yaw = wrap(fp.yaw + math.pi / 2)
    frames(3)
    local p0, yw = party.pos(0), c.yaw()
    key(0x57, true); frames(25); key(0x57, false); frames(5)
    local p1 = party.pos(0)
    local mx, mz = p1[1] - p0[1], p1[3] - p0[3]
    local ml = math.sqrt(mx * mx + mz * mz)
    if ml > best then best, bdot = ml, (mx * -math.sin(yw) + mz * math.cos(yw)) / ml end
  end
  check('W walks along the view', best > 1 and bdot > 0.95, ('moved %.2f, dot %.3f'):format(best, bdot))
  check('W does not pause (blocked at the poll)', sc.id() == 1, tostring(sc.id()))
  -- Tab = pause (retail's button E), right click = back
  key(0x09, true); frames(2); key(0x09, false)
  check('Tab opens the pause menu', wait(function() return sc.id() == 9 end, 60), tostring(sc.id()))
  frames(30)
  for _ = 1, 4 do if sc.id() ~= 9 then break end click(true); frames(40) end
  check('right click closes it', wait(function() return sc.id() == 1 end, 120), tostring(sc.id()))
  frames(20)
  -- leave
  press(P.X)
  frames(5)
  check('Button 4 → retail 0', c.mode() == 0 and c.retail_mode() == 0, tostring(c.mode()))
  m00, m11 = proj()
  check('projection back to retail', math.abs(m11 - 1 / math.tan(math.rad(c.fov() / 2))) < 1e-3, ('m11 %.4f'):format(m11))
  check('billboard shown, mouse free', not party.hidden() and not fp.captured)
  local function put(x, z) m.write_f32(0x56da1d8, x); m.write_f32(0x56da1e0, z) end   -- test setup: place Recette
  local function look(Lw) fp.yaw = wrap(Lw - (c.yaw_target() - c.yaw_offset())) end
  -- the door (right wall by the stone mat): walk into it → retail's "go!" tooltip (0x56db004 = 7), left click leaves
  press(P.X); press(P.X); press(P.X)
  check('→ first person again', c.mode() == 'first_person', tostring(c.mode()))
  put(2.7, -3.79); look(-math.pi / 2); frames(5)
  key(0x57, true)
  local tip = wait(function() return m.read_i32(0x56db004) == 7 end, 60)
  key(0x57, false)
  check('walking into the door: its tooltip', tip, ('db004 %s'):format(tostring(m.read_i32(0x56db004))))
  frames(10)
  click()
  check('left click at the door leaves the shop', wait(function() return sc.id() ~= 1 end, 120), ('scene %s'):format(tostring(sc.id())))
  TEST.done = true
end)
TEAR = { [15] = true, [16] = true, [17] = true, [18] = true, [30] = true }   -- 0x438cc08: Tear's menu pages
function FREE_MODE(md) return md == 1 or md == 4 end
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
