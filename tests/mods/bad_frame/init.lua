-- tests/mods/bad_frame — on_frame cb errors at frame 120: the loader disables that cb, the game runs on.
mod.on_frame(function() if mod.frame() == 120 then error("bad_frame: deliberate on_frame error") end end)
mod.on_frame(function() if mod.frame() == 600 then mod.log("still alive at frame 600") end end)
