-- ui_demo — a test page for mod.ui.native (tests/lua/ui.lua): 8 rows (scrolls), a choice, a toggle, a button.
local ui = mod.ui.native
local v = { size = 2, flag = true, n = 3, pressed = 0 }
_G.ui_demo = v
local rows = {
  ui.choice{ label = "Size", values = { 1, 2, 3, 4 }, labels = { "Small", "Medium", "Large", "Huge" },
             get = function() return v.size end, set = function(x) v.size = x end, help = "Left / Right: change" },
  ui.choice{ label = "Flag", values = { false, true }, labels = { "OFF", "ON" }, wrap = true,
             get = function() return v.flag end, set = function(x) v.flag = x end },
  ui.choice{ label = "Number", values = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 }, get = function() return v.n end, set = function(x) v.n = x end },
  { label = "Greyed", value = function() return "n/a" end, enabled = function() return false end, help = "not available" },
  ui.choice{ label = "Row 5", values = { "a", "b" }, get = function() return "a" end, set = function() end },
  ui.choice{ label = "Row 6", values = { "a", "b" }, get = function() return "b" end, set = function() end },
  ui.choice{ label = "Row 7", values = { "a", "b" }, get = function() return "a" end, set = function() end },
  ui.button{ label = "Press Me", center = true, activate = function() v.pressed = v.pressed + 1 end, help = "Button 1" },
}
ui.page("options", "Demo Page", rows)
