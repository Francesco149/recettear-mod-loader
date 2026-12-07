-- tests/mods/dng_test — mod.game.dungeons: "Test Catacombs" on Jade Way (base 1), floors 1..5 with Jade Way's own
-- enemy lists except 5F: the pumpkin ghost (type 55, HP 60) instead of the crown slime; selected as Up would.
local D = mod.game.dungeons
local added = false
mod.on_tick(function()
  if added then return end
  if mod.mem.read_u8(0x438ce88) == 0 then return end           -- tables not parsed yet
  local secs = {}
  for i = 0, 59 do
    local s = D.section(1, i)
    if s.lo < 0 then break end
    if s.lo <= 4 then
      if s.lo == 4 and s.hi == 4 then s.enemies = { { 55, 0, 1 } }; s.drops = { { -1, -1, -1 } } end
      secs[#secs + 1] = s
    end
  end
  local ok, err = D.add{ id = 'testd', base = 1, name = 'Test Catacombs', floors = 5, sections = secs,
                         stats = { [55] = { hp = 60 } } }
  mod.log('dng_test: add ' .. tostring(ok) .. ' ' .. tostring(err) .. ', sections ' .. #secs)
  added = true
end)
local picked = false
mod.on_tick(function()
  if added and not picked and D.guild_cursor() == 1 then picked = D.select(1, 'testd'); mod.log('dng_test: selected') end
end)
D.on('start', function(v) mod.log('dng_test: trip start ' .. v.id) end)
D.on('end', function(v) mod.log('dng_test: trip end ' .. tostring(v and v.id)) end)
