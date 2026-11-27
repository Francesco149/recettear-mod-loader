-- tests/lua/world_dialog.lua — the dialogue line on screen over intro-dialogue-lines.
-- On: rml up R --movie intro-dialogue-lines
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and "ok   " or "FAIL ") .. name .. (detail ~= nil and (" — " .. tostring(detail)) or "")
end
local g = mod.game
local lines, order = {}, {}
local co = coroutine.create(function()
  local t = 0
  while #order < 4 and t < 6000 do        -- the movie's input ends at f320: then press A on each fully shown line
    local l = g.dialog.line()
    if l then
      local s = table.concat(l.rows, ' / ')
      if not lines[s] then lines[s] = l; order[#order + 1] = s end
      if l.revealed and (mod.lockstep.frame() or 0) > 400 and t % 40 == 0 then mod.input.inject(mod.input.PAD.A) end
    end
    t = t + 1
    coroutine.yield()
  end
  local first = lines[order[1] or '']
  check('first line', order[1] == 'Oh, for the love of... / She is still asleep.', order[1])
  check('portrait', first and first.portrait == 2, first and first.portrait)
  check('more lines follow', #order >= 3, #order)
  check('script 1/1', select(1, g.dialog.script()) == 1)
  TEST.log[#TEST.log + 1] = 'lines: ' .. table.concat(order, ' | ')
  TEST.done = true
end)
mod.on_tick(function() if coroutine.status(co) ~= 'dead' then
  local ok, err = coroutine.resume(co)
  if not ok then check('raised', false, err); TEST.done = true end
end end)
