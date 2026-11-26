-- tests/lua/hooks.lua — hook registry + executor + input on the REAL exe (rml test R tests/lua/hooks.lua).
-- Runs in the dev env over several frames (a coroutine resumed every frame); TEST.done / TEST.fail / TEST.log.
local ffi = require('ffi')
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end

local co = coroutine.create(function()
  -- 1. call-site hook on the poll's one caller: one post per game tick
  local poll = mod.sym.va('input_poll')
  local sites = mod.hook.calls_to(poll)
  check('input_poll has exactly one call site', #sites == 1, tostring(#sites))
  local posts, ticks = 0, 0
  local h = mod.hook.callsite(sites[1], { post = function() posts = posts + 1 end })
  local th = true
  mod.on_tick(function() if th then ticks = ticks + 1 end end)
  frames(60)
  th = false
  mod.hook.remove(h)
  check('callsite post once per tick', posts > 50 and math.abs(posts - ticks) <= 1, posts .. ' posts / ' .. ticks .. ' ticks')
  local p0 = posts; frames(10)
  check('callsite removed', posts == p0)

  -- 2. Tier-1 entry observer on the same function (coexists with the loader's call-site redirect)
  local hits = 0
  local e = mod.hook.entry(poll, function(ctx) hits = hits + 1 end)
  frames(30)
  mod.hook.remove(e)
  check('entry observer fires', hits >= 25, tostring(hits))

  -- 3. Tier-2 typed hook on rand (0x5041f6): post rewrites the return; pre can block
  local rand = mod.sym.va('rand')
  local call = ffi.cast('int (__cdecl *)(void)', rand)
  local seen = 0
  local t = mod.hook.typed(rand, 'int __cdecl (void)', { post = function(ctx) seen = seen + 1; ctx.ret = 4242 end })
  local saved = mod.mem.read_u32(0x6023a0)
  local r = call()
  check('typed post rewrites the return', r == 4242 and seen >= 1, tostring(r))
  mod.hook.remove(t)
  local t2 = mod.hook.typed(rand, 'int __cdecl (void)', { pre = function(ctx) ctx.blocked = true; ctx.ret = 7 end })
  local s0 = mod.mem.read_u32(0x6023a0)
  local r2 = call()
  check('typed pre blocks the original', r2 == 7 and mod.mem.read_u32(0x6023a0) == s0, tostring(r2))
  mod.hook.remove(t2)
  mod.mem.write_u32(0x6023a0, saved)   -- leave the RNG as we found it

  -- 4. pad filter: inject for one poll, read back what the game got
  local got
  mod.input.inject(mod.input.PAD.Y)
  frames(1)
  got = mod.input.mask()
  check('inject reaches the game mask', bit.band(got, mod.input.PAD.Y) ~= 0, string.format('0x%04x', got))
  frames(1)
  check('inject is one-shot', bit.band(mod.input.mask(), mod.input.PAD.Y) == 0, string.format('0x%04x', mod.input.mask()))

  -- 5. a faulting callback is disabled, the game runs on
  local n = 0
  mod.on_tick(function() n = n + 1; if n == 3 then error('boom (expected)') end end)
  frames(10)
  check('faulting on_tick disabled after the error', n == 3, tostring(n))

  -- 6. symbols
  check('mod.sym.va(render) == 0x4547ab', mod.sym.va('render') == 0x4547ab)
  local nm, off = mod.sym.name_at(sites[1])
  check('name_at(poll site) = loop_tick', nm == 'loop_tick', tostring(nm) .. '+' .. tostring(off))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
