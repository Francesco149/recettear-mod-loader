-- tests/mods/rt_census — where retail renders off-screen (the high-refresh replay's blind spot, SESSIONS S12.3).
-- Logs every start / end of the three users of the scene render target, by their counters (openrecet
-- widescreen-2d-and-projection.md "The scene render target"): wobble 0x6a49994 (the live scene drawn off-screen every
-- frame for 0x5c5938 frames), crossfade 0x6a49990 (one capture frame, then 30 frames of its picture fading),
-- capture 0x6a4999c (pause / skip prompt: one capture + one blur frame).  "rt_census:" lines in rml.log.
local mem, g = mod.mem, mod.game
local W = { { "wobble", 0x6a49994 }, { "crossfade", 0x6a49990 }, { "capture", 0x6a4999c } }
local on, t0, n = {}, {}, {}
mod.on_frame(function()
  for _, w in ipairs(W) do
    local v = mem.read_i32(w[2]) or 0
    if v > 0 and not on[w[1]] then
      on[w[1]], t0[w[1]] = true, mod.tick(); n[w[1]] = (n[w[1]] or 0) + 1
      mod.log(("rt_census: %s start tick %d scene %s dungeon %s len %d"):format(w[1], mod.tick(), tostring(g.scene.name()),
              tostring(g.dungeon and g.dungeon.here()), w[1] == "wobble" and (mem.read_i32(0x5c5938) or 0) or 0))
    elseif v == 0 and on[w[1]] then
      on[w[1]] = false
      mod.log(("rt_census: %s end tick %d (%d ticks)"):format(w[1], mod.tick(), mod.tick() - t0[w[1]]))
    end
  end
end)
