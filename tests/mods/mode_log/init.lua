-- tests/mods/mode_log — logs scene mode (0x438b1c0), stage (0x438b4dc), guild sub-screens (list 0x6a49b5c, bag 0x6a49b60,
-- dungeon map 0x6a49b48, floor list 0x6a49b4c) and the dungeon (0x438b4c8 / floor 0x438b4cc) at every change, with the
-- lockstep frame: where a movie goes.
local m, last = mod.mem, ''
mod.on_tick(function()
  local s = ('mode %d stage %d list %d bag %d map %d floors %d d %d f %d'):format(m.read_i32(0x438b1c0), m.read_i32(0x438b4dc),
    m.read_i32(0x6a49b5c), m.read_i32(0x6a49b60), m.read_i32(0x6a49b48), m.read_i32(0x6a49b4c), m.read_i32(0x438b4c8), m.read_i32(0x438b4cc))
  if s ~= last then mod.log(('mode_log f%d %s'):format(mod.lockstep.frame(), s)); last = s end
end)
