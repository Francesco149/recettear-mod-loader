-- tests/mods/interp_probe — high refresh numbers for runs without the dev server (cutestation, tools/win_steam.py):
-- plays seq.txt (rd-style taps, one token per tick: U D L R A B C X Y 1..5, ".", "*N"; gitignored, optional) from the
-- first tick, and every 5 s logs presents/s, ticks/s, the present interval (mean / sd / max) and α coherence from
-- mod.gfx.interp_trace() — "interp_probe: …" lines in rml.log.
local g = mod.gfx
if not (g and g.interp_trace) then mod.log("interp_probe: needs API 1.9") return end
local BTN = { R = 0x1, L = 0x2, U = 0x4, D = 0x8, A = 0x10, B = 0x20, C = 0x40, X = 0x80, Y = 0x100,
              ["1"] = 0x200, ["2"] = 0x400, ["3"] = 0x800, ["4"] = 0x1000, ["5"] = 0x2000 }
local q = {}
local f = io.open(mod.dir .. "seq.txt")
if f then
  for tok in f:read("*a"):gmatch("%S+") do
    local body, n = tok:match("^(.-)%*(%d+)$")
    body = body or tok; n = tonumber(n) or 1
    local m = 0
    if body ~= "." then for c in body:gmatch(".") do m = m + (BTN[c] or 0) end end
    for _ = 1, n do q[#q + 1] = m end
  end
  f:close()
end
local qi = 1
mod.on_tick(function() local m = q[qi]; if m then qi = qi + 1; if m ~= 0 then mod.input.inject(m) end end end)

local last, t0, p0, k0 = nil, nil, 0, 0
mod.on_frame(function()
  local s = g.interp()
  if not t0 then t0, p0, k0 = s.now, s.presents, mod.tick() return end
  if s.now - t0 < 5000 then return end
  local dt = (s.now - t0) / 1000
  local tr, ds, back, worst = g.interp_trace(600), {}, 0, 0
  for i = 2, #tr do
    local a, b = tr[i - 1], tr[i]
    if b.t > t0 then
      ds[#ds + 1] = b.t - a.t
      if b.frame == a.frame then
        if b.alpha < a.alpha then back = back + 1 end
        if b.alpha < 1 and s.tick_ms then worst = math.max(worst, math.abs((b.alpha - a.alpha) - (b.t - a.t) / s.tick_ms)) end
      end
    end
  end
  local n, sum, sq, mx = #ds, 0, 0, 0
  for _, d in ipairs(ds) do sum = sum + d; sq = sq + d * d; if d > mx then mx = d end end
  local mean = n > 0 and sum / n or 0
  local sd = n > 0 and math.sqrt(math.max(0, sq / n - mean * mean)) or 0
  mod.log(("interp_probe: on %s fps %d hz %.0f | %.1f presents/s %.1f ticks/s | interval %.2f ms sd %.2f max %.2f | "
           .. "alpha back-steps %d worst %.4f | draws %d matched %d lerped %d conflicts %d | replay %.3f ms | real %d | late %d")
          :format(tostring(s.on), s.fps, s.hz, (s.presents - p0) / dt, (mod.tick() - k0) / dt, mean, sd, mx, back, worst,
                  s.draws, s.matched, s.lerped, s.conflicts, s.ms_replay, s.real_presents, s.late or 0))
  t0, p0, k0 = s.now, s.presents, mod.tick()
end)

-- detail every 5 s: present return cadence vs α sample time, holds (raw α ≥ 1), tick lateness (render − nominal)
local d0 = nil
mod.on_frame(function()
  local s = g.interp()
  if not d0 then d0 = s.now return end
  if s.now - d0 < 5000 or not g.interp_ticklate then return end
  d0 = s.now
  local tr = g.interp_trace(700)
  local holds, rawmax, gaps, n, sgap, sq, misses = 0, 0, {}, 0, 0, 0, 0
  local period = 1000 / (s.hz > 1 and s.hz or 60)
  for i = 2, #tr do
    local a, b = tr[i - 1], tr[i]
    if b.raw >= 1 then holds = holds + 1 end
    if b.raw > rawmax then rawmax = b.raw end
    local gap = b.t - a.t                      -- α sample spacing (what the eye sees if frames flip every vblank)
    n = n + 1; sgap = sgap + gap; sq = sq + gap * gap
    if b.t - a.t > period * 1.5 then misses = misses + 1 end
  end
  -- the shown moment (state time) should advance by exactly one period per present
  local dst, dn, dsq, dsum, dbad = 0, 0, 0, 0, 0
  for i = 2, #tr do
    local d = tr[i].st - tr[i - 1].st
    if tr[i].t - tr[i - 1].t < period * 1.5 then
      dn = dn + 1; dsum = dsum + d; dsq = dsq + d * d
      if math.abs(d - period) > period * 0.25 then dbad = dbad + 1 end
    end
  end
  local dmean = dn > 0 and dsum / dn or 0
  local dsd = dn > 0 and math.sqrt(math.max(0, dsq / dn - dmean * dmean)) or 0
  local mean = n > 0 and sgap / n or 0
  local sd = n > 0 and math.sqrt(math.max(0, sq / n - mean * mean)) or 0
  local lt = g.interp_ticklate(300)
  local lm, lx, ls = 0, 0, {}
  for _, v in ipairs(lt) do lm = lm + v; if v > lx then lx = v end; ls[#ls + 1] = v end
  table.sort(ls)
  lm = #lt > 0 and lm / #lt or 0
  mod.log(("interp_probe: shown step %.2f sd %.3f ms, off by >25%%: %d of %d"):format(dmean, dsd, dbad, dn))
  mod.log(("interp_probe: detail | sample gap %.2f sd %.2f, >1.5 periods %d | holds %d raw max %.2f | tick late mean %.2f p95 %.2f max %.2f ms")
          :format(mean, sd, misses, holds, rawmax, lm, ls[math.max(1, math.floor(#ls * 0.95))] or 0, lx))
end)

-- once, 20 s in: the raw present timings (t = α sample / submit, after = Present returned) → rml.log
local dumped, tstart = false, nil
mod.on_frame(function()
  local s = g.interp()
  tstart = tstart or s.now
  if dumped or s.now - tstart < 20000 then return end
  dumped = true
  local tr, out = g.interp_trace(120), {}
  for i = 1, #tr do
    local x = tr[i]
    out[#out + 1] = ("%.3f %.3f %.3f %.3f %d"):format(x.t - tr[1].t, x.after - tr[1].t, x.st - tr[1].st, x.raw, x.frame)
  end
  mod.log("interp_probe: dump t after st raw frame\n" .. table.concat(out, "\n"))
end)
