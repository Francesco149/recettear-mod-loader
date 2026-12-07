-- setup_demo — tests/lua/setup.lua: a first-time setup that writes into mod.data_dir with mod.fs + mod.image.
local fs, image = mod.fs, mod.image
mod.setup.progress(0, 'drawing')
local img = image.new(8, 4)
for y = 0, 3 do for x = 0, 7 do img:set(x, y, x * 32, y * 64, 200, x < 4 and 255 or 128) end end
mod.setup.progress(0.5, 'writing')
assert(fs.write(fs.join(mod.data_dir, 'demo.tga'), img:tga()))
assert(fs.write(fs.join(mod.data_dir, 'demo_rle.tga'), img:tga{ rle = true }))
assert(fs.write(fs.join(mod.data_dir, 'sub', 'demo.bmp'), img:bmp()))
local env = {
  'running=' .. tostring(mod.setup.running), 'done=' .. tostring(mod.setup.done), 'needed=' .. tostring(mod.setup.needed),
  'store=' .. tostring(mod.store ~= nil), 'steam=' .. type(mod.steam.app), 'game_dir=' .. fs.game_dir,
}
assert(fs.write(fs.join(mod.data_dir, 'info.txt'), table.concat(env, '\n') .. '\n'))
mod.setup.progress(1, 'done')
mod.log('setup ran')
