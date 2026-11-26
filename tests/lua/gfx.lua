-- tests/lua/gfx.lua — the graphics layer on the REAL exe (rml test R tests/lua/gfx.lua).  backend=d3d9 (the default);
-- any display / width / height / scale.  Geometry vs the game globals, output + game-buffer shots, and a device loss
-- driven through retail's own lost-device path (Present → DEVICELOST → TestCooperativeLevel → free RTs → Reset → reload).
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local function bmp_size(path)   -- BITMAPINFOHEADER biWidth / biHeight
  local f = io.open(path, 'rb'); if not f then return nil end
  local h = f:read(26); f:close()
  if not h or #h < 26 then return nil end
  local function u32(o) local a, b, c, d = h:byte(o + 1, o + 4); return a + b * 256 + c * 65536 + d * 16777216 end
  return u32(18), u32(22)
end
local function shot(path, which)
  os.remove(path)
  local ok, err = mod.screen.shot(path, which)
  if not ok then return nil, err end
  for _ = 1, 30 do coroutine.yield(); local w, h = bmp_size(path); if w then return w, h end end
  return nil, 'no file'
end

local co = coroutine.create(function()
  local g = mod.screen.info()
  check('backend d3d9', g.backend == 9, tostring(g.backend))
  check('picture is 4:3', g.base_w * 3 == g.base_h * 4 or math.abs(g.base_w * 3 - g.base_h * 4) <= 4, g.base_w .. 'x' .. g.base_h)
  check('picture fits the output', g.base_w <= g.out_w and g.base_h <= g.out_h and g.off_x * 2 + g.base_w <= g.out_w + 1,
        ('%dx%d in %dx%d @%d,%d'):format(g.base_w, g.base_h, g.out_w, g.out_h, g.off_x, g.off_y))
  check('game buffer = picture x scale', g.game_w == g.base_w * g.scale and g.game_h == g.base_h * g.scale)
  check('retail globals 0x5cbc04/08 = game buffer', mod.mem.read_u32(0x5cbc04) == g.game_w and mod.mem.read_u32(0x5cbc08) == g.game_h,
        mod.mem.read_u32(0x5cbc04) .. 'x' .. mod.mem.read_u32(0x5cbc08))
  check('depth D24S8', g.depth24 == 1)

  frames(5)
  local w, h = shot('gfx_out.bmp', 'output')
  check('output shot = output size', w == g.out_w and h == g.out_h, tostring(w) .. 'x' .. tostring(h))
  w, h = shot('gfx_game.bmp', 'game')
  check('game shot = game buffer size', w == g.game_w and h == g.game_h, tostring(w) .. 'x' .. tostring(h))

  -- device loss through retail's path
  local r0, p0, f0 = mod.screen.resets(), mod.screen.presents(), mod.frame()
  check('lose_device accepted', mod.screen.lose_device() == true)
  for _ = 1, 120 do coroutine.yield(); if mod.screen.resets() > r0 then break end end
  check('retail called Reset', mod.screen.resets() == r0 + 1, tostring(mod.screen.resets() - r0) .. ' reset(s)')
  frames(30)
  check('frames continue after the reset', mod.frame() > f0 + 20 and mod.screen.presents() > p0 + 20,
        (mod.frame() - f0) .. ' frames / ' .. (mod.screen.presents() - p0) .. ' presents')
  check('retail RT texture rebuilt (0x73de648)', mod.mem.read_u32(0x73de648) ~= 0)
  w, h = shot('gfx_game2.bmp', 'game')
  check('game buffer back after the reset', w == g.game_w and h == g.game_h, tostring(w) .. 'x' .. tostring(h))
  w, h = shot('gfx_out2.bmp', 'output')
  check('output back after the reset', w == g.out_w and h == g.out_h, tostring(w) .. 'x' .. tostring(h))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
