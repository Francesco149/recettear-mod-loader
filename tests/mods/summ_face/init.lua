-- tests/mods/summ_face — overlays the summoners mod's cached guest sprites straight onto Louie (chr 3), Charme (27),
-- Caillou (28) from a cache dir (summ_face.txt next to this file: the cache path), to compare facing with retail's.
local S = mod.game.sprites
local f = io.open(mod.dir .. 'summ_face.txt')
local dir = f and f:read('*l'); if f then f:close() end
if not dir then mod.log('summ_face: no summ_face.txt') return end
local done = false
mod.on_tick(function()
if done then return end
done = true
for chr, who in pairs({ [3] = 'arche', [27] = 'stella', [28] = 'sana' }) do
  local def = S.load(dir .. who .. '.spr')
  if def then
    def.map = ({ arche = { [0] = 'idle', 'run', 'damage', 'attack', 'rush', 'swing' },
                 sana = { [0] = 'idle', 'run', 'damage', 'attack', 'cast' },
                 stella = { [0] = 'idle', 'run', 'damage', 'attack', 'rush', 'stitch', 'block' } })[who]
    mod.log('summ_face: ' .. who .. ' ' .. tostring(S.overlay(chr, def, def.map)))
  end
end
end)
