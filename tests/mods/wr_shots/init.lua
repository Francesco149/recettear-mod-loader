-- tests/mods/wr_shots — S8 scene sheets: a shot (shot_<path>_<n>_<frame>.bmp next to this file) whenever one of
-- Recette's recolourable pictures is on screen — first sight, then every 600 frames while it shows, ≤ 4 per picture.
-- With the wardrobe mod + a movie: `rml up R --movie S --pace turbo --mods wardrobe,wr_shots --modcfg wardrobe.preset=P`.
local WANT = { "bmp/chr/chr00.bmp", "01recette_", "dot_recet", "pause_bg_rete" }
local seen = {}
mod.on_frame(function()
  local fr = mod.lockstep.active() and mod.lockstep.frame() or mod.frame()
  if fr % 15 ~= 0 then return end
  local ok, d = pcall(mod.screen.draws)
  if not ok or not d then return end
  for _, q in ipairs(d) do
    local p = q.path or ""
    for _, w in ipairs(WANT) do
      if p:find(w, 1, true) then
        local s = seen[p] or { n = 0, last = -1e9 }
        seen[p] = s
        if s.n < 4 and fr - s.last >= 600 and fr > 60 then
          local name = p:gsub("[/%.]", "_")
          if mod.screen.shot(("%sshot_%s_%d_%d.bmp"):format(mod.dir, name, s.n, fr)) then
            s.n, s.last = s.n + 1, fr
            mod.log("wr_shots:", p, fr)
          end
        end
      end
    end
  end
end)
