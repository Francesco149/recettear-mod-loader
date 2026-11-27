-- tests/mods/ui_perf — the dev overlay's cost on runs without the dev server (tools/win_steam.py): shows the overlay
-- at tick `at` (config, default 300; 0 = never: the baseline) and logs "ui_perf: …" every 5 s.
local ui, at = mod.ui, tonumber(mod.config.get('at')) or 300
local t0, k0, f0, frames = os.clock(), 0, 0, 0
local clock = mod.gfx and mod.gfx.interp and function() return mod.gfx.interp().now / 1000 end or os.clock
mod.on_tick(function() if at > 0 and mod.tick() == at then ui.show(true) end end)
mod.on_frame(function()
  frames = frames + 1
  local t = clock()
  if k0 == 0 then t0, k0, f0 = t, mod.tick(), frames return end
  if t - t0 < 5 then return end
  local s = ui.stats and ui.stats() or {}
  mod.log(('ui_perf: overlay %s | %.1f ticks/s %.1f frames/s | build %.3f ms x %d/s (lua %.3f) | draw %.3f ms x %d/s')
          :format(tostring(ui.show()), (mod.tick() - k0) / (t - t0), (frames - f0) / (t - t0),
                  s.build_ms or -1, s.builds or -1, s.lua_ms or -1, s.draw_ms or -1, s.draws or -1))
  t0, k0, f0 = t, mod.tick(), frames
end)
