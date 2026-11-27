-- tests/mods/interp_shots — interpolation pictures (S10).  For each lockstep frame F in frames.txt (one per line,
-- gitignored): at F the game target still holds frame F-1 → real_<F-1>.bmp; at F+1 it holds F → real_<F>.bmp, then
-- frame F replayed at α = 0 / 0.5 / 1 → a0_<F>.bmp, a05_<F>.bmp, a1_<F>.bmp (game buffer).  a1 must equal real_<F>;
-- a0 ≈ real_<F-1> where draws matched (pre-transformed 2D and unmatched draws show F).  Needs interp_census=1.
local frames, i, pend = {}, 1, nil
local f = io.open(mod.dir .. "frames.txt")
if f then for l in f:lines() do local n = tonumber(l) if n then frames[#frames + 1] = n end end f:close() end
table.sort(frames)
local g = mod.gfx
local function p(name) return mod.dir .. name .. ".bmp" end
mod.on_frame(function()
  local fr = mod.lockstep.frame()
  if pend and fr >= pend + 1 then
    g.interp_replay(-1, p("real_" .. pend))
    g.interp_replay(0, p("a0_" .. pend)); g.interp_replay(0.5, p("a05_" .. pend)); g.interp_replay(1, p("a1_" .. pend))
    local s = g.interp()
    mod.log(string.format("interp_shots: %d draws %d matched %d lerped %d", pend, s.draws, s.matched, s.lerped))
    pend = nil
  end
  if not pend and frames[i] and fr >= frames[i] then
    g.interp_replay(-1, p("real_" .. (fr - 1)))
    pend = fr; i = i + 1
  end
end)
