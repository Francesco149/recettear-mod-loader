-- tests/mods/summ_all — selects every summoners guest (Arche on Louie, Stella on Charme, Sana on Caillou) the first
-- tick the Adventurers' Guild list is up (as Left / Right would), and logs the list's titles.
local A = mod.game.adventurers
local done = false
mod.on_tick(function()
  if done or mod.mem.read_i32(0x438b1c0) ~= 11 or (mod.mem.read_i32(0x6a49b5c) or 0) == 0 then return end
  done = true
  for base, id in pairs({ [0] = 'arche', [1] = 'stella', [2] = 'sana' }) do mod.log(('summ_all: %s on %d: %s'):format(id, base, tostring(A.select(base, id)))) end
end)
