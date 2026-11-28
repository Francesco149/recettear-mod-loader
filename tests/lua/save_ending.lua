-- tests/lua/save_ending.lua — mod.game.save 1.14 at the story ending's "Save the game?" picker, on the REAL exe:
--   tools/rml up R --movie ending-week5-paid --cut 54000 --pace turbo ; tools/rml wait R 'mod.lockstep.frame() > 54010' --timeout 900
--   tools/rml test R tests/lua/save_ending.lua --timeout 300
-- The movie continues save 67e22cc643bf, saves each morning (slots 035–040), pays, plays the ending; at f54000 the
-- "Save the game?" box is up.  Retail's picker then opens on slot 001 (empty in this save) whatever was used before.
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local P = mod.input.PAD
local function press(b) mod.input.inject(b); frames(10) end
local m, S = mod.mem, mod.game.save
local function wait(f, n) for _ = 1, n or 900 do if f() then return true end frames(1) end return false end

local seen = {}
local co = coroutine.create(function()
  local r = S.run()
  check('run: a continued game with its own slots', r and r.start == 'continue' and r.slot ~= nil and #r.slots >= 2,
        r and (r.start .. ' slot ' .. tostring(r.slot) .. ' slots ' .. #r.slots) or 'nil')
  check('scene 7, the box is up', mod.game.scene.id() == 7 and (m.read_i32(0x438af34) or 0) > 0)
  local target = S.free(41)
  S.on_picker(function(e) seen[#seen + 1] = e; return target end)
  press(P.A)                                                  -- Yes (the box starts on Yes)
  wait(function() return #seen > 0 end, 300); frames(30)
  local e = seen[1]
  check('on_picker: ending, retail cursor 001', e and e.where == 'ending' and e.cursor == 0,
        e and (e.where .. ' ' .. tostring(e.cursor)) or 'not called')
  check('cursor moved to ' .. tostring(target), S.cursor() == target, tostring(S.cursor()))
  press(P.A)                                                  -- an empty slot: written at once
  check('the Endless save went to ' .. tostring(target), wait(function() return S.bank(target).occupied end, 300))
  frames(30)
  r = S.run()
  check('it names this run', r and r.slot == target and S.slot_run(target) == r.id, r and tostring(r.slot))
  check('slot 001 still empty', not S.bank(0).occupied)
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
