-- label_shots — a sheet of mod.ui.native.label styles over the title screen, one BMP (label_shots.bmp in this
-- folder) at frame `at` (rml_mods.cfg label_shots.at, default 400).  Faces differ per machine (GDI): run it on the
-- Windows box (tools/win_steam.py TAG --mods label_shots) to see what players get.
local ui = mod.ui.native
local FACES = { "Comic Sans MS", "Comic Sans MS", "Comic Sans MS", "Comic Sans MS", "Comic Sans MS", "Comic Sans MS" }
local FAT = { 0, 1, 2, 3, 0, 1 }   -- fat per row
local at = tonumber(mod.config.get("at")) or 400
local function style(face, sel, fat)
  local s = {}
  for k, v in pairs(sel and ui.STYLE.menu_sel or ui.STYLE.menu) do s[k] = v end
  s.face = face
  s.fat = fat
  return s
end
local tr = mod.sym.va("title_render") or 0x49c644
for _, site in ipairs(mod.hook.calls_to(tr)) do
  mod.hook.callsite(site, { post = function()
    ui.fill(0, 0, 640, 480, 0xff283c78)
    for i, f in ipairs(FACES) do
      local y = 40 + (i - 1) * 70
      ui.draw_label(ui.label("Customers", style(f, false, FAT[i])), 110, y)
      ui.draw_label(ui.label("Encyclopedia", style(f, false, FAT[i])), 110, y + 30)
      ui.draw_label(ui.label("Customers", style(f, true, FAT[i])), 330, y + 10)
      ui.text(450, y, f .. ' fat ' .. FAT[i], 0xff7f7f7f, 0.7)
    end
  end })
end
local done
mod.on_frame(function()
  if not done and mod.frame() >= at then done = true; mod.screen.shot(mod.dir .. "\\label_shots.bmp") end
end)
