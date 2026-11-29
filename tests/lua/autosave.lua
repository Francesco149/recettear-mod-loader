-- tests/lua/autosave.lua — save.write / save.tag (API 1.17) and the rebalance Autosave row: the morning autosave goes
-- to File 100 through retail's own write, tagged, with this game's run; a file saved by hand is never replaced.
--   tools/rml up R --save 64d43650865f --mods rebalance ; tools/rml test R tests/lua/autosave.lua --timeout 900
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local m, S, P, R = mod.mem, mod.game.save, mod.input.PAD, rebalance
local function press(b) mod.input.inject(b); frames(12) end
local function wait(f, n) for _ = 1, n or 900 do if f() then return true end frames(1) end return false end
local co = coroutine.create(function()
  wait(function() return mod.game.scene.id() == 0 and mod.game.title.page() == 0 and m.read_i32(0x9643520) == 0 end); frames(30)
  press(P.A); wait(function() return mod.game.title.page() == 1 end, 300); frames(20); press(P.A)
  check('in the house', wait(function() return mod.game.scene.id() == 1 and mod.game.scene.free_roam() end, 1800))
  frames(80)
  check('no autosave straight after a load', not (S.bank(99) or {}).occupied)
  local run = S.run()
  R.autosave_forget()
  check('the morning autosave ran', wait(function() return (S.bank(99) or {}).occupied end, 300))
  local st, comp = S.checksum(99)
  check('File 100: this game, checksum good', st == comp and S.bank(99).day == mod.game.calendar.day() and S.bank(99).gold == mod.game.calendar.gold(),
        ('%s/%s day %s'):format(tostring(st), tostring(comp), tostring(S.bank(99).day)))
  check('tagged autosave, with the run', S.tag(99) == 'autosave' and S.slot_run(99) == (run and run.id), tostring(S.tag(99)))
  check('the header\'s last slot untouched', S.last_slot() == 18 or S.last_slot() == run.slot, tostring(S.last_slot()))
  local f = io.open('save.dat', 'rb'); local size = f and f:seek('end'); if f then f:close() end
  check('save.dat on disk', size and size > 18000000, tostring(size))
  check('a file saved by hand is not an autosave target', R.autosave_ok(run.slot) == false and R.autosave_ok(99) == true, tostring(run.slot))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
