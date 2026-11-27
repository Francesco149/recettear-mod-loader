-- tests/lua/wardrobe.lua — the asset layer's recolour + reload and the wardrobe mod on the REAL exe:
--   tools/rml up R --save @fresh --mods wardrobe --cfg width=854 height=480 aspect=fill ; tools/rml test R tests/lua/wardrobe.lua
-- From the title Options: the Wardrobe page, presets recolour the resident field sheet (texture hash), a region edit
-- turns the preset into Custom, Button 3 fine edit, Reset All = the untouched texture again (byte-identical), a
-- device reset through retail's own Reset keeps the recolour.  Leaves preset Forest saved (restart check: TESTING).
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local P = mod.input.PAD
local function press(b) mod.input.inject(b); frames(10) end
local ui, m, A = mod.ui.native, mod.mem, mod.assets
local function st() return ui.state() end
local function wait(f, n) for _ = 1, n or 600 do if f() then return true end frames(1) end return false end
local SHEET = 'bmp/chr/chr00.bmp'
local function H() return A.hash(SHEET) or 'nil' end
local W = wardrobe

local co = coroutine.create(function()
  check('wardrobe loaded (regions, images)', W and #W.regions == 10 and #W.images >= 3,
        W and ('%d regions %d image rules'):format(#W.regions, #W.images) or 'no wardrobe global')
  wait(function() return mod.game.title.page() == 0 and m.read_i32(0x9643520) == 0 end)
  local h0 = H()
  check('field sheet resident at the title', h0 ~= 'nil', h0)
  check('preset Original at start', W.colours().hair == nil)
  local k = 0
  for i, c in ipairs(mod.game.title.codes()) do if c == 2 then k = i - 1 end end
  for _ = 1, k do press(P.D) end
  press(P.A)
  check('title Options open', wait(function() return m.read_i32(0x9643524) == 2 and m.read_i32(0x9643520) == 10 end))
  press(P.U)
  press(P.R)
  for _ = 1, 6 do if ui.pages()[st().page] == 'Wardrobe' then break end press(P.R) end
  check('Wardrobe page reachable', ui.pages()[st().page] == 'Wardrobe', tostring(ui.pages()[st().page]))
  press(P.D)   -- Preset
  press(P.R)   -- → the first preset
  frames(12)
  local p1 = W.cfg.get('preset')
  local h1 = H()
  check('Right on Preset → a palette', p1 ~= 'Original' and W.colours().hair ~= nil, p1)
  check('the field sheet reloaded recoloured', h1 ~= h0 and h1 ~= 'nil', h0 .. ' → ' .. h1)
  local tr = A.stats().transforms
  press(P.D)   -- Hair
  local hair0 = W.colours().hair
  press(P.R)
  check('a region edit makes the preset Custom (others kept)', W.cfg.get('preset') == 'Custom'
        and W.colours().eyes ~= nil and W.colours().hair ~= hair0, ('%s → %s'):format(tostring(hair0), tostring(W.colours().hair)))
  W.set('hair', '#c0262c')   -- a saturated colour (hue steps do nothing on a grey)
  press(P.C)   -- fine edit: hue
  local c0 = W.colours().hair
  press(P.R)
  check('Button 3 → hue edit steps the hue', W.colours().hair ~= c0 and ui.state().row == 1,
        ('%s → %s'):format(tostring(c0), tostring(W.colours().hair)))
  frames(12)
  check('edits reload the sheet (debounced)', A.stats().transforms > tr, ('%d → %d transforms'):format(tr, A.stats().transforms))
  for _ = 1, 12 do if ui.state().row == #W.page.rows - 1 then break end press(P.D) end
  press(P.A)   -- Reset All
  frames(12)
  check('Reset All → Original', W.cfg.get('preset') == 'Original' and W.colours().hair == nil)
  check('Original = the untouched texture (byte-identical)', H() == h0, H())
  -- a preset through a device reset (retail's own Reset path)
  W.cfg.set('preset', 'Forest'); W.apply()
  frames(4)
  local hf = H()
  check('Forest recolours', hf ~= h0, hf)
  local r0 = mod.screen.resets()
  mod.screen.lose_device()
  check('device reset happened', wait(function() return mod.screen.resets() > r0 end, 300))
  frames(10)
  check('recolour survives the device reset', H() == hf, H())
  press(P.B)
  check('Button 2 closes Options', wait(function() return m.read_i32(0x9643520) ~= 10 end, 120))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) ~= 'dead' then
    local ok, e = coroutine.resume(co)
    if not ok then check('no Lua error', false, tostring(e)); TEST.done = true end
  end
end)
