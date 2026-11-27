-- store_demo — tests/lua/store.lua: mod.store, mod.config pages + presets, a pause-menu page.
local ui = mod.ui.native
_G.store_demo = { cfg = mod.config, store = mod.store, loads = {}, pressed = 0 }
mod.store.on_load(function(reason, slot) store_demo.loads[#store_demo.loads + 1] = reason .. ':' .. tostring(slot) end)
store_demo.cfg_page = mod.config.page{ title = "Demo Settings" }
local p = ui.page("pause", "Demo Notes", {})
p.width = 440
p.on_open = function(page)
  page.rows = {
    { label = "Visits", value = function() return tostring(mod.store.get("visits", 0)) end,
      step = function(d) mod.store.set("visits", mod.store.get("visits", 0) + d) end, help = "Left / Right: count (kept with the save)" },
    { label = "Day", value = function() return tostring((mod.game.calendar.day() or 0) + 1) end },
    ui.button{ label = "Press Me", center = true, activate = function() store_demo.pressed = store_demo.pressed + 1 end },
  }
end
store_demo.page = p
