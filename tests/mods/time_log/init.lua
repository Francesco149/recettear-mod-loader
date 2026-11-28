-- tests/mods/time_log — the day's periods as they pass: "[time] f<frame> period a→b owed x scene s" in rml.log.
local t, m = mod.game.time, mod.mem
TIMELOG = {}
_G.TIMELOG = TIMELOG
local last
local owe_at = mod.config.get('owe_at') or -1
mod.on_tick(function()
  local f = mod.lockstep.frame() or -1
  if owe_at >= 0 and f == owe_at then
    local bank = 0x44e3798 + (m.read_i32(0x438b1e0) or 0) * 0x2dfc8
    m.write_i32(bank + 4 * 0xb382, 1)
    mod.log('[time] f' .. f .. ' owed flag set by the test')
  end
  local cur = { period = t.period(), owed = t.owed(), scene = m.read_i32(0x438b1c0), day = mod.game.calendar.day() }
  if last and (cur.period ~= last.period or cur.owed ~= last.owed or cur.scene ~= last.scene) then
    local e = { frame = f, from = last.period, period = cur.period, owed_before = last.owed, owed = cur.owed,
                scene_before = last.scene, scene = cur.scene, day = cur.day }
    TIMELOG[#TIMELOG + 1] = e
    mod.log(('[time] f%d day %s period %s→%s owed %s→%s scene %s→%s'):format(f, tostring(cur.day), tostring(last.period),
            tostring(cur.period), tostring(last.owed), tostring(cur.owed), tostring(last.scene), tostring(cur.scene)))
  end
  last = cur
end)
