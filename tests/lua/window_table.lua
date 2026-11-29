-- tests/lua/window_table.lua — shop.fix_window_table (API 1.17) on a tier-2 save still on retail's defaults (t5 (11, 0),
-- t3 (14, 1)): the house stage moves t5 to (10, 0) and every one of its 4 cells has a floor cell beside it.
--   tools/rml up R --save TIER2.dat --mods rebalance ; tools/rml test R tests/lua/window_table.lua --timeout 900
-- (TIER2.dat: SESSIONS "S18" — a save whose bank went through retail's own expansion re-layout 0x4864fd at tier 2.)
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local m, S, P = mod.mem, mod.game.shop, mod.input.PAD
local function press(b) mod.input.inject(b); frames(12) end
local function wait(f, n) for _ = 1, n or 900 do if f() then return true end frames(1) end return false end
local function cell(x, y) return m.read_i32(0x74b28e8 + 4 * (x + 20 * y)) end
local co = coroutine.create(function()
  check('row on: defaults patched', S.fix_window_table_on() and m.read_i32(0x5cf864 + 160 + 40) == 10 and m.read_i32(0x5cf864 + 240 + 40) == 10)
  wait(function() return mod.game.scene.id() == 0 and mod.game.title.page() == 0 and m.read_i32(0x9643520) == 0 end); frames(30)
  press(P.A); wait(function() return mod.game.title.page() == 1 end, 300); frames(20); press(P.A)
  check('in the house', wait(function() return mod.game.scene.id() == 1 and mod.game.scene.free_roam() end, 1800))
  frames(30)
  local c, r = S.table(5)
  check('tier 2, the window table at (10, 0)', S.tier() == 2 and c == 10 and r == 0 and S.window_fixes == 1, ('tier %s (%s, %s) fixes %d'):format(S.tier(), c, r, S.window_fixes))
  require('ffi').cast('int (__cdecl *)(void)', 0x48960d)()
  local ok, t = true, {}
  for x = 10, 13 do
    t[#t + 1] = cell(x, 0) .. '/' .. cell(x, 1)
    if cell(x, 0) ~= 3 or cell(x, 1) ~= 0 then ok = false end
  end
  check('its 4 cells are table, each with floor in front', ok and cell(14, 0) == 0, table.concat(t, ' ') .. ' corner ' .. cell(14, 0))
  S.fix_window_table(false)
  check('off: retail\'s defaults', m.read_i32(0x5cf864 + 160 + 40) == 11 and m.read_i32(0x5cf864 + 240 + 40) == 11)
  S.fix_window_table(true)
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  elseif coroutine.status(co) == 'dead' then TEST.done = true end
end)
return 'started'
