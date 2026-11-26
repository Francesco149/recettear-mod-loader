-- tests/lua/ui.lua — mod.ui.native + mod.gfx.apply on the REAL exe:
--   tools/rml up R --save @fresh --mods ui_demo --cfg width=854 height=480 aspect=fill ; tools/rml test R tests/lua/ui.lua
-- From the title: opens Options with the pad, the header row, page switch, rows (choice / button / scroll), Button 2
-- out of a mod page, reopen on retail's page; then a live aspect change through retail's Reset and back.
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local P = mod.input.PAD
local function press(b) mod.input.inject(b); frames(10) end
local function hold(b, n) for _ = 1, n do mod.input.inject(b); frames(1) end; frames(10) end
local ui, m = mod.ui.native, mod.mem
local function st() return ui.state() end
local function wait(f, n) for _ = 1, n or 600 do if f() then return true end frames(1) end return false end

local co = coroutine.create(function()
  check('a page registered', st().pages >= 1 and ui_demo ~= nil, ('pages %d'):format(st().pages))
  wait(function() return mod.game.title.page() == 0 and m.read_i32(0x9643520) == 0 end)
  -- @fresh: NEW GAME / ENCYCLOPEDIA / OPTIONS / EXIT (unlock-menu off) → find OPTIONS
  local codes = mod.game.title.codes()
  local k = 0
  for i, c in ipairs(codes) do if c == 2 then k = i - 1 end end
  for _ = 1, k do press(P.D) end
  press(P.A)
  check('title Options open', wait(function() return m.read_i32(0x9643524) == 2 and m.read_i32(0x9643520) == 10 end))
  check('starts on retail page', st().page == 0 and not st().header)
  local music0 = mod.game.options.get('music')
  press(P.L)   -- change a retail value first: retail marks the page dirty (0x9643560 = 1)
  check('retail page edits a value', mod.game.options.get('music') ~= music0 and m.read_i32(0x9643560) == 1)
  hold(P.U, 40)
  check('held Up stops on the header (auto-repeat ignored)', st().header and m.read_i32(0x9643530) == 0,
        ('header %s cursor %d'):format(tostring(st().header), m.read_i32(0x9643530)))
  press(P.D)
  press(P.U)
  check('Up on row 0 → header', st().header and m.read_i32(0x9643530) == 0, ('cursor %d'):format(m.read_i32(0x9643530)))
  press(P.R)
  check('Right on header → mod page', st().page >= 1 and st().row == -1, ('page %d row %d'):format(st().page, st().row))
  while ui.pages()[st().page] ~= 'Demo Page' do press(P.R) end
  press(P.D)
  local s0 = ui_demo.size
  press(P.R)
  check('Right on a choice row steps it', ui_demo.size == s0 + 1, ('size %d → %d'):format(s0, ui_demo.size))
  local music = mod.game.options.get('music')
  press(P.L)
  check('retail values untouched by our page', mod.game.options.get('music') == music)
  for _ = 1, 7 do press(P.D) end
  check('scrolled to the last row', st().row == 7 and st().top == 2, ('row %d top %d'):format(st().row, st().top))
  press(P.A)
  check('Button 1 activates a button row', ui_demo.pressed == 1)
  press(P.B)
  check('Button 2 closes Options from a mod page', wait(function() return m.read_i32(0x9643528) == 1 end, 120))   -- slide-out
  wait(function() return m.read_i32(0x9643520) == 0 end, 120)
  frames(20)
  press(P.A)
  wait(function() return m.read_i32(0x9643524) == 2 and m.read_i32(0x9643520) == 10 end)
  check('reopens on retail page', st().page == 0 and not st().header, ('page %d'):format(st().page))
  press(P.B)
  wait(function() return m.read_i32(0x9643520) == 0 end, 120)

  -- live graphics: aspect 4:3 and back through retail's Reset path
  local r0, wide0 = mod.screen.resets(), mod.screen.info().wide
  local ok = mod.gfx.apply{ aspect = '4:3' }
  check('apply aspect 4:3', ok and wait(function() return mod.screen.resets() > r0 and not mod.gfx.wanted().pending end, 120))
  local g = mod.screen.info()
  check('now 4:3', not g.wide and g.game_w * 3 == g.game_h * 4 and m.read_u32(0x5cbc04) == g.game_w, g.game_w .. 'x' .. g.game_h)
  mod.gfx.apply{ aspect = 'fill' }
  wait(function() return mod.screen.resets() > r0 + 1 and not mod.gfx.wanted().pending end, 120)
  frames(10)
  g = mod.screen.info()
  check('back to fill', g.wide == wide0 and m.read_u32(0x5cbc04) == g.view_w, g.game_w .. 'x' .. g.game_h)
  local ok2, how = mod.gfx.apply{ hud = 50, fullbg = 'cover' }
  check('hud / fullbg live (no Reset)', ok2 and how == 'live' and mod.gfx.wanted().hud == 50 and mod.gfx.wanted().fullbg == 'cover')
  mod.gfx.apply{ hud = 100, fullbg = 'auto' }
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
