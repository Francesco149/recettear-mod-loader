-- tests/lua/save.lua — mod.game.save 1.14: the run, the pause Save page's first cursor, the overwrite box, on the REAL exe:
--   tools/rml up R --movie newgame-plus --cut 1135 --pace turbo ; tools/rml wait R 'mod.lockstep.frame() > 1140'
--   tools/rml test R tests/lua/save.lua --timeout 400
-- The movie: a New Game + from slot 001 (Endless) of save c062daff8848 (slots 001–006 and 008–011 hold data, 007 is
-- free); cut in the house before its own pause.  Retail's Save page starts on 001 (the source save).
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
local ESC = require('ffi').cast('void (__cdecl *)(void)', 0x45337b)
local ENT, CNT, SEL, SUB = 0x74b2844, 0x73e154c, 0x74b2878, 0x74b2880
local BOX, BOXCUR, BOXTXT = 0x438af34, 0x438ac24, 0x438af3c
local function entries() local t = {} for i = 0, m.read_i32(CNT) - 1 do t[#t + 1] = m.read_i32(ENT + 4 * i) end return t end
local function goto_entry(type_)
  local idx
  for i, t in ipairs(entries()) do if t == type_ then idx = i - 1 end end
  for _ = 1, 8 do if m.read_i32(SEL) == idx then break end press(P.D) end
  return m.read_i32(SEL) == idx
end
local function pause()
  for _ = 1, 20 do
    frames(30)
    if mod.game.scene.id() == 9 then frames(30); return true end
    if mod.game.scene.id() == 1 and m.read_i32(0x6a49998) == 0 then ESC() end
  end
  return false
end
local function box_up() return (m.read_i32(BOX) or 0) > 0 end
local function box_text() return (m.read_cstr(BOXTXT, 200) or '') .. '|' .. (m.read_cstr(BOXTXT + 256, 200) or '') end
local function title_ready() return mod.game.scene.id() == 0 and mod.game.title.page() == 0 and m.read_i32(0x9643520) == 0 end

local seen_picker, seen_over = {}, {}
local co = coroutine.create(function()
  local r = S.run()
  check('run after New Game +: start ng_plus, no slot yet', r and r.start == 'ng_plus' and r.slot == nil and type(r.id) == 'string',
        r and (r.start .. ' ' .. tostring(r.slot)) or 'nil')
  local id = r and r.id
  check('last_slot = the source save (001)', S.last_slot() == 0, tostring(S.last_slot()))
  check('free() = 007, free(8) = 041 (012–040 hold data)', S.free() == 6 and S.free(8) == 40, tostring(S.free()) .. ' ' .. tostring(S.free(8)))
  check('the source save is another game', S.same_run(0) == false and S.slot_run(6) == nil)

  S.on_picker(function(e) seen_picker[#seen_picker + 1] = e; if not (e.run and e.run.slot) then return S.free() end end)
  S.on_overwrite(function(e)
    seen_over[#seen_over + 1] = e
    if not e.same_run then return { text = ('File %03d holds another game.\nOverwrite it?'):format(e.slot + 1), no = true } end
  end)

  check('pause', pause())
  check('Save entry', goto_entry(3))
  press(P.A)
  wait(function() return m.read_i32(SUB) > 0 end, 120); frames(40)
  local e = seen_picker[1]
  check('on_picker: pause, retail cursor 001', e and e.where == 'pause' and e.cursor == 0,
        e and (e.where .. ' ' .. tostring(e.cursor)) or 'not called')
  check('cursor moved to the free slot 007', S.cursor() == 6 and m.read_i32(0x74b2820) == 4, tostring(S.cursor()))

  press(P.U)                                       -- 006: occupied, another game
  check('cursor up → 006', S.cursor() == 5, tostring(S.cursor()))
  local before = select(1, S.checksum(5))
  press(P.A)
  wait(box_up, 60); frames(10)
  local o = seen_over[1]
  check('on_overwrite: slot 006, another game', o and o.slot == 5 and o.same_run == false and o.where == 'pause'
        and o.bank and o.bank.occupied, o and tostring(o.slot) or 'not called')
  check('the box shows our text', box_text() == 'File 006 holds another game.|Overwrite it?', box_text())
  check('the box starts on No', m.read_i32(BOXCUR) == 1, tostring(m.read_i32(BOXCUR)))
  press(P.A)                                       -- No
  wait(function() return not box_up() end, 60); frames(20)
  check('No: 006 untouched', select(1, S.checksum(5)) == before)

  press(P.D)                                       -- 007: empty → written at once
  press(P.A)
  check('saved into 007', wait(function() return S.bank(6).occupied end, 300))
  wait(function() return S.run() and S.run().slot == 6 end, 120)
  r = S.run()
  check('run: slot 007, same id', r and r.slot == 6 and r.id == id, r and tostring(r.slot))
  frames(60)
  check('007 names this run', S.slot_run(6) == id and S.same_run(6), tostring(S.slot_run(6)))

  press(P.A)                                       -- 007 again: our own game → retail's box, on Yes
  wait(box_up, 60); frames(10)
  check('own slot: retail text, starts on Yes', box_text():sub(1, 16) == 'Overwriting file' and m.read_i32(BOXCUR) == 0
        and seen_over[2] and seen_over[2].same_run == true, box_text())
  press(P.R); press(P.A)                           -- No
  wait(function() return not box_up() end, 60); frames(20)

  -- back to the title: no run; Continue 007: the run comes back from its file
  press(P.B); wait(function() return m.read_i32(SUB) == 0 end, 120); frames(5)
  goto_entry(4); press(P.A)
  wait(function() return m.read_i32(0x74b2830) > 20 end, 300)
  press(P.A)
  check('title', wait(title_ready, 900))
  frames(30)
  check('no run at the title', S.run() == nil)
  local codes = mod.game.title.codes()
  for i, c in ipairs(codes) do if c == 1 then for _ = 1, 8 do if mod.game.title.cursor() == i - 1 then break end press(P.D) end end end
  press(P.A)
  wait(function() return mod.game.title.page() == 1 end, 300); frames(20)
  for _ = 1, 100 do
    local c = m.read_i32(0x9643530)
    if c == 6 then break end
    press(c < 6 and P.D or P.U)
  end
  press(P.A)
  wait(function() return S.run() ~= nil end, 300)
  r = S.run()
  check('Continue 007: the same run, start continue', r and r.id == id and r.start == 'continue' and r.slot == 6,
        r and (r.id .. ' ' .. r.start) or 'nil')
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
