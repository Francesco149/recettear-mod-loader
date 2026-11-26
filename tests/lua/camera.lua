-- tests/lua/camera.lua — mod.game.camera + the free-camera mod on the REAL exe, from the shop's free roam:
--   tools/rml up R --movie market-buy-display --end-at 1640 --mods free-camera ; tools/rml test R tests/lua/camera.lua
-- Button-4 cycle 0 → 2 → free → 0 with the save's dword staying 0 / 2, free untouched == retail's pose, turn via the
-- yaw target (yaw follows, restored on leave), zoom / height around retail's target, the saved mode.
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local P = mod.input.PAD
local function press(b) mod.input.inject(b); frames(12) end
local function wait(f, n) for _ = 1, n or 600 do if f() then return true end frames(1) end return false end
local c = mod.game.camera
local fc = _G.free_camera
local function dist(a, b) return math.sqrt((a[1] - b[1]) ^ 2 + (a[3] - b[3]) ^ 2) end
local function same(a, b) return a[1] == b[1] and a[2] == b[2] and a[3] == b[3] end
local function fmt(v) return ('(%.3f, %.3f, %.3f)'):format(v[1], v[2], v[3]) end

local co = coroutine.create(function()
  check('free mode registered', fc ~= nil and c.modes()[1] == 'free')
  check('house free roam', wait(function() return c.house() and mod.game.scene.stage_class() == 0 end))
  for _ = 1, 4 do if c.mode() == 0 then break end press(P.X) end
  check('retail mode 0', c.mode() == 0 and c.retail_mode() == 0, tostring(c.mode()))
  press(P.X)
  check('Button 4 → retail 2', c.mode() == 2 and c.retail_mode() == 2, tostring(c.mode()))
  frames(90)
  local e2, t2 = c.eye(), c.target()
  local yt0 = c.yaw_target()
  press(P.X)
  check('Button 4 → free (dword stays 2)', c.mode() == 'free' and c.retail_mode() == 2 and c.active(), tostring(c.mode()))
  frames(30)
  check('free untouched == retail pose', same(c.eye(), e2) and same(c.target(), t2), fmt(c.eye()) .. ' vs ' .. fmt(e2))
  -- turn
  fc.yaw = 0.6; fc.dirty = true
  frames(60)
  local d = c.yaw_target() - yt0
  check('turn → yaw target = retail + offset', math.abs(math.abs(d) - 0.6) < 1e-4 or math.abs(math.abs(d) - (2 * math.pi - 0.6)) < 1e-4,
        ('%.4f'):format(d))
  check('yaw follows', math.abs(c.yaw() - c.yaw_target()) < 1e-4, ('%.4f vs %.4f'):format(c.yaw(), c.yaw_target()))
  check('target unchanged by a turn', dist(c.target(), t2) < 0.5, fmt(c.target()))
  -- zoom / height
  fc.dist, fc.height = 30, 20
  frames(90)
  local e, t = c.eye(), c.target()
  check('zoom: orbit distance', math.abs(dist(e, t) - 30) < 0.3, ('%.3f'):format(dist(e, t)))
  check('height', math.abs((e[2] - t[2]) - 20) < 0.6, ('%.3f'):format(e[2] - t[2]))
  -- reset + leave
  fc.yaw, fc.dist, fc.height = 0, nil, nil
  frames(60)
  check('reset → retail pose again', dist(c.eye(), e2) < 0.05, fmt(c.eye()) .. ' vs ' .. fmt(e2))
  fc.yaw = 1.0
  frames(40)
  press(P.X)
  check('Button 4 → retail 0', c.mode() == 0 and c.retail_mode() == 0, tostring(c.mode()))
  check('yaw target back to retail', c.yaw_target() == yt0, ('%.4f vs %.4f'):format(c.yaw_target(), yt0))
  fc.yaw = 0
  press(P.X); press(P.X)
  check('0 → 2 → free again', c.mode() == 'free')
  -- real window messages through the loader's WndProc (what the keyboard / mouse send)
  local ffi = require('ffi')
  pcall(ffi.cdef, 'int PostMessageA(void *h, unsigned m, unsigned w, long l);')
  local hwnd = ffi.cast('void *', mod.mem.read_u32(0x73dfc7c))
  local function post(m, w, l) ffi.C.PostMessageA(hwnd, m, w, l) end
  local function xy(x, y) return y * 65536 + x end
  fc.yaw, fc.dist, fc.height = 0.8, 25, 15
  frames(5)
  post(0x100, 0x08, 0); frames(2); post(0x101, 0x08, 0xC0000001); frames(10)   -- Backspace
  check('Backspace resets', fc.yaw == 0 and fc.dist == nil and fc.height == nil,
        ('yaw %s dist %s'):format(tostring(fc.yaw), tostring(fc.dist)))
  post(0x200, 0, xy(300, 200)); frames(2)                                       -- cursor somewhere
  post(0x204, 2, xy(300, 200)); frames(2)                                       -- right button down
  for i = 1, 5 do post(0x200, 2, xy(300 + 20 * i, 200)); frames(1) end           -- drag right 100 px
  post(0x205, 0, xy(400, 200)); frames(5)
  check('right-drag right turns +yaw (owner: drag direction)', fc.yaw > 0.5, ('yaw %.3f'):format(fc.yaw))
  post(0x200, 0, xy(500, 200)); frames(5)                                       -- move without a button
  local y1 = fc.yaw
  frames(5)
  check('plain move does not turn', fc.yaw == y1)
  post(0x20A, bit.lshift(bit.band(-240, 0xffff), 16), xy(300, 200)); frames(5)  -- wheel 2 notches toward you
  check('wheel zooms out', fc.dist ~= nil and fc.dist > 18, ('dist %s'):format(tostring(fc.dist)))
  fc.yaw, fc.dist, fc.height = 0, nil, nil
  c.set_mode(nil)
  check('set_mode(nil) → retail 2', c.mode() == 2)
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
