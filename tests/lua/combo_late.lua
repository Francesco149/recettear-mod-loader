-- tests/lua/combo_late.lua — customers.on_combo_break (reasons, keep) and orders.late_pickups on the REAL exe (API 1.16).
-- One case per movie (openrecet probes/mod-loader-s17-combo-and-late-orders.md has the frames):
--   tools/rml up R --movie request-refused-nothing --pace turbo ; tools/rml lua R 'CASE = "nothing"' ; tools/rml test R tests/lua/combo_late.lua
--   CASE = "nothing" (request-refused-nothing), "lowball" (buy-lowball-walkout), "incomplete" (order-return-incomplete),
--          "week3" (shop-session-week3: haggle / over budget are not kept), "late" (order-late-pickup, late pickups on)
-- No mods: the test registers its own handler (keeps lowball / no_stock / no_goods, like the rebalance mod).
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local C, O, m = mod.game.customers, mod.game.orders, mod.mem
local function frame() return mod.lockstep.frame() end
local function wait_frame(f) for _ = 1, 200000 do if frame() >= f then return true end frames(1) end return false end
local KEEP = { lowball = true, no_stock = true, no_goods = true }
local breaks = {}
C.on_combo_break(function(e)
  breaks[#breaks + 1] = e
  e.frame = frame()
  return KEEP[e.reason] == true
end)
local function seen(reason)
  for _, e in ipairs(breaks) do if e.reason == reason then return e end end
end
local function list()
  local t = {}
  for _, e in ipairs(breaks) do t[#t + 1] = ('%s x%d f%d'):format(e.reason, e.combo, e.frame) end
  return table.concat(t, ', ')
end

local CASES = {}
-- request answered "Nothing": 17 f5814, 18 f5881, 11 f5965, retail zeroes the streak at f5966
function CASES.nothing()
  check('reached f6060', wait_frame(6060))
  local e = seen('no_stock')
  check('break: no_stock (request answered Nothing)', e and e.kind == 1 and e.frame >= 5960 and e.frame <= 5975, list())
  check('the streak survives the visit', (C.combo() or 0) >= 1, tostring(C.combo()))
end
-- a seller turned away by a low offer: 9 f4948, 11 f5035, zeroed f5036
function CASES.lowball()
  check('reached f5170', wait_frame(5170))
  local e = seen('lowball')
  check('break: lowball (kind 0)', e and e.kind == 0 and e.frame >= 5030 and e.frame <= 5045, list())
  check('the streak survives the visit', (C.combo() or 0) >= 1, tostring(C.combo()))
end
-- an order pickup without the goods: 17 f7486 (zeroed f7487), 18 f7544, 11 f7589
function CASES.incomplete()
  check('reached f7660', wait_frame(7660))
  local e = seen('no_goods')
  check('break: no_goods at 17', e and e.state == 17 and e.frame >= 7480 and e.frame <= 7495, list())
  check('the streak survives 11 (re-zeroed each tick)', (C.combo() or 0) >= 1, tostring(C.combo()))
end
-- haggling: shelf haggle-back f4162, request over budget f6110, request haggle-back f7321 — not kept
function CASES.week3()
  check('reached f7400', wait_frame(7400))
  local h, o = seen('haggle'), seen('over_budget')
  check('break: haggle (shelf, f4162)', h and h.frame >= 4155 and h.frame <= 4170, list())
  check('break: over_budget (f6110)', o and o.frame >= 6100 and o.frame <= 6120, list())
  local kept = 0
  for _, e in ipairs(breaks) do if KEEP[e.reason] then kept = kept + 1 end end
  check('no break kept on this session', kept == 0, list())
end
-- the late visit: opening f7288 queues kind 4; Louie walks in f8458; retail scolds (b5a8 5)
function CASES.late()
  check('late pickups on', O.late_pickups(true))
  check('reached f8470', wait_frame(8470))
  local q = (C.queue() or {})
  local late = false
  for _, r in ipairs(q) do if r.kind == 4 then late = true end end
  check('a late record in the queue', late)
  check('the late visit runs the pickup machine (b5a8 4)', m.read_i32(0x730b5a8) == 4, tostring(m.read_i32(0x730b5a8)))
  for _ = 1, 2000 do if (m.read_i32(0x730b534) or 0) >= 3 then break end frames(1) end
  local line = m.read_cstr(m.read_u32(0x730b270) or 0, 256) or ''
  check('the late line on screen (line 18)', line:find('order', 1, true) ~= nil or line:find('next', 1, true) ~= nil, line)
  check('its late line patched in', m.read_u8(0x463daf) == 18 and m.read_u8(0x46467b) == 0x90, ('%d %d'):format(m.read_u8(0x463daf), m.read_u8(0x46467b)))
  for _ = 1, 3000 do if (m.read_i32(0x730b534) or 0) == 0 then break end frames(1) end
  check('visit over: retail bytes for the next visit', m.read_u8(0x463daf) == 16 or (m.read_i32(0x730b534) or 0) ~= 0)
  O.late_pickups(false)
  check('off: retail\'s bytes', m.read_u8(0x46331a) == 5 and m.read_u8(0x463daf) == 16 and m.read_u8(0x46467b) == 0x66)
end

local co = coroutine.create(function()
  local f = CASES[CASE or '']
  check('case ' .. tostring(CASE), f ~= nil)
  if f then f() end
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
