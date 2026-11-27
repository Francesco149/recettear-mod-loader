-- tests/mods/w_probe — logs the S11 bindings' view on every change (rml.log, "[w]" lines): what each sees per scenario.
local g = mod.game
local last = {}
local function enc(v)
  if type(v) ~= 'table' then return tostring(v) end
  local t = {}
  for k, x in pairs(v) do if type(x) ~= 'table' then t[#t + 1] = k .. '=' .. tostring(x) end end
  table.sort(t)
  return table.concat(t, ' ')
end
local function watch(name, v)
  local s = enc(v)
  if last[name] ~= s then last[name] = s; mod.log(('[w] f%d %s: %s'):format(mod.lockstep.frame() or -1, name, s)) end
end
mod.on_tick(function()
  local c = g.customers.current()
  watch('cust', c and { id = c.id, name = c.name, st = c.state_name, kind = c.kind_name, item = c.item_name, ask = c.ask,
                        base = c.base, offer = c.offer, target = c.target, round = c.round, patience = c.patience } or 'none')
  if c and c.state == 15 then watch('grade', g.customers.grade()) end
  local l = g.dialog.line()
  watch('line', l and (table.concat(l.rows, ' / ') .. ' [spk ' .. tostring(l.speaker) .. ' pic ' .. tostring(l.portrait) .. ']') or 'none')
  watch('script', table.concat({ g.dialog.script() }, '/') .. ' st ' .. tostring(g.dialog.state()))
  watch('bgm', g.audio.bgm())
  watch('guild', g.guild.here() and (g.guild.mode_name() or g.guild.mode()) .. ' cur ' .. tostring(g.guild.cursor()) .. (g.guild.market() and ' market' or '') or 'no')
  watch('dungeon', g.dungeon.here() and (g.dungeon.id() .. ' F' .. g.dungeon.floor() .. ' actors ' .. #g.actors.list()) or 'no')
  watch('day', g.calendar.day() .. ' t' .. tostring(g.calendar.time()) .. ' gold ' .. tostring(g.calendar.gold()) .. ' inv ' .. tostring(g.inventory.count()))
end)
