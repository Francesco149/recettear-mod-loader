-- tests/lua/fusion.lua — guild.recipe / fusion_plan / fusion_policy / on_fusion_box (API 1.17) on guild-fusion-confirm,
-- with the rebalance Fusion row: the box gains a "Uses …" row and Yes consumes exactly the planned copies.
--   tools/rml up R --movie guild-fusion-confirm --pace turbo --mods rebalance --modcfg rebalance.fusion=best|plain …
--   tools/rml test R tests/lua/fusion.lua --timeout 3600     (POLICY = "retail" | "plain" set first)
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local G, I = mod.game.guild, mod.game.inventory
local function bag() local t = {} for i = 0, I.count() - 1 do local h = I.raw(i) t[h] = (t[h] or 0) + 1 end return t end
local co = coroutine.create(function()
  local pol = POLICY or 'retail'
  check('policy ' .. pol, G.fusion_policy_now() == pol, G.fusion_policy_now())
  local plan, before, box
  local added = false
  for _ = 1, 200000 do
    if not added and G.here() and G.mode() ~= 5 then       -- a plain Slime Liver beside the movie's +2 one
      local b = 0x44e3798 + (mod.mem.read_i32(0x438b1e0) or 0) * 0x2dfc8
      local n = I.count()
      mod.mem.write_i32(b + 4 * (6 + n), mod.game.items.make(bit.rshift(0x30882, 6), 0))
      mod.mem.write_i32(b + 4 * 0xaec6, n + 1)
      added = true
    end
    if G.here() and G.mode() == 5 then plan = G.fusion_plan(pol); before = bag(); box = rebalance.last_fusion; frames(20); SHOT_READY = true; frames(HOLD or 30) break end
    frames(1)
  end
  check('the fusion box came up', plan ~= nil)
  check('the box got its Uses row', box and box.line and box.line:find('^Uses ') ~= nil, box and box.line)
  for _ = 1, 20000 do if G.mode() ~= 5 then break end frames(1) end
  frames(5)
  local after = bag()
  local gone = {}
  for h, n in pairs(before) do for _ = 1, n - (after[h] or 0) do gone[#gone + 1] = h end end
  table.sort(gone)
  local want = {}
  for _, h in ipairs(plan and plan.uses or {}) do want[#want + 1] = h end
  table.sort(want)
  local function hx(t) local o = {} for i, h in ipairs(t) do o[i] = ('%x'):format(h) end return table.concat(o, ',') end
  check('consumed = the plan', hx(gone) == hx(want), hx(gone) .. ' vs ' .. hx(want))
  local sl = bit.rshift(0x30882, 6)
  local took
  for _, h in ipairs(gone) do if bit.rshift(h, 6) == sl then took = bit.band(h, 0xf) end end
  check(pol == 'plain' and 'plain: the +0 Slime Liver went' or 'retail: the +2 Slime Liver went', took == (pol == 'plain' and 0 or 2), tostring(took))
  local made = mem and nil
  check('the result\'s +N = the plan\'s', mod.mem.read_i32(0x9642bf8) == plan.plus, ('%s vs %s'):format(tostring(mod.mem.read_i32(0x9642bf8)), tostring(plan.plus)))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
