-- tests/lua/interp.lua — high refresh (S10, core/interp.h) on the REAL exe, free play (no lockstep: the pump runs on
-- the real clock).  Run on `rml up R --save 5816458d --cfg width=854 height=480 aspect=fill fps=144 vsync=off`, in
-- the shop (tap "A .*90 A .*90 A .*120" from the title).  Checks: present rate = fps while the game ticks at 60
-- (no speed change), the shown moment steps exactly one period per present, replay at α = 1 = retail's frame byte for byte, draws matched with
-- no lock conflicts, fps 0 ↔ N live, interpolation back after a device reset.
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local g = mod.gfx
local function frames(n) for _ = 1, n do coroutine.yield() end end
local function slurp(p) local f = io.open(p, 'rb'); if not f then return nil end local s = f:read('*a'); f:close(); return s end
local function rates(ms)   -- presents / s and ticks / s over ~ms of wall time
  local a0, t0 = g.interp(), mod.tick()
  repeat coroutine.yield() until g.interp().now - a0.now >= ms
  local a1 = g.interp()
  local dt = (a1.now - a0.now) / 1000
  return (a1.presents - a0.presents) / dt, (mod.tick() - t0) / dt, a1.real_presents - a0.real_presents
end

local co = coroutine.create(function()
  local s = g.interp()
  check('interpolation on', s.on and s.recording, ('fps %d hz %.0f'):format(s.fps, s.hz))
  frames(30)
  local pr, tr = rates(3000)
  check('present rate = target', math.abs(pr - s.hz) < s.hz * 0.15, ('%.1f presents/s, target %.0f'):format(pr, s.hz))
  check('game speed unchanged (60 ticks/s)', math.abs(tr - 60) < 3, ('%.1f ticks/s'):format(tr))

  local tr = g.interp_trace(200)
  local period = 1000 / s.hz
  local n, sum, sq, back = 0, 0, 0, 0
  for i = 2, #tr do
    if tr[i].t - tr[i - 1].t < period * 1.5 then
      local d = tr[i].st - tr[i - 1].st
      if d < 0 then back = back + 1 end
      n = n + 1; sum = sum + d; sq = sq + d * d
    end
  end
  local mean = n > 0 and sum / n or 0
  local sd = n > 0 and math.sqrt(math.max(0, sq / n - mean * mean)) or 99
  check('shown moment advances one period per present', back == 0 and math.abs(mean - period) < 0.05 and sd < 0.1,
        ('step %.3f ms (period %.3f) sd %.3f, %d back-steps'):format(mean, period, sd, back))

  s = g.interp()
  check('draws matched, no lock conflicts', s.draws > 20 and s.matched > s.draws / 2 and s.conflicts == 0,
        ('%d draws %d matched %d lerped, %d conflicts'):format(s.draws, s.matched, s.lerped, s.conflicts))
  check('no unsupported calls', next(s.notes) == nil)

  g.interp_set{ fps = 0, census = true }   -- census: the game target holds retail's own frame k at on_frame
  frames(5)
  os.remove('interp_real.bmp'); os.remove('interp_a1.bmp'); os.remove('interp_a0.bmp')
  g.interp_replay(-1, 'interp_real.bmp'); g.interp_replay(1, 'interp_a1.bmp'); g.interp_replay(0, 'interp_a0.bmp')
  local r, a1, a0 = slurp('interp_real.bmp'), slurp('interp_a1.bmp'), slurp('interp_a0.bmp')
  check('replay at alpha 1 = retail frame (bytes)', r and a1 and #r > 1000 and r == a1, r and a1 and (#r .. ' / ' .. #a1) or 'no shot')
  check('replay at alpha 0 differs (the shop moves)', a0 and a0 ~= r)

  g.interp_set{ fps = 0, census = false }
  frames(10)
  local p0, rp0 = rates(1000)
  local s0 = g.interp()
  check('fps 0 = retail presents only', s0.on == false and math.abs(p0) < 1, ('%.1f replays/s'):format(p0))
  g.interp_set{ fps = s.fps }
  frames(10)

  local r0 = mod.screen.resets()
  mod.screen.lose_device()
  for _ = 1, 120 do coroutine.yield(); if mod.screen.resets() > r0 then break end end
  frames(30)
  pr = rates(1500)
  check('interpolating again after a device reset', mod.screen.resets() > r0 and math.abs(pr - s.hz) < s.hz * 0.15,
        ('%d reset(s), %.1f presents/s'):format(mod.screen.resets() - r0, pr))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
