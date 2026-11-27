-- tests/mods/reshape_dump — what changes in a sprite's draw at an animation step (S12.4).  For `count` frames from
-- lockstep frame `from`: every matched UP draw whose shape changed (lerp & 4) → "reshape:" lines with frame k-1's and
-- frame k's vertices (x y z | u v), the world translation and the draw's size.  Needs interp_census=1.
local g, bit = mod.gfx, require("bit")
local from, count = tonumber(mod.config.get('from')) or 1360, tonumber(mod.config.get('count')) or 12
local function vs(d)
  local t = {}
  for i, v in ipairs(d.verts or {}) do
    if i <= 12 then t[#t + 1] = ("(%.3f %.3f %.3f|%.3f %.3f)"):format(v[1], v[2], v[3], v[#v - 1], v[#v]) end
  end
  return table.concat(t, " ")
end
mod.on_frame(function()
  local fr = mod.lockstep.frame()
  if fr < from or fr >= from + count then return end
  local cur, prev = g.interp_draws("cur"), g.interp_draws("prev")
  for i, d in ipairs(cur) do
    if bit.band(d.lerp, 4) ~= 0 and d.match >= 0 then
      local q = prev[d.match + 1]
      mod.log(("reshape: f%d draw %d nv %d stride %d world t (%.3f %.3f %.3f)\n   k-1: %s\n   k  : %s"):format(
        fr - 1, i, d.nv, d.stride, d.world[13], d.world[14], d.world[15], vs(q), vs(d)))
    end
  end
end)
