-- tests/mods/summ_pick — presses Right once in the Adventurers' Guild list (cursor on an adventurer): the summoners
-- mod's guest on that row, through the pad filter like the player's key.
local done = false
mod.on_tick(function()
  local m = mod.mem
  if not done and m.read_i32(0x438b1c0) == 11 and (m.read_i32(0x6a49b5c) or 0) ~= 0 and (m.read_i32(0x5c5a9c) or 0) > 0 then
    mod.input.inject(mod.input.PAD.R); done = true; mod.log('summ_pick: Right')
  end
end)
