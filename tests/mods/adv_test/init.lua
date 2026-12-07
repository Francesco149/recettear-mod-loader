-- tests/mods/adv_test — mod.game.adventurers: a variant "Test Hero" on Louie (base 0) with the spr_test figures, a
-- plain portrait, its own stats / fee; selected at the first tick the guild's list is up (as Right would).
local ffi = require('ffi')
local S, A = mod.game.sprites, mod.game.adventurers
-- a 512×512 portrait: a purple disc on transparency
local function portrait(path)
  local W = 512
  local px = ffi.new('uint8_t[?]', W * W * 4)
  for y = 0, W - 1 do for x = 0, W - 1 do
    local o = 4 * (y * W + x)
    if (x - 256) ^ 2 + (y - 300) ^ 2 < 150 ^ 2 then px[o], px[o + 1], px[o + 2], px[o + 3] = 200, 60, 160, 255 end
  end end
  local f = assert(io.open(path, 'wb'))
  f:write(string.char(0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 2, 32, 0x28))
  for i = 0, W * W - 1 do local o = 4 * i f:write(string.char(px[o + 2], px[o + 1], px[o], px[o + 3])) end
  f:close()
end
local function figure(r, g, b, leg, arm)
  local w, h = 48, 72
  local px = ffi.new('uint8_t[?]', w * h * 4)
  local function put(x, y, cr, cg, cb)
    if x >= 0 and x < w and y >= 0 and y < h then local o = 4 * (y * w + x); px[o], px[o + 1], px[o + 2], px[o + 3] = cr, cg, cb, 255 end
  end
  for y = 4, 20 do for x = 14, 30 do if (x - 22) ^ 2 + (y - 12) ^ 2 < 64 then put(x, y, 250, 210, 170) end end end
  for y = 21, 50 do for x = 14, 30 do put(x, y, r, g, b) end end
  for y = 51, 71 do for x = 16, 20 do put(x + leg, y, 60, 40, 20) end for x = 24, 28 do put(x - leg, y, 60, 40, 20) end end
  for x = 30, 30 + arm do for y = 30, 33 do put(x, y, 230, 230, 240) end end
  return { w = w, h = h, px = px, ax = 22, ay = 71 }
end
local frames = { figure(200, 60, 160, 0, 0), figure(200, 60, 160, 0, 2), figure(40, 200, 60, -3, 0), figure(40, 200, 60, 3, 0),
                 figure(220, 40, 40, 0, 0), figure(230, 210, 40, 0, 6), figure(230, 210, 40, 0, 14) }
local def = assert(S.pack(frames, { idle = { frames = { 1, 2 } }, run = { frames = { 3, 4 } }, damage = { frames = { 5 } },
  attack = { frames = { 6, 7 } } }, { atlas = mod.dir .. 'adv_atlas.tga', scale = 150,
  map = { [0] = 'idle', [1] = 'run', [2] = 'damage', [3] = 'attack', [4] = 'attack', [5] = 'attack' } }))
portrait(mod.dir .. 'adv_portrait.tga')
assert(A.add{ id = 'testy', base = 0, name = 'Testy', title = 'Test Hero Testy',
  profile = { 'Testy', 'A test variant of Louie.', 'Own stats, own record.', 'Uses swords.' },
  portrait = mod.dir .. 'adv_portrait.tga', sprite = def, fee = { base = 7, per = 1 },
  stats = { lv1 = { hp = 99, sp = 50, at = 30, df = 20 }, lv100 = { hp = 999 } } })
local done = false
mod.on_tick(function()
  if not done and A.guild_row() == 0 and mod.mem.read_i32(0x6a49b5c) ~= 0 then
    done = A.select(0, 'testy')
    mod.log('adv_test: selected testy: ' .. tostring(done))
  end
end)
mod.log('adv_test: ready')
