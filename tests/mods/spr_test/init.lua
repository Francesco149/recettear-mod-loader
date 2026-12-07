-- tests/mods/spr_test — sprites.pack + overlay on Louie (chr 3) with synthetic figures: idle blue, run green (legs
-- alternate), damage red, attack yellow (a bar swings out).  `rml lua R 'return mod.game.sprites.info(3)'`.
local ffi = require('ffi')
local S = mod.game.sprites
local function figure(r, g, b, leg, arm)
  local w, h = 48, 72
  local px = ffi.new('uint8_t[?]', w * h * 4)
  local function put(x, y, cr, cg, cb)
    if x >= 0 and x < w and y >= 0 and y < h then
      local o = 4 * (y * w + x); px[o], px[o + 1], px[o + 2], px[o + 3] = cr, cg, cb, 255
    end
  end
  for y = 4, 20 do for x = 14, 30 do if (x - 22) ^ 2 + (y - 12) ^ 2 < 64 then put(x, y, 250, 210, 170) end end end
  for y = 21, 50 do for x = 14, 30 do put(x, y, r, g, b) end end
  for y = 51, 71 do
    for x = 16, 20 do put(x + leg, y, 60, 40, 20) end
    for x = 24, 28 do put(x - leg, y, 60, 40, 20) end
  end
  for x = 30, 30 + arm do for y = 30, 33 do put(x, y, 230, 230, 240) end end
  put(26, 10, 0, 0, 0)   -- an eye: faces right
  return { w = w, h = h, px = px, ax = 22, ay = 71 }
end
local frames = {
  figure(40, 80, 220, 0, 0), figure(40, 80, 220, 0, 2),
  figure(40, 200, 60, -3, 0), figure(40, 200, 60, 0, 0), figure(40, 200, 60, 3, 0), figure(40, 200, 60, 0, 0),
  figure(220, 40, 40, 0, 0),
  figure(230, 210, 40, 0, 4), figure(230, 210, 40, 0, 10), figure(230, 210, 40, 0, 16), figure(230, 210, 40, 0, 6),
}
local anims = { idle = { frames = { 1, 2 } }, run = { frames = { 3, 4, 5, 6 } }, damage = { frames = { 7 } },
                attack = { frames = { 8, 9, 10, 11 } } }
local dir = mod.dir
local def, err = S.pack(frames, anims, { atlas = dir .. 'test_atlas.tga', scale = 150,
  map = { [0] = 'idle', [1] = 'run', [2] = 'damage', [3] = 'attack', [4] = 'attack', [5] = 'attack' } })
if not def then mod.log('pack failed: ' .. tostring(err)) return end
S.save(def, dir .. 'test.spr')
local def2 = assert(S.load(dir .. 'test.spr'))
local ok, e2 = S.overlay(3, def2)
mod.log(('spr_test: %d forms, %d cells, atlas %dx%d, frame %dx%d yo %d, overlay %s %s'):format(#def.forms, #def.cells,
  def.atlas_w, def.atlas_h, def.frame_w, def.frame_h, def.y_origin, tostring(ok), tostring(e2)))
