-- tests/mods/shot_frames — output shots at the lockstep frames listed in frames.txt (one per line; written next
-- to this file as shot_<frame>.bmp).  For movie replays (`rml up R --movie S --mods shot_frames`): the frames
-- are deterministic, so the same list gives the same pictures under any backend / scale.  Without lockstep the
-- frames are rendered frames (mod.frame()).  frames.txt is written per run (gitignored).
local frames, i = {}, 1
local f = io.open(mod.dir .. "frames.txt")
if f then for l in f:lines() do local n = tonumber(l) if n then frames[#frames + 1] = n end end f:close() end
table.sort(frames)
mod.on_frame(function()
  local fr = mod.lockstep.active() and mod.lockstep.frame() or mod.frame()
  if frames[i] and fr >= frames[i] then
    local ok, err = mod.screen.shot(mod.dir .. "shot_" .. frames[i] .. ".bmp")
    if ok then mod.log("shot_frames:", frames[i], "at", fr); i = i + 1 end
  end
end)
