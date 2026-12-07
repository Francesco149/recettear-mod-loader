-- tests/mods/summ_map — presses Up once on the Adventurers' Guild dungeon map while Jade Way is highlighted (the
-- summoners mod's Tonkiness Catacombs), through the pad filter like the player's key.
local done = false
mod.on_tick(function()
  local m = mod.mem
  if not done and m.read_i32(0x438b1c0) == 11 and (m.read_i32(0x6a49b48) or 0) ~= 0 and m.read_i32(0x6a49b50) == 1
     and (m.read_i32(0x6a49b4c) or 0) == 0 then
    mod.input.inject(mod.input.PAD.U); done = true; mod.log('summ_map: Up')
  end
end)
