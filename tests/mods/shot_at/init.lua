-- tests/mods/shot_at — back-buffer shot at frame 600 (~10 s) into the mod's folder, for hosts without rml's
-- dev-server client (e.g. a Steam launch on Windows).
mod.on_frame(function()
  if mod.frame() == 600 then mod.log("shot_at:", mod.screen.shot(mod.dir .. "shot600.bmp")) end
end)
