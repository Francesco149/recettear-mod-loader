-- tests/lua/interp_late.lua — the late view (S10.1): a camera mode's late(p) re-aims the view per display refresh.
-- Same run as interp.lua (free play in the shop, fps=144 vsync=off).  A test mode keeps retail's pose and turns the
-- late view by LT.off rad around the eye.  Checks: late at offset 0 = retail's frame bytes (same view floats), an
-- offset changes the picture, late() false = untouched, the pump calls it once per refresh.
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local g, c = mod.gfx, mod.game.camera
local function frames(n) for _ = 1, n do coroutine.yield() end end
local function slurp(p) local f = io.open(p, 'rb'); if not f then return nil end local s = f:read('*a'); f:close(); return s end
local function shot(a, p) os.remove(p); g.interp_replay(a, p); return slurp(p) end
LT = { on = true, off = 0, calls = 0 }
c.add_mode{ name = 'late_test', order = 999,
  pose = function() return true end,
  late = function(p)
    LT.calls = LT.calls + 1
    if not LT.on then return false end
    if LT.off ~= 0 then
      local e, t = p.eye, p.target
      local dx, dz = t[1] - e[1], t[3] - e[3]
      local cs, sn = math.cos(LT.off), math.sin(LT.off)
      t[1], t[3] = e[1] + dx * cs - dz * sn, e[3] + dx * sn + dz * cs
    end
    return true
  end }

local co = coroutine.create(function()
  local fps = g.interp().fps
  for _ = 1, 3 do   -- retail's camera mode 2 first (mod modes ride on it): Button 4
    if c.retail_mode() == 2 then break end
    mod.input.inject(mod.input.PAD.X); frames(20)
  end
  check('late_test mode on', c.set_mode('late_test') and c.active(), tostring(c.mode()) .. ' retail ' .. tostring(c.retail_mode()))
  g.interp_set{ fps = 0, census = true }
  frames(10)
  local real = shot(-1, 'late_real.bmp')
  local a1 = shot(1, 'late_a1.bmp')
  check('late view at offset 0 = retail frame (bytes)', real and a1 and #real > 1000 and real == a1)
  LT.off = 0.3
  local turned = shot(1, 'late_turn.bmp')
  local nd = 0
  if turned and real then for i = 55, #real, 97 do if real:byte(i) ~= turned:byte(i) then nd = nd + 1 end end end
  check('late view offset turns the picture', nd > 1000, nd .. ' sampled bytes differ')
  LT.on = false
  local off = shot(1, 'late_off.bmp')
  check('late() false = frame as recorded', off == real)
  LT.on, LT.off = true, 0
  g.interp_set{ fps = fps, census = false }
  frames(10)
  local s0, n0 = g.interp(), LT.calls
  frames(30)
  local s1 = g.interp()
  local pr, lc = s1.presents - s0.presents, LT.calls - n0
  check('late() once per refresh', pr > 30 and math.abs(lc - pr) <= 2 and s1.late - s0.late >= pr - 2,
        ('%d presents, %d late calls, %d used'):format(pr, lc, s1.late - s0.late))
  c.set_mode(nil)
  frames(3)
  n0 = LT.calls; frames(10)
  check('no late calls after leaving the mode', LT.calls == n0)
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
