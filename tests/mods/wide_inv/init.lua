-- tests/mods/wide_inv — widescreen inventory: at each lockstep frame in frames.txt (gitignored, one per line;
-- `every N` on a line = also every N frames) write shot_<f>.bmp + inv_<f>.txt (mod.screen.draws(): the frame's 2D
-- quads by texture, virtual 640×480, action C/S/L/R).  For `rml up R --movie S --mods wide_inv --cfg aspect=…`.
local frames, every, i, nxt = {}, 0, 1, nil
local f = io.open(mod.dir .. "frames.txt")
if f then
  for l in f:lines() do
    local e = l:match("^every%s+(%d+)")
    if e then every = tonumber(e) else local n = tonumber(l) if n then frames[#frames + 1] = n end end
  end
  f:close()
end
table.sort(frames)
nxt = every > 0 and every or nil
local function dump(fr)
  local out = io.open(mod.dir .. "inv_" .. fr .. ".txt", "w")
  if not out then return end
  for _, d in ipairs(mod.screen.draws()) do
    out:write(string.format("%s %-5s n%-3d %6.1f %6.1f %6.1f %6.1f  %s\n", d.act, d.kind, d.n, d.x0, d.y0, d.x1, d.y1, d.path))
  end
  out:close()
end
mod.on_frame(function()
  local fr = mod.lockstep.active() and mod.lockstep.frame() or mod.frame()
  local want = (frames[i] and fr >= frames[i]) or (nxt and fr >= nxt)
  if not want then return end
  local ok = mod.screen.shot(mod.dir .. "shot_" .. fr .. ".bmp")
  if ok then
    dump(fr)
    while frames[i] and fr >= frames[i] do i = i + 1 end
    while nxt and fr >= nxt do nxt = nxt + every end
  end
end)
