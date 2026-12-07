-- core/lua/world.lua — mod.game breadth (S11): items, inventory, shop, customers, dialog, audio, guild,
-- encyclopedia, news, calendar, dungeon, actors.  Embedded into d3d8.dll beside game.lua; core/recet_bindings.c
-- merges these builders into the same registry (each a togglable binding).
-- Every address: docs/ENGINE-MAP.md "World bindings (S11)" → ../openrecet findings (evidence tags there).
-- Reads only, unless a function says it acts (audio.play_*, dialog.start, …: those change the sim; render_only
-- mods must not call them).
local B = {}
local ffi = require('ffi')
local bit = require('bit')
local FN_I_I = ffi.typeof('int (__cdecl *)(int)')
local FN_I_V = ffi.typeof('int (__cdecl *)(void)')
local FN_I_S = ffi.typeof('int (__cdecl *)(const char *)')
local FN_I_II = ffi.typeof('int (__cdecl *)(int, int)')
local FN_I_III = ffi.typeof('int (__cdecl *)(int, int, int)')

local STRIDE = 0x2dfc8
local function bank(mem) return 0x44e3798 + (mem.read_i32(0x438b1e0) or 0) * STRIDE end
local function bd(mem, d) return mem.read_i32(bank(mem) + 4 * d) end

-- ── item records: 0x95d37d0 + slot * 0x2cc (openrecet item-table.md; live-read S11) ──
local IREC, ISTRIDE, ICOUNT = 0x95d37d0, 0x2cc, 0x5c80ac
local function lookup_slot(id) return ffi.cast(FN_I_I, 0x4681f6)(id) end      -- id → slot, -1 = none (pure)
local function record(mem, slot)
  if not slot or slot < 0 or slot >= (mem.read_i32(ICOUNT) or 0) then return nil end
  local b = IREC + slot * ISTRIDE
  if (mem.read_i32(b) or 0) == 0 then return nil end
  local st = {}
  for k = 0, 8 do st[k + 1] = mem.read_u8(b + 0x40 + k) end
  return { slot = slot, id = mem.read_i32(b + 0x34), category = mem.read_i32(b + 0x38), sub = mem.read_i32(b + 0x3c),
           price = mem.read_i32(b + 4), atk = mem.read_i32(b + 8), def = mem.read_i32(b + 12), matk = mem.read_i32(b + 16),
           mdef = mem.read_i32(b + 20), audience = mem.read_u32(b + 0x18), rank = mem.read_i32(b + 0x20),
           attr = mem.read_u32(b + 0x28), equip = mem.read_i32(b + 0x2c), stock = st,
           name = mem.read_cstr(b + 0x4a, 64), plural = mem.read_cstr(b + 0x8a, 64),
           desc = { mem.read_cstr(b + 0xca, 256), mem.read_cstr(b + 0x1ca, 256) } }
end
-- bag / storage / grid value: id << 6 | flags; low nibble = "+N" (fusion / quality), bit 4 = unappraised (shown as
-- the "???" record above it, no +N: 0x46b5d1), bit 5 = an adventurer's own gear
local function handle(h)
  if not h or h < 0 then return nil end
  return { id = bit.rshift(h, 6), plus = bit.band(h, 0xf), unappraised = bit.band(h, 0x10) ~= 0,
           own = bit.band(h, 0x20) ~= 0, raw = h }
end

local FN_V_IP = ffi.typeof('void (__cdecl *)(int, int *)')
local ITEM_WIN_SIG = 'void __cdecl (float, float)'
function B.items(mem, sym, hook, log)
  local I = {}
  local log_ = log or function() end
  I.REC, I.STRIDE = IREC, ISTRIDE
  function I.count() return mem.read_i32(ICOUNT) end
  function I.record(slot) return record(mem, slot) end
  function I.slot(id) local s = lookup_slot(id) return s >= 0 and s or nil end
  function I.get(id) return record(mem, I.slot(id)) end
  I.handle = handle
  function I.make(id, plus) return bit.bor(bit.lshift(id, 6), plus or 0) end
  function I.name(h)              -- as retail prints a handle: "Steel Sword+2" ("%s+%d"), unappraised = its "???" record
    local d = handle(h); if not d then return nil end
    local s = I.slot(d.id); if not s then return nil end
    if d.unappraised then
      while s > 0 and mem.read_i32(IREC + s * ISTRIDE + 4) ~= -1 do s = s - 1 end
      return mem.read_cstr(IREC + s * ISTRIDE + 0x4a, 64)
    end
    local n = mem.read_cstr(IREC + s * ISTRIDE + 0x4a, 64)
    return d.plus > 0 and ('%s+%d'):format(n, d.plus) or n
  end
  function I.find(pat)            -- ids whose name matches a Lua pattern (case-insensitive)
    local t, p = {}, pat:lower()
    for s = 0, (I.count() or 0) - 1 do
      local b = IREC + s * ISTRIDE
      if (mem.read_i32(b) or 0) ~= 0 then
        local n = mem.read_cstr(b + 0x4a, 64) or ''
        if n:lower():find(p) then t[#t + 1] = mem.read_i32(b + 0x34) end
      end
    end
    return t
  end
  function I.category_name(c) return mem.read_cstr(0x963e5f8 + c * 0x20, 32) end
  function I.category_tag(c) return mem.read_cstr(0x963c5f8 + c * 0x20, 32) end

  -- stats(h) (API 1.15): what a handle adds to an adventurer's ATK / DEF / MAG / MDEF when worn — retail's own
  -- 0x48093f(handle, int out[4]) (pure: record +8..+20 added, then +N added to the largest positive one, ties to the
  -- earliest; the unappraised / own bits are not read).  The leader's totals (0x4844ef) = the five slots' sums + the
  -- adventurer's level stats.  [openrecet probes/mod-loader-s16-classic-rest.md]  → {atk, def, matk, mdef} or nil
  local sout = ffi.new('int[4]')
  function I.stats(h)
    if not h or h < 0 or lookup_slot(bit.rshift(h, 6)) < 0 then return nil end
    for k = 0, 3 do sout[k] = 0 end
    ffi.cast(FN_V_IP, 0x48093f)(h, sout)
    return { atk = sout[0], def = sout[1], matk = sout[2], mdef = sout[3] }
  end
  -- stats_text(h): the stats as retail's Item Details panel (0x46a336, Button 3) prints them: "ATK+12 DEF+3 " — only
  -- the non-zero ones, "ATK-3" when negative, MAG for magic; nil when all four are 0
  function I.stats_text(h)
    local st = I.stats(h)
    if not st then return nil end
    local t = {}
    for _, k in ipairs({ { 'ATK', st.atk }, { 'DEF', st.def }, { 'MAG', st.matk }, { 'MDEF', st.mdef } }) do
      if k[2] ~= 0 then t[#t + 1] = (k[2] > 0 and '%s+%d' or '%s%d'):format(k[1], k[2]) end
    end
    return #t > 0 and table.concat(t, ' ') or nil
  end
  -- on_window(fn(e)) (API 1.15): after retail's item window 0x469b3a(x, y) drew the selected item's box (storage
  -- in the shop, the Market / guild lists, the bag, a customer's pick), when it printed a description:
  --   e = {handle, id, plus, unappraised, gear (id < 3000: the items with an Item Details stat panel), x, y (the box
  --        origin: description rows at y + 368 / 394, the price row at y + 420 left and "Number possessed" at x + 304,
  --        the price trend at y + 446 left), priced (the price row is drawn: appraised), mode (0x734b96c), colour
  --        (the box's text colour 0x5c7184)}
  -- Runs inside retail's render (draw with mod.ui.native); render only.
  local win_fns, win_ok = {}, nil
  local function win_post(ctx)
    local h = mem.read_i32(0x734b998)
    if not h or h < 0 then return end
    local d = handle(h)
    if lookup_slot(d.id) < 0 then return end
    local mode = mem.read_i32(0x734b96c) or 0
    local sel = mem.read_i32(0x734b968) or 0
    if not ((mem.read_i32(0x7337210 + 4 * sel) or 0) > 0 or mode == 2 or mode == 3 or mode == 4) then return end
    local e = { handle = h, id = d.id, plus = d.plus, unappraised = d.unappraised, gear = d.id < 3000,
                x = tonumber(ctx.args[1]), y = tonumber(ctx.args[2]), priced = not d.unappraised, mode = mode,
                colour = mem.read_u32(0x5c7184) }
    for i = 1, #win_fns do
      local ok, err = pcall(win_fns[i], e)
      if not ok then log_('[items] on_window handler: ' .. tostring(err)) end
    end
  end
  function I.on_window(fn)
    assert(type(fn) == 'function', 'on_window(fn)')
    if win_ok == nil then
      win_ok = hook and hook.typed(0x469b3a, ITEM_WIN_SIG, { post = win_post }) and true or false
      log_(win_ok and '[items] on_window: hooked the item window 0x469b3a' or '[items] on_window: hook refused')
    end
    if win_ok then win_fns[#win_fns + 1] = fn end
    return win_ok
  end
  return I
end

local function hlist(mem, t)       -- handles → {handle, id, plus, name}
  local out = {}
  for i, h in ipairs(t) do
    local d = handle(h)
    if d then
      local s = lookup_slot(d.id)
      d.name = s >= 0 and mem.read_cstr(IREC + s * ISTRIDE + 0x4a, 64) or nil
      d.index = i - 1
      out[#out + 1] = d
    end
  end
  return out
end

-- ── inventory: storage (bank dwords 6..), the dungeon bag (0x438b5ec) ──
function B.inventory(mem, sym, hook, log)
  local V = {}
  function V.count() return bd(mem, 0xaec6) end                 -- storage: first empty slot (recomputed on load)
  function V.raw(i) return bd(mem, 6 + i) end
  function V.storage()
    local t = {}
    for i = 0, (V.count() or 0) - 1 do t[#t + 1] = bd(mem, 6 + i) end
    return hlist(mem, t)
  end
  -- give(id [, plus]) (API 1.23): one item into storage through retail's own add 0x468d22 (the first free slot of
  -- the bank list +24, count +0x2bb18, the encyclopedia mark 0x49126b) — what the map's day-one gift 0x49e27d does.
  -- Saved like any retail item.  false when storage is full or the id is not an item.
  function V.give(id, plus)
    if type(id) ~= 'number' or id < 0 or lookup_slot(id) < 0 then return false end
    if (V.count() or 0) >= 20000 then return false end
    ffi.cast('void (__cdecl *)(int)', 0x468d22)(bit.bor(bit.lshift(id, 6), plus or 0))
    return true
  end
  function V.bag_size() return mem.read_i32(0x5c5a98) end      -- 20 / 25 / 30 / 35 by merchant level
  function V.bag()
    local t = {}
    for i = 0, (V.bag_size() or 0) - 1 do
      local h = mem.read_i32(0x438b5ec + 4 * i)
      if h and h > 0 then t[#t + 1] = h end
    end
    return hlist(mem, t)
  end
  function V.has(id)               -- copies of item id in storage
    local n = 0
    for i = 0, (V.count() or 0) - 1 do
      local h = bd(mem, 6 + i)
      if h and h >= 0 and bit.rshift(h, 6) == id then n = n + 1 end
    end
    return n
  end
  -- discard_at_home(on) (API 1.17): the pause Items page's own "Use / Throw Away" choice (0x47ff40; labels 0x5ccaec)
  -- opens in the house too.  Retail offers it only on a dungeon floor: the open (0x47ffbe) and its render (0x4819a5,
  -- 0x4819db) test the stage kind *0x68dd2f0 ≥ 1 after the world scene (0x6a499a8 == 1, kept).  Throw Away then runs
  -- retail's branch: an adventurer's gear refused, the item off the list (0x468fd0 → storage 0x469241), "Discarded
  -- %s."; its drop at your feet is queued (0x438b554) and cleared here at home (below).  "Use" at home buzzes as retail's does for a non-dungeon stage.  Off = retail's bytes.
  local DISCARD = { { 0x47ffbe, '\15\140\6\3\0\0', '\144\144\144\144\144\144' }, { 0x4819a5, '\124\45', '\144\144' },
                    { 0x4819db, '\15\140\18\1\0\0', '\144\144\144\144\144\144' } }
  local discard_on, discard_hooked = false, false
  -- the queue is read by the dungeon tick (0x48b844: stage kind ≠ 0 → drop each queued item at the leader's feet) and
  -- cleared only by a pause opening (0x47f2f6) or the day start: a house discard left there would fall out on the
  -- next floor.  Cleared after every sim tick in the house while this is on.
  local function discard_tick()
    if discard_on and (mem.read_i32(0x438b550) or 0) ~= 0 then
      local st = mem.read_u32(0x68dd2f0)
      if st and st ~= 0 and (mem.read_i32(st) or 1) == 0 then
        mem.write_i32(0x438b550, 0)
        for i = 0, 19 do mem.write_i32(0x438b554 + 4 * i, -1) end
      end
    end
  end
  function V.discard_at_home(on)
    on = on and true or false
    if on and not discard_hooked then
      local s = hook and hook.calls_to(0x4536cb)[1]
      discard_hooked = s ~= nil and hook.callsite(s, { post = discard_tick }) and true or false
      if not discard_hooked then return false end
    end
    if on == discard_on then return true end
    for _, p in ipairs(DISCARD) do if not mem.patch(p[1], on and p[3] or p[2]) then return false end end
    discard_on = on
    return true
  end
  function V.discard_at_home_on() return discard_on end
  return V
end

-- ── shop: display grid, tables, vending, today's sales ──
function B.shop(mem, sym, hook, log)
  local S = {}
  S.ROWS, S.COLS = 15, 20
  function S.grid()                -- items on the tables: {cell, row, col, handle, id, plus, name}
    local t, cells = {}, {}
    for c = 0, 299 do
      local h = bd(mem, 0x4e26 + c)
      if h and h ~= -1 then t[#t + 1] = h; cells[#t] = c end
    end
    local out = hlist(mem, t)
    for i, d in ipairs(out) do d.cell = cells[d.index + 1]; d.row = math.floor(d.cell / 20); d.col = d.cell % 20; d.index = nil end
    return out
  end
  function S.cell(row, col) return bd(mem, 0x4e26 + row * 20 + col) end
  function S.tables() return mem.read_i32(0x438bfb4) end      -- 3 / 4 / 6 / 10 by tier
  function S.tier() return bd(mem, 0xb378) end                -- shop size 0..3 (guild expansions)
  function S.table_kind() return bd(mem, 0xb37c) end          -- counter item id − 5301 (0 Wooden, 1 Legendary, 3 Barrel)
  function S.table_origin(t) return bd(mem, 0xb384 + 2 * t), bd(mem, 0xb385 + 2 * t) end
  function S.vending(t)            -- nil = an ordinary table; else {item, stock = {handle | -1 × 6}}
    local h = bd(mem, 0xb1d4 + t)
    if not h or h == 0 then return nil end
    local st = {}
    for k = 0, 5 do st[k + 1] = bd(mem, 0xb1e8 + 20 * t + k) end
    return { item = h, stock = st }
  end
  function S.today(k)              -- k = 'sold' | 'bought' | 'found': today's list (raw dwords)
    local i = ({ sold = 0, bought = 1, found = 2 })[k or 'sold']
    local t = {}
    for j = 0, math.min(bd(mem, 0xb0f3 + i) or 0, 100) - 1 do t[#t + 1] = bd(mem, 0xafc7 + 100 * i + j) end
    return t
  end
  function S.open() return (mem.read_i32(0x438cc08) or 0) == 4 end
  -- tables: origin (col, row) per table (bank dwords 0xb384 + 2t / + 1), the count (0x438bfb4), the shop tier 0xb378
  function S.tier() return bd(mem, 0xb378) end
  function S.table(t) return bd(mem, 0xb384 + 2 * t), bd(mem, 0xb385 + 2 * t) end
  -- fix_window_table(on) (API 1.17): the second (and third) expansion's window table holds 3 items, not 4 (openrecet
  -- probes/mod-loader-s18-shop-tables.md).  Tier 2 / 3 default origins (0x5cf864 + 80·tier + 8t): t5, the 1×4 table
  -- under the back window, at (11, 0) covers cells 11..14 of row 0; t3, the 4×1 one against the right wall, at (14, 1)
  -- covers rows 1..4 of col 14 — the window table's corner cell (14, 0) has the wall on its right and t3 under it:
  -- nobody can face it (0x48619f), no customer can stand by it (0x46fbee).  Moving either table frees it; retail sets
  -- the defaults only at an expansion (0x48ffd9).  Fix: t5 one cell left, (10, 0) — the defaults patched for future
  -- expansions, and a save still on the bad pair (t5 (11, 0) with t3 (14, 1)) moved before the house stage builds its
  -- tables: after the load into the working bank (0x490259), a backup put back (0x47f1a0) or before a stage init
  -- (0x436f97, the day-close path).  Its items stay (the grid is per table).  Off = retail's defaults back (a save
  -- already moved keeps its place: any table position is a legal one).
  local WIN = { 0x5cf864 + 80 * 2 + 8 * 5, 0x5cf864 + 80 * 3 + 8 * 5 }
  local win_on, win_hooked = false, false
  S.window_fixes = 0
  local function win_pre()
    if not win_on or (bd(mem, 0xb378) or 0) < 2 then return end
    local c5, r5 = S.table(5)
    local c3, r3 = S.table(3)
    if c5 == 11 and r5 == 0 and c3 == 14 and r3 == 1 then
      mem.write_i32(bank(mem) + 4 * (0xb384 + 10), 10)
      S.window_fixes = S.window_fixes + 1
      if log then log('[shop] window table moved to (10, 0): its fourth place could not be reached') end
    end
  end
  function S.fix_window_table(on)
    on = on and true or false
    if on and not win_hooked then
      local n = 0
      for _, t in ipairs({ 0x490259, 0x47f1a0, 0x436f97 }) do      -- after a save's load / a bank backup put back; a stage init
        for _, site in ipairs(hook and hook.calls_to(t) or {}) do
          if hook.callsite(site, t == 0x436f97 and { pre = win_pre } or { post = win_pre }) then n = n + 1 end
        end
      end
      win_hooked = n > 0
      if not win_hooked then return false end
    end
    for _, a in ipairs(WIN) do mem.patch(a, on and '\10\0\0\0' or '\11\0\0\0') end
    win_on = on
    return true
  end
  function S.fix_window_table_on() return win_on end
  return S
end

-- ── customers + haggle (0x730b5xx machine; openrecet customer-service-haggle-RE.md) ──
local CREC, CSTRIDE = 0x6a5ea90, 0x2c670
-- state names: kinds 0 (sell to you) and 2 (buy) — FUN_004658ab + probe buy-35pct-accept; other kinds number their own machines (raw `state`)
local STATES = { [0] = 'idle', [1] = 'greeting_line', [2] = 'greeting', [3] = 'pick', [6] = 'price', [7] = 'accept', [8] = 'pushback',
                 [9] = 'walk_out', [15] = 'decide' }
local KINDS = { [0] = 'sell_to_you', [1] = 'request', [2] = 'buy', [3] = 'order', [4] = 'order_back', [5] = 'order_late' }
function B.customers(mem, sym, hook, log)
  local C = {}
  local log_ = log or function() end
  C.STATES, C.KINDS = STATES, KINDS
  function C.record(id)
    if not id or id < 0 or id >= 50 then return nil end
    local b = CREC + id * CSTRIDE
    return { id = id, name = mem.read_cstr(b + 4, 0x20), gullibility = mem.read_i32(b + 0x51bc),
             budget_lo = mem.read_i32(b + 0x51d0), budget_hi = mem.read_i32(b + 0x51d4),
             initial_pct = mem.read_i32(b + 0x51c8) }
  end
  -- portrait(id, pose) (API 1.16): the customer's dialogue standee, "bmp/ivent/03lui_00.tga" (512 × 512, 32-bit) — the
  -- record's grp names (+0x44, 20 × 0x100; count +0x5144), filled at startup from the customer's file: script
  function C.portrait(id, pose)
    if not id or id < 0 or id >= 50 then return nil end
    local b = CREC + id * CSTRIDE
    pose = pose or 0
    local n = mem.read_i32(b + 0x5144) or 0
    if pose < 0 or pose >= math.min(n, 20) then return nil end
    local name = mem.read_cstr(b + 0x44 + 0x100 * pose, 0x100)
    if not name or name == '' then return nil end
    return 'bmp/' .. name
  end
  function C.closeness(id)         -- bank dword 0xb484 + id: low i16 = closeness ×10, high = loyalty level 0..8
    local v = bd(mem, 0xb484 + id) or 0
    local lo = bit.band(v, 0xffff); if lo >= 0x8000 then lo = lo - 0x10000 end
    return lo / 10, bit.rshift(bit.band(v, 0x7fff0000), 16)
  end
  -- Reputation (API 1.12).  The closeness array is indexed by ROSTER SLOT, not by customer id: retail's roster scan
  -- 0x45edaa walks the active records 2..49 in order (record +0x514c ≠ 0) and gives each one slot — three to the
  -- townsfolk 13..17 (their copies mirror the first).  [openrecet roster-scan-RE.md, customer-service-haggle-RE §23]
  function C.slot(id)              -- a customer's (first) roster slot, nil = not a customer
    local cn = 0
    for k = 2, 49 do
      if (mem.read_i32(CREC + k * CSTRIDE + 0x514c) or 0) ~= 0 then
        if k == id then return cn end
        cn = cn + ((k > 12 and k < 18) and 3 or 1)
      end
    end
  end
  -- points (+5 / +2 / +1 per deal by how close the price was, −1 on a refusal or a third haggle round), level =
  -- points / 10 capped at 10 (what the budget uses), hearts = the latched rank 0..8 (retail's level-up flash)
  function C.reputation(id)
    local slot = C.slot(id)
    if not slot then return nil end
    local v = bd(mem, 0xb484 + slot) or 0
    local pts = bit.band(v, 0xffff); if pts >= 0x8000 then pts = pts - 0x10000 end
    return { slot = slot, points = pts, level = math.min(math.floor(pts / 10), 10), hearts = bit.rshift(bit.band(v, 0x7fff0000), 16),
             to_next = pts >= 100 and 0 or 10 - pts % 10 }
  end
  -- what the customer can pay now: retail's own 0x45ecc0(id, slot) = lo + (hi − lo) · level / 10 (orders and
  -- recommendations fail above 1.2 × this)
  function C.budget(id)
    local slot = C.slot(id)
    if not slot then return nil end
    return ffi.cast(FN_I_II, 0x45ecc0)(id, slot)
  end
  -- limit() (API 1.15): the budget check the customer in service will run on your price, or nil when this deal has
  -- none.  The request machine (kind 1, 0x464af0) and the order's return (kind 4, 0x463cfb) send the customer away
  -- (state 0x28) in their decision state 0xf when (float)(budget · N) · 1.2 < ask, N = the order's item count
  -- (0x730b5dc; 1 for a request), budget = 0x45ecc0 taken AFTER the −1 point a third offer costs (both machines
  -- decrement first, outside the tutorial).  The tutorial (bank flag 179308) skips the request's check, not the
  -- order's.  Kinds 0 / 2 never check a budget.
  --   → {max (ask ≤ max passes), budget, qty, kind, ask, over (the price in the box fails now)}
  local function budget_at(id, pts)            -- 0x45ecc0 with the points given (C truncating division)
    local rec = C.record(id)
    local v = pts >= 0 and math.floor(pts / 10) or -math.floor(-pts / 10)
    if v > 10 then v = 10 end
    local d = v * (rec.budget_hi - rec.budget_lo)
    return rec.budget_lo + (d >= 0 and math.floor(d / 10) or -math.floor(-d / 10))
  end
  function C.limit()
    local st = mem.read_i32(0x730b534)
    if not st or st == 0 or mem.read_i32(0x438b1c0) ~= 1 then return nil end
    local kind = mem.read_i32(0x730b5a8)
    if kind ~= 1 and kind ~= 4 then return nil end
    local tut = (mem.read_u8(bank(mem) + 179308) or 0) ~= 0
    if tut and kind == 1 then return nil end
    local id, slot = mem.read_i32(0x730b56c), mem.read_i32(0x730b570) or 0
    local v = bit.band(bd(mem, 0xb484 + slot) or 0, 0xffff); if v >= 0x8000 then v = v - 0x10000 end
    if (mem.read_i32(0x730b584) or 0) == 3 and not tut then v = v - 1 end      -- the third offer's −1 lands before the check
    if v < -0x8000 then v = v + 0x10000 end                       -- (an i16 word)
    local budget = budget_at(id, v)
    local qty = kind == 4 and (mem.read_i32(0x730b5dc) or 1) or 1
    local max = (budget * qty) * 1.2                              -- double 1.2, x87 at 53 bits = Lua's double
    local ask = mem.read_i32(0x5c6bb8)
    return { max = max, budget = budget, qty = qty, kind = kind, ask = ask, over = ask ~= nil and ask > max }
  end
  function C.roster()              -- every customer record in use: {id, name, slot, points, level, hearts, budget, budget_hi}
    local t = {}
    for k = 2, 49 do
      if (mem.read_i32(CREC + k * CSTRIDE + 0x514c) or 0) ~= 0 then
        local r, rec = C.reputation(k), C.record(k)
        t[#t + 1] = { id = k, name = rec.name, slot = r.slot, points = r.points, level = r.level, hearts = r.hearts,
                      to_next = r.to_next, budget = C.budget(k), budget_lo = rec.budget_lo, budget_hi = rec.budget_hi }
      end
    end
    return t
  end
  function C.state() return mem.read_i32(0x730b534) end
  function C.active() local s = C.state() return s ~= nil and s ~= 0 and (mem.read_i32(0x438cc08) or 0) == 4 end
  function C.current()             -- the customer in service (nil = none)
    local st = C.state()
    if not st or st == 0 then return nil end
    local id = mem.read_i32(0x730b56c)
    local r = C.record(id) or {}
    local kind = mem.read_i32(0x730b5a8)
    local w = mem.read_i32(0x730b5a4)
    local wd = handle(w)
    local wname
    if wd then local s = lookup_slot(wd.id) if s >= 0 then wname = mem.read_cstr(IREC + s * ISTRIDE + 0x4a, 64) end end
    return { id = id, name = r.name, state = st, state_name = (kind == 0 or kind == 2) and STATES[st] or nil, kind = kind,
             kind_name = KINDS[kind] or tostring(kind), item = w, item_name = wname,
             ask = mem.read_i32(0x5c6bb8), base = mem.read_i32(0x5c6bc0), unit = mem.read_i32(0x5c6bbc),
             qty = mem.read_i32(0x5c6bc4), offer = mem.read_i32(0x730b574), target = mem.read_i32(0x730b588),
             work = mem.read_i32(0x730b57c), floor = mem.read_i32(0x730b580), round = mem.read_i32(0x730b584),
             patience = mem.read_i32(0x730b590), cursor = mem.read_i32(0x730b560),
             line = mem.read_cstr(0x730b31c, 256) }
  end
  -- retail's own grade of the ask in the price box against the customer's reference: 1 accept (±0.5 %),
  -- 2 counter (±5 %), 0 reject (0x460672 reads globals only)
  function C.grade() return ffi.cast(FN_I_V, 0x460672)() end
  function C.served() return mem.read_i32(0x730b528) end
  function C.queue()               -- today's visits: {customer, orderee, kind, item, qty, days}; kind 2 a new order, 3 / 4 an order's pickup (on time / late), item = the order kind
    local t = {}
    for i = 0, math.min(mem.read_i32(0x730ac98) or 0, 64) - 1 do
      local b = 0x730aca0 + i * 24
      t[#t + 1] = { customer = mem.read_i32(b), orderee = mem.read_i32(b + 4), kind = mem.read_i32(b + 8),
                    item = mem.read_i32(b + 12), qty = mem.read_i32(b + 16), days = mem.read_i32(b + 20) }   -- qty, then days (S14.5 probe)
    end
    return t
  end
  function C.eligible()
    local t = {}
    for i = 0, 19 do local v = mem.read_i32(0x6a5d450 + 4 * i) if not v or v == -2 then break end t[#t + 1] = v end
    return t
  end
  function C.combo() return mem.read_i32(0x730b5c4) end       -- the Just Combo streak (0 = none)

  -- ── on_deal (API 1.13): what the price decision did, read back after the tick that made it ──
  -- Every machine with a price dial (kinds 0, 1, 2, 4) decides in state 15 and leaves it for 7 (accepted), 8 (the
  -- customer haggles back), 9 (refused: walks out) or 40 (kinds 1 / 4: more than 1.2 × their budget); the accept is
  -- paid when its line is confirmed (7 → 10: gold, 0x4606fc builds the EXP rows).  Nothing is hooked inside the
  -- machines: the tick's sim call is watched from outside and the event is the difference.  One event per decision:
  -- an accept fires at the payment (so `xp`, `combo`, `gold` are final), the others at the decision.
  --   e = { customer, name, slot, kind, kind_name, item, price, base, target, round (offers made, 1 = the first),
  --         outcome = 'accept' | 'counter' | 'walk_out' | 'over_budget', leaving (this visit ends without a deal),
  --         rep (points gained / lost, after the clamp at 0), points, level, level_up (the heart flash),
  --         third_round (the −1 for a third offer applied), grade (accept: 1 just, 2 near, 0 plain),
  --         xp = { total, just, near, combo } (accept, nil in the scripted tutorial), combo (the streak after),
  --         combo_lost (the streak any answer but an accept ends), gold (change), scripted (tutorial flags: no reputation) }
  local deal_fns, deal_prev, deal_pend, deal_ok = {}, nil, nil, nil
  local OUTCOME = { [7] = 'accept', [8] = 'counter', [9] = 'walk_out', [40] = 'over_budget' }
  local function points(slot)
    local v = bit.band(bd(mem, 0xb484 + slot) or 0, 0xffff)
    return v >= 0x8000 and v - 0x10000 or v
  end
  local function deal_fire(e)
    for i = 1, #deal_fns do
      local ok, err = pcall(deal_fns[i], e)
      if not ok then log_('[customers] on_deal handler: ' .. tostring(err)) end
    end
  end
  local function deal_tick()
    local st = mem.read_i32(0x730b534) or 0
    local p, cur = deal_prev, nil
    if st ~= 0 and mem.read_i32(0x438b1c0) == 1 then
      local slot = mem.read_i32(0x730b570) or 0
      cur = { st = st, id = mem.read_i32(0x730b56c), slot = slot, pts = points(slot), gold = bd(mem, 3) or 0,
              combo = mem.read_i32(0x730b5c4) or 0 }
    end
    deal_prev = cur
    if not cur then deal_pend = nil return end
    if not p or p.id ~= cur.id then return end
    if p.st == 15 and OUTCOME[st] then
      local b = bank(mem)
      local f404, f406 = (mem.read_u8(b + 179308) or 0) ~= 0, (mem.read_u8(b + 179310) or 0) ~= 0
      local kind, round = mem.read_i32(0x730b5a8), mem.read_i32(0x730b584) or 0
      local rec = C.record(cur.id) or {}
      local hearts = bit.rshift(bit.band(bd(mem, 0xb484 + cur.slot) or 0, 0x7fff0000), 16)
      local patience = f404 and 3 or (hearts >= 5 and 4 or hearts >= 1 and 3 or 2)      -- 0x460f16
      local e = { customer = cur.id, name = rec.name, slot = cur.slot, kind = kind, kind_name = KINDS[kind] or tostring(kind),
                  item = mem.read_i32(0x730b5a4), price = mem.read_i32(0x5c6bb8), base = mem.read_i32(0x5c6bc0),
                  target = mem.read_i32(0x730b588), round = round, outcome = OUTCOME[st],
                  rep = cur.pts - p.pts, points = cur.pts, level = math.min(math.floor(cur.pts / 10), 10),
                  level_up = (mem.read_i32(0x730b53c) or 0) == 1, third_round = round == 3 and not f404,
                  scripted = f404 or f406, combo = cur.combo, gold = 0 }
      if st == 7 then
        e.grade = C.grade()
        deal_pend = e
      else
        e.leaving = st == 9 or (round == patience and not f406)
        e.combo_lost, e.combo = cur.combo, 0     -- 8 / 40 zero the streak on their first tick; 9 leaves through the
                                                  -- master's state 11, which zeroes it too (any visit without a deal)
        deal_pend = nil
        deal_fire(e)
      end
    elseif p.st == 7 and st ~= 7 and deal_pend then
      local e = deal_pend
      deal_pend = nil
      e.gold, e.combo = cur.gold - p.gold, cur.combo
      if (mem.read_i32(0x730b5c0) or 0) ~= 0 then                 -- the EXP rows 0x4606fc just queued
        local xp = { total = 0 }
        for i = 0, math.min(mem.read_i32(0x730b5bc) or 0, 8) - 1 do
          local ty, v = mem.read_i32(0x730b194 + 4 * i), mem.read_i32(0x6a5ea78 + 4 * i)
          if ty == 0 then xp.just = v elseif ty == 2 then xp.near = v elseif ty == 1 then xp.combo = v
          elseif ty == 3 then xp.total = v end
        end
        e.xp = xp
      end
      deal_fire(e)
    end
  end
  -- ── on_combo_break (API 1.16): the Just Combo going to 0, with why; a handler returning true keeps it ──
  -- Writes of 0x730b5c4 (openrecet probes/mod-loader-s17-combo-and-late-orders.md): the opening (0x45edaa), 8 / 40's
  -- first tick, pickup 17 (0x46443e), the master's state 11 (0x463716, every tick of a visit that ends without a paid
  -- deal), an accept on a later offer (0x4606fc).  Read from outside, like on_deal: a break = the streak non-zero before
  -- the tick and 0 after.  e = { reason, combo (the streak lost), kind, customer, cancellable }; reasons:
  --   haggle (8), over_budget (40), no_goods (pickup without the goods: 17, or 18 → 11), no_stock (a request answered
  --   "Nothing": 18 → 11), wrong_item (16 → 11), lowball (they sold to you, your offer sent them away: 9 → 11, kind 0),
  --   overpriced (9 → 11, kinds 1 / 2 / 4), late (the late visit: 7 → 11, kind 5), patience (8 / 40 → 11),
  --   later_offer (an accept after a haggle), session (a new opening: not cancellable), other.
  -- Kept: the streak is written back after every tick until the visit is over (state 11 zeroes it each tick); the
  -- visit's lines, reputation and returned items are untouched.  Only 0x4606fc reads the streak.
  local combo_fns, combo_prev, combo_keep, vis_cur, vis_before = {}, 0, nil, 0, 0
  local function combo_reason(st, kind)
    if st == 8 then return 'haggle' elseif st == 40 then return 'over_budget'
    elseif st == 17 and kind == 4 then return 'no_goods'
    elseif st == 11 then
      local b = vis_before
      if b == 18 then return kind == 1 and 'no_stock' or 'no_goods'
      elseif b == 16 then return 'wrong_item'
      elseif b == 9 then return kind == 0 and 'lowball' or 'overpriced'
      elseif b == 7 and kind == 5 then return 'late'
      elseif b == 8 or b == 40 then return 'patience' end
      return 'other'
    elseif st == 10 or st == 7 then return 'later_offer'
    elseif st == 0 then return 'session' end
    return 'other'
  end
  local function combo_tick()
    local st = mem.read_i32(0x730b534) or 0
    if st ~= vis_cur then vis_before, vis_cur = vis_cur, st end
    local combo = mem.read_i32(0x730b5c4) or 0
    if combo_keep then
      if combo == 0 and st ~= 0 then mem.write_i32(0x730b5c4, combo_keep); combo = combo_keep
      elseif st == 0 then combo_keep = nil end   -- the visit is over (11 → 13 → 0: restored through 13)
    elseif combo_prev ~= 0 and combo == 0 and #combo_fns > 0 then
      local kind = mem.read_i32(0x730b5a8)
      local e = { reason = combo_reason(st, kind), combo = combo_prev, kind = kind, customer = mem.read_i32(0x730b56c), state = st }
      e.cancellable = e.reason ~= 'session' and st ~= 0
      local keep = false
      for i = 1, #combo_fns do
        local ok, r = pcall(combo_fns[i], e)
        if not ok then log_('[customers] on_combo_break handler: ' .. tostring(r)) elseif r == true then keep = true end
      end
      if keep and e.cancellable then combo_keep = combo_prev; mem.write_i32(0x730b5c4, combo_keep); combo = combo_keep end
    end
    combo_prev = combo
  end
  local watch_ok
  local function watch()
    if watch_ok == nil then
      local s = hook and hook.calls_to(0x4536cb)[1]                -- the loop's sim_a call
      watch_ok = s ~= nil and hook.callsite(s, { post = function() deal_tick() combo_tick() end }) and true or false
      log_(watch_ok and ('[customers] watching the sim call 0x%x (deals, combo)'):format(s) or '[customers] sim call not found')
    end
    return watch_ok
  end
  function C.on_deal(fn)
    assert(type(fn) == 'function', 'on_deal(fn)')
    deal_ok = watch()
    if deal_ok then deal_fns[#deal_fns + 1] = fn end
    return deal_ok
  end
  function C.on_combo_break(fn)
    assert(type(fn) == 'function', 'on_combo_break(fn)')
    if watch() then combo_fns[#combo_fns + 1] = fn end
    return watch_ok
  end

  -- ── adventurers as customers (API 1.17): their gear, what they take off the shelves, what they wear after paying ──
  -- openrecet probes/mod-loader-s18-adventurer-gear.md.  Customers 2..9 are the adventurers 0..7 (Louie, Charme,
  -- Caillou, Tielle, Elan, Nagi, Griff, Arma).  Gear record = bank + 183768 + 108·customer: +0 level, +4 + 4k the five
  -- slots worn (0 = weapon), +0x18 + 4k the same five kept to go back to after a dungeon run (equal in the shop).
  local GEAR = 183768
  local function gear_base(adv) return bank(mem) + GEAR + 108 * (adv + 2) end
  function C.gear(adv)               -- adventurer 0..7 → {level, slots = {h × 5}, keep = {h × 5}}  (−1 = empty)
    if not adv or adv < 0 or adv > 7 then return nil end
    local b = gear_base(adv)
    local t = { level = mem.read_i32(b), slots = {}, keep = {} }
    for k = 0, 4 do t.slots[k + 1] = mem.read_i32(b + 4 + 4 * k); t.keep[k + 1] = mem.read_i32(b + 0x18 + 4 * k) end
    return t
  end
  local CAN_WEAR = ffi.cast(FN_I_III, 0x468ddc)     -- (adv, slot | −1, h): the wearer mask, class list, one per family
  local OTHER_FAMILY = ffi.cast(FN_I_II, 0x49ed12)  -- (class, class) ≠ 0: different families ({13,14} {9..12} {15,16})
  local SLOT_OF = ffi.cast(FN_I_I, 0x4681f6)
  local function class_of(h) local s = SLOT_OF(bit.rshift(h, 6)) return s >= 0 and mem.read_i32(IREC + s * ISTRIDE + 0x2c) or nil end
  local sbuf = ffi.new('int[4]')
  local function stats4(h)
    for k = 0, 3 do sbuf[k] = 0 end
    if h and h >= 0 then ffi.cast(FN_V_IP, 0x48093f)(h, sbuf) end
    return { sbuf[0], sbuf[1], sbuf[2], sbuf[3] }
  end
  C.stats4 = stats4
  function C.can_wear(adv, slot, h) return CAN_WEAR(adv, slot or -1, h) ~= 0 end
  function C.same_family(h1, h2)
    local a, b = class_of(h1), class_of(h2)
    return a ~= nil and b ~= nil and OTHER_FAMILY(a, b) == 0
  end
  -- retail_equip(adv, h, hint): the slot retail's sale (0x460b93) puts h in, or nil — slot by slot: a worn slot h can
  -- go in, same family, one stat higher than the kept item's and (float)sum·1.5 > its sum; after each slot a shop hint
  -- (0x5c6c34, the upgrade box's slot) wins without a test.  → k (0..4), why ('stats' | 'hint')
  function C.retail_equip(adv, h, hint)
    local g = C.gear(adv)
    if not g or not h or h < 0 then return nil end
    for k = 0, 4 do
      local live = g.slots[k + 1]
      if live >= 0 and C.can_wear(adv, k, h) and C.same_family(live, h) then
        local n, o = stats4(h), stats4(g.keep[k + 1])
        if n[1] > o[1] or n[2] > o[2] or n[3] > o[3] or n[4] > o[4] then
          local ns, os = n[1] + n[2] + n[3] + n[4], o[1] + o[2] + o[3] + o[4]
          if ns * 1.5 > os then return k, 'stats' end
        end
      end
      if hint and hint ~= -1 then return hint, 'hint' end
    end
    return nil
  end

  -- on_want(fn(e)) — a shelf item an adventurer (or any customer) is about to take: the pick (0x461303) has said yes
  -- and asks the budget (call 0x46169c).  e = {customer, adventurer (0..7 or nil), handle, row, col}; a handler
  -- returning false makes them pass it over (budget 0: the scan goes on to the next shelf cell, no RNG drawn).
  local want_fns, want_hooked = {}, nil
  function C.on_want(fn)
    assert(type(fn) == 'function', 'on_want(fn)')
    if want_hooked == nil then
      want_hooked = hook and hook.callsite(0x46169c, { pre = function(ctx)
        local cust = mem.read_i32(0x730b56c) or -1
        local e = { customer = cust, adventurer = (cust >= 2 and cust <= 9) and cust - 2 or nil,
                    handle = mem.read_i32(ctx.ebx), row = ctx.esi }
        for i = 1, #want_fns do
          local ok, r = pcall(want_fns[i], e)
          if not ok then log_('[customers] on_want handler: ' .. tostring(r))
          elseif r == false then ctx.eax = 0; ctx.skip = true; return end
        end
      end }) and true or false
      log_(want_hooked and '[customers] on_want: shelf pick 0x46169c' or '[customers] on_want: call site not found')
    end
    if want_hooked then want_fns[#want_fns + 1] = fn end
    return want_hooked
  end

  -- on_equip(fn(e)) — an adventurer paid for an item: retail decides (0x460b93, called by the walk-in sale 0x465c50,
  -- a request 0x4651ea, an order's pickup 0x464850) whether they wear it.  e = {customer, adventurer, handle, gear,
  -- hint (the upgrade box's slot or nil), retail (the slot retail picks, or nil), why}.  A handler returns nil = retail
  -- decides; false = not worn (the gold is paid, the item is gone, as retail when nothing fits); k (0..4) = worn in
  -- slot k (both copies, the item marked as theirs: h | 0x20).  The first non-nil answer wins.
  local equip_fns, equip_hooked = {}, nil
  local EQUIP_SITES = { [0x465c50] = 'shelf', [0x4651ea] = 'request', [0x464850] = 'order' }
  C.last_equip = nil
  local function equip_pre(ctx)
    local cust = mem.read_i32(0x730b56c) or -1
    if cust < 2 or cust > 9 then return end
    local h = mem.read_i32(0x5c6bc8) or -1
    if h == -1 then h = mem.read_i32(0x730b5a4) or -1 end
    if h == -1 then return end
    local adv = cust - 2
    local hint = mem.read_i32(0x5c6c34) or -1
    local e = { customer = cust, adventurer = adv, handle = h, gear = C.gear(adv), hint = hint ~= -1 and hint or nil,
                path = EQUIP_SITES[ctx.site] }
    e.retail, e.why = C.retail_equip(adv, h, hint)
    local ans
    for i = 1, #equip_fns do
      local ok, r = pcall(equip_fns[i], e)
      if not ok then log_('[customers] on_equip handler: ' .. tostring(r))
      elseif r ~= nil then ans = r break end
    end
    e.answer = ans
    C.last_equip = e
    if ans == nil then return end
    ctx.skip = true
    if type(ans) == 'number' and ans >= 0 and ans <= 4 then
      local b, v = gear_base(adv), bit.bor(h, 0x20)
      mem.write_i32(b + 4 + 4 * ans, v); mem.write_i32(b + 0x18 + 4 * ans, v)
    end
  end
  local function equip_post()        -- retail ran: which slot it really wrote (e.actual), against the mirror (tests)
    local e = C.last_equip
    if not e or e.answer ~= nil or e.actual ~= nil then return end
    local g = C.gear(e.adventurer)
    e.actual = false
    for k = 1, 5 do if g.slots[k] ~= e.gear.slots[k] then e.actual = k - 1 end end
    if (e.actual or nil) ~= e.retail then log_(('[customers] on_equip: retail wore %s, mirror said %s (h 0x%x)'):format(tostring(e.actual), tostring(e.retail), e.handle)) end
  end
  function C.on_equip(fn)
    assert(type(fn) == 'function', 'on_equip(fn)')
    if equip_hooked == nil then
      local n = 0
      for site in pairs(EQUIP_SITES) do if hook and hook.callsite(site, { pre = equip_pre, post = equip_post }) then n = n + 1 end end
      equip_hooked = n == 3
      log_(('[customers] on_equip: %d of 3 sale call sites'):format(n))
    end
    if equip_hooked then equip_fns[#equip_fns + 1] = fn end
    return equip_hooked
  end
  return C
end

-- ── orders (API 1.13): 10 slots × 20 bytes at bank + 173560 (openrecet probes/order-customer-week3.md,
-- order-deadline-missed.md, order-late-pickup.md) ──
-- {active, kind, days, s16 roster slot, s16 customer id, qty}.  `days` counts down each morning (0x45e67e, active
-- slots only): 0 = due today, < 0 = late.  Opening the store builds the visit queue and clears `active` on every
-- slot with days <= 0, served or not.  The item is an order KIND (a group: "scarves", "bracelets"), not an item id.
function B.orders(mem, sym, hook, log)
  local O = {}
  local log_ = log or function() end
  O.SLOTS, O.STRIDE, O.OFFSET = 10, 20, 173560
  function O.kind_name(k) return mem.read_cstr(0x6a5db98 + 76 * k + 32, 44) end
  function O.get(i)
    if not i or i < 0 or i >= 10 then return nil end
    local b = bank(mem) + 173560 + 20 * i
    local kind, cust = mem.read_i32(b + 4), mem.read_i16(b + 14)
    return { index = i, active = (mem.read_i32(b) or 0) ~= 0, kind = kind, kind_name = kind and O.kind_name(kind) or nil,
             days = mem.read_i32(b + 8), slot = mem.read_i16(b + 12), customer = cust,
             name = cust and cust >= 0 and cust < 50 and mem.read_cstr(0x6a5ea90 + cust * 0x2c670 + 4, 0x20) or nil,
             qty = mem.read_i32(b + 16) }
  end
  function O.list()                -- the active orders, soonest first
    local t = {}
    for i = 0, 9 do local o = O.get(i) if o and o.active then t[#t + 1] = o end end
    table.sort(t, function(a, b) if a.days ~= b.days then return a.days < b.days end return a.index < b.index end)
    return t
  end
  function O.due(within)           -- active orders with days <= within (default 0: today or late)
    local t = {}
    for _, o in ipairs(O.list()) do if o.days <= (within or 0) then t[#t + 1] = o end end
    return t
  end
  -- coming(): order pickups in THIS store session that have not been served yet.  Opening the store moves every slot
  -- with days <= 0 into the visit queue (0x730aca0, records {customer, roster slot, kind 3 on time / 4 late, order
  -- kind, qty, days}) and clears the slot, so from then on the order is only here.  Visit p serves queue[order[p]]
  -- (order 0x730b1a8); 0x730b528 = visits started.  → {customer, name, kind, kind_name, qty, days, late, now}
  function O.coming()
    local t = {}
    if mem.read_i32(0x438cc08) ~= 4 or mem.read_i32(0x438b1c0) ~= 1 then return t end
    local n, served = math.min(mem.read_i32(0x730ac98) or 0, 64), mem.read_i32(0x730b528) or 0
    for p = math.max(served - 1, 0), n - 1 do
      local qi = mem.read_i32(0x730b1a8 + 4 * p)
      if qi and qi >= 0 and qi < n then
        local b = 0x730aca0 + qi * 24
        local k = mem.read_i32(b + 8)
        if k == 3 or k == 4 then
          local cust, kind = mem.read_i32(b), mem.read_i32(b + 12)
          t[#t + 1] = { customer = cust, name = cust and cust >= 0 and cust < 50 and mem.read_cstr(0x6a5ea90 + cust * 0x2c670 + 4, 0x20) or nil,
                        kind = kind, kind_name = kind and O.kind_name(kind) or nil, qty = mem.read_i32(b + 16),
                        days = mem.read_i32(b + 20), late = k == 4, now = p == served - 1 }
        end
      end
    end
    return t
  end
  -- on_morning(fn(orders, day)): once per new day, right after retail's countdown 0x45e67e (its call sites, post),
  -- with the active orders (soonest first).  A load is not a morning (ask list() from mod.store.on_load).
  local fns, ok = {}, nil
  local function morning()
    local l, day = O.list(), bd(mem, 0xb0fb)
    for i = 1, #fns do
      local good, err = pcall(fns[i], l, day)
      if not good then log_('[orders] on_morning handler: ' .. tostring(err)) end
    end
  end
  function O.on_morning(fn)
    assert(type(fn) == 'function', 'on_morning(fn)')
    if ok == nil then
      local n = 0
      for _, s in ipairs(hook and hook.calls_to(0x45e67e) or {}) do
        if hook.callsite(s, { post = morning }) then n = n + 1 end
      end
      ok = n > 0
      log_(('[orders] on_morning: %d countdown call site(s)'):format(n))
    end
    if ok then fns[#fns + 1] = fn end
    return ok
  end
  -- ── late_pickups(on, opts) (API 1.16): a missed order is picked up late instead of lost ──
  -- Retail (openrecet probes/mod-loader-s17-combo-and-late-orders.md): an order whose day passed with the store shut
  -- comes back at the next opening as queue kind 4, a visit (b5a8 5, 0x464a26) that only scolds ("I had an order,
  -- remember?") and ends it; an on-time pickup answered without the goods (17) or with the wrong item (16) ends it too.
  -- On: kind 4 runs the pickup machine (b5a8 4: imm 0x46331a 05 → 04) with the customer's late line (18 instead of 16:
  -- imm 0x463daf) and no reputation for the deal (the closeness add 0x46467b skipped); gold and EXP are paid as usual.
  -- opts.rearm (default true): an on-time pickup that ends unpaid puts the order back in a slot, overdue (days −1), so
  -- the next opening brings the customer once more, late.  A late visit is the last one.  Off: retail's bytes back.
  -- Changes the simulation (a balance row): the bytes are retail's whenever it is off.
  local LATE = { route = { 0x46331a, '\5', '\4' }, line = { 0x463daf, '\16', '\18' }, rep = { 0x46467b, '\102\1\24', '\144\144\144' } }
  local late_on, late_rearm, late_hooked, late_cur, late_vis = false, true, false, {}, nil
  local function late_set(k, on)
    local t = LATE[k]
    if late_cur[k] == on then return end
    if mem.patch(t[1], on and t[3] or t[2]) then late_cur[k] = on end
  end
  local function qrec(i)
    local b = 0x730aca0 + 24 * i
    return { customer = mem.read_i32(b), slot = mem.read_i32(b + 4), kind = mem.read_i32(b + 8), order_kind = mem.read_i32(b + 12),
             qty = mem.read_i32(b + 16), days = mem.read_i32(b + 20) }
  end
  local function late_pre()
    if not late_on then return end
    local late = mem.read_i32(0x730b5a8) == 4 and qrec(mem.read_i32(0x730ac94) or 0).kind == 4   -- the visit assigned last
    late_set('line', late); late_set('rep', late)
  end
  local function late_post()
    if not late_on then late_vis = nil return end
    local st = mem.read_i32(0x730b534) or 0
    if st ~= 0 and not late_vis then
      if mem.read_i32(0x730b5a8) == 4 then late_vis = { q = qrec(mem.read_i32(0x730ac94) or 0), paid = false } else late_vis = false end
    end
    if late_vis and (st == 7 or st == 10) then late_vis.paid = true end
    if st == 0 and late_vis ~= nil then
      local v = late_vis
      late_vis = nil
      if v and late_rearm and not v.paid and v.q.kind == 3 then         -- one late chance for a missed on-time pickup
        local b = bank(mem) + O.OFFSET
        local free, same
        for i = 0, O.SLOTS - 1 do
          local a = b + O.STRIDE * i
          if (mem.read_i32(a) or 1) == 0 then
            free = free or i
            if not same and mem.read_i32(a + 4) == v.q.order_kind and mem.read_i16(a + 12) == v.q.slot and mem.read_i32(a + 16) == v.q.qty then same = i end
          end
        end
        local i = same or free
        if i then
          local a = b + O.STRIDE * i
          local cust = same and mem.read_i16(a + 14) or v.q.customer
          mem.write_i32(a + 4, v.q.order_kind); mem.write_i32(a + 8, -1); mem.write_i16(a + 12, v.q.slot)
          mem.write_i16(a + 14, cust); mem.write_i32(a + 16, v.q.qty); mem.write_i32(a, 1)
          log_(('[orders] late pickup: order %d (customer %d, kind %d x%d) back in slot %d, overdue'):format(i, cust, v.q.order_kind, v.q.qty, i))
        else
          log_('[orders] late pickup: no free slot, the order is lost')
        end
      end
    end
  end
  function O.late_pickups(on, opts)
    on = on and true or false
    late_rearm = not (opts and opts.rearm == false)
    if on and not late_hooked then
      local s = hook and hook.calls_to(0x4536cb)[1]
      late_hooked = s ~= nil and hook.callsite(s, { pre = late_pre, post = late_post }) and true or false
      if not late_hooked then log_('[orders] late_pickups: sim call not found') return false end
    end
    late_on = on
    late_set('route', on)
    if not on then late_set('line', false); late_set('rep', false) end
    return true
  end
  function O.late_pickups_on() return late_on end
  return O
end

-- ── time (API 1.13): the day's periods and what a town trip costs (openrecet town-map-RE.md "What a trip costs") ──
-- period = bank dword 0xb0fc (0 morning .. 3 evening, 4 = the day ends).  It advances at: a shop session's end
-- (0x462403), the walk home when a stop is owed (house tick 0x48670f: owed → +1), a dungeon departure (0x45c051: +1)
-- and a dungeon exit (0x442cef / 0x48f931: +1, and the owed stop on top).  owed = bank dword 0xb382: set on entering
-- the Market / Merchants' Guild (0x49174e) and on leaving the Pub / Chapel / Town Square scenes (0x45e053..), cleared
-- when it is charged.  The Adventurers' Guild itself never sets it.
function B.time(mem)
  local T = {}
  T.NAMES = { [0] = 'morning', 'midday', 'afternoon', 'evening', 'night' }
  T.HOME, T.MARKET, T.MERCHANTS_GUILD, T.ADVENTURERS_GUILD = 0, 1, 3, 6
  function T.period() return bd(mem, 0xb0fc) end
  function T.owed() return (bd(mem, 0xb382) or 0) ~= 0 end
  function T.on_map() return mem.read_i32(0x438b1c0) == 8 end
  function T.cursor() return mem.read_i32(0x9643684) end      -- the destination under the map's cursor (0..6)
  function T.dest(d)               -- the map's own state for a destination: 0 off, 1 open, 2 highlighted; closed = the red label
    return mem.read_i32(0x9643588 + 4 * d), (mem.read_i32(0x964362c + 4 * d) or 0) ~= 0
  end
  -- what choosing `dest` on the map costs, in periods:
  --   home: {now = what the walk home takes (0 / 1)}
  --   the Adventurers' Guild: {now = 0, later = 0, dungeon = a run from there, exit included (2, or 3 with a stop owed)}
  --   any other place: {now = 0, later = what it adds to the walk home (1, or 0 when a stop is already owed)}
  function T.cost(dest)
    local owed = T.owed() and 1 or 0
    if dest == 0 then return { now = owed, later = 0 } end
    if dest == 6 then return { now = 0, later = 0, dungeon = (T.short_trips_on() and 1 or 2) + owed } end
    return { now = 0, later = 1 - owed }
  end
  -- short_trips(on) (API 1.17): a dungeon run costs 1 period instead of 2 (openrecet probes/mod-loader-s18-debt-
  -- and-trips.md).  Retail adds one period at the departure (0x45c31b, the guild's depart commit) and one at the exit
  -- (portal 0x44330b / result screen 0x48f9b0, + the owed stop); the departure's is skipped.  The map's guild gate
  -- (0x49df0d: off when period ≥ 3, or ≥ 2 with a stop owed = when the run would end past the day) moves with it: off
  -- only at period 3 with a stop owed.  Changes the simulation; off = retail's bytes.  The map's own box still says 2.
  local SHORT = { { 0x45c31b, '\255\131\240\195\2\0', '\144\144\144\144\144\144' }, { 0x49df15, '\125\29', '\144\144' },
                  { 0x49df18, '\195', '\193' } }
  local short_on = false
  function T.short_trips(on)
    on = on and true or false
    if on == short_on then return true end
    for _, p in ipairs(SHORT) do if not mem.patch(p[1], on and p[3] or p[2]) then return false end end
    short_on = on
    return true
  end
  function T.short_trips_on() return short_on end
  return T
end

-- ── debt (API 1.17): the payments (openrecet probes/mod-loader-s18-debt-and-trips.md) ──
-- Every amount comes from one function, 0x48d997 (story: 10,000 / 30,000 / 80,000 / 200,000 / 500,000 by the week's
-- payment day; Survival: 20,000 … by day / 7; ÷ 100 with bank byte 0x2bc56), called fresh by the day summary (which
-- caches the night's amount at 0x74b2f4c: the collection form, the countdown, the short check), the pause calendar
-- ("N pix Payment Due!") and the daily rating's divisor.  Nothing about it is saved: an amount changed here is the
-- amount everywhere.
function B.debt(mem, sym, hook, log)
  local D = {}
  local log_ = log or function() end
  function D.due() return mem.read_i32(0x74b2f4c) end       -- the amount of the payment being collected (cached)
  function D.paid() return mem.read_i32(0x74b2f48) end      -- paid so far on the collection form
  function D.mode() return bd(mem, 0xb759) end              -- 0 story, 2 Survival, 3 Endless (no payments)
  -- scale(num, den) / add(extra) — every payment amount becomes amount × num / den + extra (integer, rounded down),
  -- natively at 0x48d997's single exit (0x48da6c: `mov eax,edi / pop edi / pop esi / ret`, 5 bytes → a jmp to a loader
  -- thunk): the day summary that caches the night's amount runs off the engine thread, where Lua hooks do not run.
  -- scale(1, 1) with add(0) = retail's bytes back.
  local thunk, num_, den_, extra_ = nil, 1, 1, 0
  local EXIT, EXIT_BYTES = 0x48da6c, '\139\199\95\94\195'
  local function le32(v) v = v % 4294967296 return string.char(v % 256, math.floor(v / 256) % 256, math.floor(v / 65536) % 256, math.floor(v / 16777216) % 256) end
  local function apply()
    if num_ == den_ and extra_ == 0 then
      if thunk then mem.patch(EXIT, EXIT_BYTES) end
      return true
    end
    if not thunk then
      -- mov eax,edi; imul dword [num]; idiv dword [den]; add eax,[extra]; pop edi; pop esi; ret — data at +0x20 / 24 / 28
      local code = '\139\199' .. '\247\45\0\0\0\0' .. '\247\61\0\0\0\0' .. '\3\5\0\0\0\0' .. '\95\94\195'
      code = code .. string.rep('\204', 0x20 - #code) .. le32(1) .. le32(1) .. le32(0)
      thunk = mem.thunk(code)
      if not thunk then return false end
      mem.write_u32(thunk + 4, thunk + 0x20); mem.write_u32(thunk + 10, thunk + 0x24); mem.write_u32(thunk + 16, thunk + 0x28)
    end
    mem.write_i32(thunk + 0x20, num_); mem.write_i32(thunk + 0x24, den_); mem.write_i32(thunk + 0x28, extra_)
    return mem.patch(EXIT, '\233' .. le32(thunk - (EXIT + 5)))
  end
  function D.scale(num, den)
    num, den = math.floor(num or 1), math.floor(den or 1)
    if den <= 0 or num < 0 then return false end
    if num == den then num, den = 1, 1 end
    num_, den_ = num, den
    return apply()
  end
  function D.add(extra) extra_ = math.floor(extra or 0) return apply() end
  function D.scale_now() return num_, den_, extra_ end

  -- on_short(fn(e)) — a payment night that came up short (API 1.17): after the countdown took every coin (broke
  -- 0x74b2f54), before the verdict (the A press at 0x48e029 reads it).  e = {due, paid, gold_before (at the Z press),
  -- day, mode}.  A handler returning true forgives it: short 0x74b2f10 and broke cleared, so the night ends as a paid
  -- one (PAID stamp, Tear's verdict 0/4, the next morning); the shortfall is the mod's to carry (add()).  Not offered
  -- on day 36 (retail plays the ending or game over there from other flags).  Engine thread: the night's update runs
  -- in the loop's sim call.
  local short_fns, short_hooked, short_seen, short_gold, short_done = {}, false, false, nil, false
  local function short_tick()
    local short = (mem.read_i32(0x74b2f10) or 0) ~= 0
    if not short then short_seen, short_gold, short_done = false, nil, false return end
    if not short_seen then short_seen = true; short_gold = bd(mem, 3) end
    if short_done or (mem.read_i32(0x74b2f54) or 0) == 0 then return end
    short_done = true
    local e = { due = D.due(), paid = D.paid(), gold_before = short_gold, day = bd(mem, 0xb0fb), mode = D.mode() }
    if e.day == 36 then return end
    local forgive = false
    for i = 1, #short_fns do
      local ok, r = pcall(short_fns[i], e)
      if not ok then log_('[debt] on_short handler: ' .. tostring(r)) elseif r == true then forgive = true end
    end
    if forgive then
      mem.write_i32(0x74b2f54, 0); mem.write_i32(0x74b2f10, 0)
      log_(('[debt] short night forgiven: %d of %d paid'):format(e.paid or 0, e.due or 0))
    end
  end
  function D.on_short(fn)
    assert(type(fn) == 'function', 'on_short(fn)')
    if not short_hooked then
      local s = hook and hook.calls_to(0x4536cb)[1]
      short_hooked = s ~= nil and hook.callsite(s, { post = short_tick }) and true or false
    end
    if short_hooked then short_fns[#short_fns + 1] = fn end
    return short_hooked
  end
  return D
end

-- ── dialog / event scripts (iv/iv%d_%d.ivt; openrecet scene1_dialogue*) ──
-- mod scripts (API 1.23): dialog.source(g, s, text | fn(g, s) → text) — an event script of the mod's own, compiled
-- by retail like any iv/iv<g>_<s>.ivt.  The compiler 0x46ddea tries the loose file first (fopen at 0x46de1f): for a
-- registered id that call opens a file the loader writes (rml_iv\ beside the exe) from the text at that moment.  Ids:
-- groups 20..46 (retail uses 0..19; the seen bytes 60·g + s stay inside the bank and the save header).  The text gets
-- CRLF line ends (msg text is copied up to CR), ';' → ',' (a ';' is the compiler's modal syntax-error box) and an
-- end: line if missing.  The seen bytes end: writes (bank +0x2d3a0 + 60·g + s, header 0x56e5790 + 60·g + s) are put
-- back when the script is over: saves stay vanilla.  openrecet probes/mod-loader-s17-text-and-scenes.md §1b.
local dsrc = { map = {}, hooked = false, keep = {}, seen = nil }
function B.dialog(mem, sym, hook, log, cfg_get, cfg_set, extras)
  local D = {}
  local function seen_at(g, s) return bank(mem) + 0x2d3a0 + 60 * g + s, 0x56e5790 + 60 * g + s end
  function D.source(g, s, src)
    if type(g) ~= 'number' or g < 20 or g > 46 or type(s) ~= 'number' or s < 0 or s > 59 then
      error('dialog.source: mod scripts are groups 20..46, numbers 0..59', 2)
    end
    dsrc.map[g * 100 + s] = src
    if dsrc.hooked or not hook then return true end
    dsrc.hooked = true
    pcall(ffi.cdef, 'int CreateDirectoryA(const char *, void *);')
    pcall(ffi.C.CreateDirectoryA, 'rml_iv', nil)
    hook.callsite(0x46de1f, { pre = function(ctx)
      local gg, ss = mem.read_i32(0x5c7a2c) or -1, mem.read_i32(0x5c7a30) or -1
      local e = dsrc.map[gg * 100 + ss]
      if not e then return end
      local text = e
      if type(e) == 'function' then
        local ok, r = pcall(e, gg, ss)
        if not ok then log('[dialog] source ' .. gg .. '_' .. ss .. ': ' .. tostring(r)) return end
        text = r
      end
      if type(text) ~= 'string' then return end
      text = text:gsub('\r\n', '\n'):gsub('\r', '\n'):gsub(';', ',')
      if not text:find('\nend:') and not text:find('^end:') then text = text .. '\nend:\n' end
      text = text:gsub('\n', '\r\n')
      local path = ('rml_iv\\iv%d_%d.ivt'):format(gg, ss)
      local f = io.open(path, 'wb')
      if not f then log('[dialog] cannot write ' .. path) return end
      f:write(text); f:close()
      local b = dsrc.keep[path] or ffi.new('char[?]', #path + 1, path)
      dsrc.keep[path] = b
      mem.write_u32(ctx.esp, tonumber(ffi.cast('uint32_t', b)))
      local a, h = seen_at(gg, ss)
      dsrc.seen = { a, mem.read_u8(a), h, mem.read_u8(h), started = false }
    end })
    if extras and extras.on_tick then
      extras.on_tick(function()
        local sn = dsrc.seen
        if not sn then return end
        local st = D.state() or 0
        if st ~= 0 then sn.started = true
        elseif sn.started then
          mem.write_u8(sn[1], sn[2]); mem.write_u8(sn[3], sn[4])
          dsrc.seen = nil
        end
      end)
    end
    return true
  end
  function D.sourced(g, s) return dsrc.map[g * 100 + s] ~= nil end
  function D.state() return mem.read_i32(0x438b1c8) end       -- 0 none, 2 loading, 1 running
  function D.active() return (D.state() or 0) ~= 0 end
  function D.script() return mem.read_i32(0x5c7a2c), mem.read_i32(0x5c7a30) end   -- group, number (current / last)
  function D.row(r) return mem.read_cstr(0x73652b8 + r * 0x100, 256) end
  function D.rows() return mem.read_i32(0x73a6bd0) end        -- rows of the current line (from 0x73a6a38)
  function D.line()                -- the line on screen: {first_row, rows = {…}, revealed, speaker, portrait} or nil
    local f = mem.read_i32(0x73a6a38)
    if not D.active() or not f or f < 0 then return nil end
    local t = {}
    for r = f, f + math.min(D.rows() or 0, 8) - 1 do t[#t + 1] = D.row(r) or '' end
    return { first_row = f, rows = t, revealed = (mem.read_i32(0x73a3e04) or 0) ~= 0,
             reveal = mem.read_i32(0x73a3e00), speaker = mem.read_i32(0x73a6da0), portrait = mem.read_i32(0x73a3e10) }
  end
  function D.bubble()              -- the speech bubble over an actor (up to 4 lines)
    local n = mem.read_i32(0x648244) or 0
    if n <= 0 then return nil end
    local t = {}
    for i = 0, math.min(n, 4) - 1 do t[#t + 1] = mem.read_cstr(0x647e24 + i * 256, 256) end
    return t
  end
  -- acts: start event script group/num (retail no-ops while another runs); changes the sim
  function D.start(group, num, mode) return ffi.cast(FN_I_III, 0x44ba2c)(group, num, mode or 0) end
  return D
end

-- ── audio (DirectMusic 8; openrecet audio-backend.md) ──
local TRACKS = { [0] = 'title', 'town', 'sougen', 'cave', 'forest', 'ruins', 'boss', 'over', 'open', 'close',
                 [11] = 'fanfare', [13] = 'clear', [15] = 'rival', [17] = 'lastd', [18] = 'fever', [20] = 'water' }
function B.audio(mem, sym, hook, log)
  local A = {}
  A.TRACKS = TRACKS
  function A.bgm() return mem.read_i32(0x5d1960) end           -- the playing track (-1 none)
  function A.bgm_name(t) return TRACKS[t or A.bgm()] end
  function A.bgm_file(t)
    local p = mem.read_u32(0x5d190c + 4 * t)
    return p and p ~= 0 and mem.read_cstr(p, 128) or nil
  end
  -- acts: swap the BGM now (0..20, -2 stop).  Retail's selector (sim_b 0x49966a) asks for its own track again on
  -- the next tick (measured S11: play_bgm(3) → 9 a tick later), so a lasting change is `override`.
  function A.play_bgm(t) return ffi.cast(FN_I_I, 0x499200)(t) end
  -- override(track | nil): every BGM swap retail asks for (0x499200, the selector included) plays `track` instead;
  -- nil = retail's own pick again (the next swap call).  A Tier-2 hook, installed on first use.
  local ov, hooked
  function A.override(t)
    if t ~= nil and not hooked then
      hooked = hook.typed(0x499200, 'int __cdecl (int)', { pre = function(ctx) if ov ~= nil then ctx.args[1] = ov end end })
      if not hooked then return false end
      log('[audio] bgm override hook on 0x499200')
    end
    ov = t
    if t ~= nil then ffi.cast(FN_I_I, 0x499200)(t) end
    return true
  end
  function A.overridden() return ov end
  -- load_track(path [, {loop = true}]) (API 1.20) → seg | nil, err: a WAV file (an absolute path; 16-bit PCM — e.g.
  -- mod.media.to_wav's output) loaded as a DirectMusic segment by retail's own loader object 0x9643104
  -- (LoadObjectFromFile, CLSID / IID at 0x51a5a0 / 0x51a0c0 as its init uses), repeats set, downloaded to the
  -- performance 0x9643100; length + loop points set (as core/bgmloop does) so wine loops it without a gap.
  -- set_track(t, seg | nil): retail's track t plays seg instead (swapped into 0x9643038[t]; nil = retail's own back);
  -- t playing now restarts with it.  Main thread.
  local VT = ffi.typeof('void ***')
  local LOADF = ffi.typeof('int (__stdcall *)(void *, const void *, const void *, const uint16_t *, void **)')
  local SETREP = ffi.typeof('int (__stdcall *)(void *, uint32_t)')
  local DOWN = ffi.typeof('int (__stdcall *)(void *, void *)')
  local SETLEN = ffi.typeof('int (__stdcall *)(void *, int32_t)')
  local SETLP = ffi.typeof('int (__stdcall *)(void *, int32_t, int32_t)')
  local swapped = {}
  local function wav_seconds(path)
    local f = io.open(path, 'rb')
    if not f then return 0 end
    local h = f:read(12)
    if not h or h:sub(1, 4) ~= 'RIFF' or h:sub(9, 12) ~= 'WAVE' then f:close() return 0 end
    local rate, align
    while true do
      local ck = f:read(8)
      if not ck or #ck < 8 then break end
      local id, sz = ck:sub(1, 4), ck:byte(5) + ck:byte(6) * 256 + ck:byte(7) * 65536 + ck:byte(8) * 16777216
      if id == 'fmt ' then
        local fm = f:read(sz)
        rate = fm:byte(5) + fm:byte(6) * 256 + fm:byte(7) * 65536 + fm:byte(8) * 16777216
        align = fm:byte(13) + fm:byte(14) * 256
        if sz % 2 == 1 then f:read(1) end
      elseif id == 'data' then f:close() return (rate and align and align > 0) and sz / align / rate or 0
      else f:seek('cur', sz + sz % 2) end
    end
    f:close()
    return 0
  end
  function A.load_track(path, o)
    o = o or {}
    local loader, perf = mem.read_u32(0x9643104) or 0, mem.read_u32(0x9643100) or 0
    if loader == 0 or perf == 0 or (mem.read_u32(0x96430fc) or 0) == 0 then return nil, 'audio not up' end
    local w = ffi.new('uint16_t[?]', #path + 1)
    for i = 1, #path do w[i - 1] = path:byte(i) end
    local out = ffi.new('void *[1]')
    local vt = ffi.cast(VT, loader)[0]
    local hr = ffi.cast(LOADF, vt[14])(ffi.cast('void *', loader), ffi.cast('void *', 0x51a5a0), ffi.cast('void *', 0x51a0c0), w, out)
    if hr < 0 or out[0] == nil then return nil, ('LoadObjectFromFile 0x%08x'):format(bit.band(hr, 0xffffffff)) end
    local seg = out[0]
    local sv = ffi.cast(VT, seg)[0]
    ffi.cast(SETREP, sv[6])(seg, o.loop == false and 0 or 0xffffffff)
    ffi.cast(DOWN, sv[29])(seg, ffi.cast('void *', perf))
    if o.loop ~= false then
      local secs = wav_seconds(path)
      if secs > 0 then
        local ticks = math.floor(secs * 1536 + 0.5)
        ffi.cast(SETLEN, sv[4])(seg, ticks); ffi.cast(SETLP, sv[23])(seg, 0, ticks)
      end
    end
    return tonumber(ffi.cast('uint32_t', seg))
  end
  function A.set_track(t, seg)
    if t < 0 or t > 20 then return false end
    local a = 0x9643038 + 4 * t
    if seg then
      if swapped[t] == nil then swapped[t] = mem.read_u32(a) end
      mem.write_u32(a, seg)
    else
      if swapped[t] == nil then return true end
      mem.write_u32(a, swapped[t]); swapped[t] = nil
    end
    if A.bgm() == t then mem.write_i32(0x5d1960, -1); ffi.cast(FN_I_I, 0x499200)(t) end   -- restart with the new one
    return true
  end
  function A.tracks_swapped() local r = {} for t in pairs(swapped) do r[#r + 1] = t end return r end
  function A.play_se(res) return ffi.cast(FN_I_I, 0x499519)(res) end   -- an SE by resource id (0x143 confirm, 0x146 cursor, 333 sale): played by sim_b
  function A.play_file(path) return ffi.cast(FN_I_S, 0x49933c)(path) ~= 0 end   -- the voice slot (one at a time)
  function A.fade_out(d) return ffi.cast(FN_I_I, 0x499538)(d) end
  function A.volumes() return { music = mem.read_i32(0x56e5778), sound = mem.read_i32(0x56e5774), voice = mem.read_i32(0x56e577c) } end
  return A
end

-- ── Merchants' Guild / Market (scene 6; openrecet merchant-guild-RE.md) ──
-- no mode 3 (never set: probe guild-sell-expansion); Buy and Sell share list 0 → quantity 8
local GMODES = { [0] = 'list', [1] = 'main', [2] = 'talk', [4] = 'expansion', [5] = 'fusion_confirm', [6] = 'result', [8] = 'quantity' }
function B.guild(mem, sym, hook, log)
  local G = {}
  G.MODES = GMODES
  function G.here() return (mem.read_i32(0x438b1c0) or 0) == 6 end
  function G.market() return (mem.read_i32(0x963c5f0) or 0) ~= 0 end   -- 0 guild, 1 market
  function G.mode() return mem.read_i32(0x9642c00) end
  function G.mode_name() return GMODES[G.mode()] end
  function G.cursor() return mem.read_i32(0x9642c04) end
  function G.list_cursor() return mem.read_i32(0x9642c10), mem.read_i32(0x9642c0c) end    -- cursor, scroll
  function G.fusion_cursor() return mem.read_i32(0x9642c30), mem.read_i32(0x9642c34) end
  function G.quantity() return { qty = mem.read_i32(0x9642c5c), unit = mem.read_i32(0x9642c60), item = mem.read_i32(0x9642c58), max = mem.read_i32(0x5cfae4) } end
  function G.stock(slot)           -- guild stock by item slot: count, timer (bank +0x295f8, i16 × 2)
    local b = bank(mem) + 0x295f8 + 4 * slot
    return mem.read_i16(b), mem.read_i16(b + 2)
  end
  function G.expansion_cost(tier) return mem.read_i32(0x5cfad4 + 4 * tier) end
  function G.recipes() return mem.read_i32(0x9642bf4) end
  G.OPTIONS = { [0] = 'buy', 'sell', 'talk', 'fusion', 'leave', [6] = 'expansion' }
  function G.options()             -- the main list as shown: option types (0x9640624, count 0x5cfab4)
    local t = {}
    for i = 0, math.min(mem.read_i32(0x5cfab4) or 0, 16) - 1 do t[#t + 1] = mem.read_i32(0x9640624 + 4 * i) end
    return t
  end
  -- ── fusion (API 1.17; openrecet probes/mod-loader-s18-shop-tables.md "Fusion") ──
  -- recipe r = 0x9640650 + 48·r: +0 output record index, +8..+0x10 ingredient record indices (−1 none), +0x1c..+0x24
  -- counts; item id = record +0x34.  Yes on "Fusing %s.<BR>Continue?" (box 0x434def at 0x49302f) runs the copy picker
  -- 0x469155(id, qty, plus) per ingredient (call 0x492ea4) with a +N budget from 15: per copy, the exact +N left, else the
  -- smallest above it, else the largest below — so the first copy taken is the best one; output +N = 15 − what is
  -- left = min(15, the copies' +N summed).  Copies come from storage only (shelves untouched).
  local function rid(idx) return idx and idx >= 0 and mem.read_i32(0x95d3804 + 0x2cc * idx) or nil end
  function G.recipe(r)
    r = r or mem.read_i32(0x9642c30)
    if not r or r < 0 or r >= (mem.read_i32(0x9642bf4) or 0) then return nil end
    local b = 0x9640650 + 48 * r
    local t = { index = r, output = rid(mem.read_i32(b)), parts = {} }
    for k = 0, 2 do
      local idx = mem.read_i32(b + 8 + 4 * k)
      if idx and idx ~= -1 then t.parts[#t.parts + 1] = { id = rid(idx), qty = mem.read_i32(b + 0x1c + 4 * k) } end
    end
    return t
  end
  local function storage()
    local t, n = {}, bd(mem, 0xaec6) or 0
    for i = 0, math.min(n, 20000) - 1 do t[#t + 1] = bd(mem, 6 + i) end
    return t
  end
  -- pick(list, id, plus, policy) → index in list (or nil): "retail" = 0x469155's rule; "plain" = the lowest +N copy
  local function pick(list, id, plus, policy)
    local exact, above, above_q, below, below_q, low, low_q
    for i, h in ipairs(list) do
      if h ~= -1 and bit.rshift(h, 6) == id then
        local q = bit.band(h, 0xf)
        if not low or q < low_q then low, low_q = i, q end
        if q == plus then exact = exact or i
        elseif q > plus then if not above or q < above_q then above, above_q = i, q end
        else if not below or q > below_q then below, below_q = i, q end end
      end
    end
    if policy == 'plain' then return low end
    return exact or above or below
  end
  -- plan(policy [, recipe]) → {uses = {handles…}, plus (the output's +N), short (a copy missing)} — what Yes would do
  function G.fusion_plan(policy, r)
    local rec = type(r) == 'table' and r or G.recipe(r)
    if not rec then return nil end
    local list, left, uses, short = storage(), 15, {}, false
    for _, p in ipairs(rec.parts) do
      for _ = 1, p.qty or 0 do
        local i = pick(list, p.id, left, policy)
        if not i then short = true break end
        local h = table.remove(list, i)
        uses[#uses + 1] = h
        left = math.max(0, left - bit.band(h, 0xf))
      end
    end
    return { uses = uses, plus = 15 - left, short = short, output = rec.output }
  end
  -- fusion_policy(p): "retail" (nil) or "plain" — the copies Yes consumes (the call 0x492ea4 to 0x469155 replaced: our
  -- pick, retail's own one-handle removal 0x469241, the budget returned as retail would).  Changes the sim.
  local REMOVE = ffi.cast(FN_I_I, 0x469241)
  local fpolicy, fhooked = nil, false
  local function fusion_pre(ctx)
    if not fpolicy or fpolicy == 'retail' then return end
    local id, qty, plus = mem.read_i32(ctx.esp), mem.read_i32(ctx.esp + 4), mem.read_i32(ctx.esp + 8)
    if not id or id == -1 or not qty or qty == 0 then return end
    for _ = 1, qty do
      local list = storage()
      local i = pick(list, id, plus, fpolicy)
      if not i then break end
      local h = list[i]
      if REMOVE(h) == 0 then break end
      plus = math.max(0, plus - bit.band(h, 0xf))
    end
    ctx.eax = plus
    ctx.skip = true
  end
  function G.fusion_policy(p)
    if p and p ~= 'retail' and not fhooked then
      fhooked = hook and hook.callsite(0x492ea4, { pre = fusion_pre }) and true or false
      if not fhooked then return false end
    end
    fpolicy = p
    return true
  end
  function G.fusion_policy_now() return fpolicy or 'retail' end
  -- on_fusion_box(fn(e)) → text: the "Fusing %s.<BR>Continue?" box (0x434def at 0x49302f); e = {recipe, text}; a
  -- handler returns the box's text (\n or <BR> between rows; ≤ 250 bytes) or nil.  Retail copies the text at the call.
  local FTEXT = ffi.new('char[256]')
  local box_fns, box_hooked = {}, false
  function G.on_fusion_box(fn)
    assert(type(fn) == 'function', 'on_fusion_box(fn)')
    if not box_hooked then
      box_hooked = hook and hook.callsite(0x49302f, { pre = function(ctx)
        local e = { recipe = G.recipe(), text = mem.read_cstr(mem.read_u32(ctx.esp) or 0, 250) }
        for i = 1, #box_fns do
          local ok, r = pcall(box_fns[i], e)
          if not ok then if log then log('[guild] on_fusion_box: ' .. tostring(r)) end
          elseif type(r) == 'string' and r ~= '' then
            ffi.copy(FTEXT, (r:gsub('\n', '<BR>')):sub(1, 250))
            mem.write_u32(ctx.esp, tonumber(ffi.cast('uintptr_t', FTEXT)))
            return
          end
        end
      end }) and true or false
    end
    if box_hooked then box_fns[#box_fns + 1] = fn end
    return box_hooked
  end
  return G
end

-- ── encyclopedia (pause / title; openrecet encyclopedia-RE.md, probes/pause-encyclopedia.md) ──
function B.encyclopedia(mem)
  local E = {}
  function E.open() return (mem.read_i32(0x9643690) or 0) > 0 and (mem.read_i32(0x964c42c) or 0) > 0 end
  function E.cursor() return { category = mem.read_i32(0x964c428), row = mem.read_i32(0x964c410), col = mem.read_i32(0x964c430),
                               top = mem.read_i32(0x9646640), rows = mem.read_i32(0x9643690), detail = mem.read_i32(0x964c434) ~= 0 } end
  function E.categories() return mem.read_i32(0x964c42c) end
  function E.completion() return mem.read_i32(0x964c420), mem.read_i32(0x9643688) end   -- seen, total (set by the page's setup)
  -- persistent seen flags: bank +0x279d8 + r * 0x48 {category key, count, flags by subindex}
  function E.seen(id)
    local b0 = bank(mem) + 0x279d8
    local cat, sub = math.floor(id / 100), id % 100
    for r = 0, 99 do
      local b = b0 + r * 0x48
      if mem.read_i32(b) == cat then return (mem.read_u8(b + 7 + sub) or 0) ~= 0 end   -- +7 + sub (S11 probe: items 1..3 = bytes +8..+10)
    end
    return false
  end
  return E
end

-- ── news (Tear's News Summary; openrecet news-daily-RE.md) ──
function B.news(mem)
  local N = {}
  function N.definition(id)
    if not id or id <= 0 or id > (mem.read_i32(0x6a46f88) or 0) then return nil end
    local b = 0x56e0e00 + (id - 1) * 0xbc
    return { id = id, body = mem.read_cstr(b, 128), category = mem.read_i32(b + 0xa0), item = mem.read_i32(b + 0xa4),
             attr = mem.read_u32(b + 0x9c), rate = mem.read_i32(b + 0x90) }
  end
  -- text(body, item) (API 1.15): a news body as retail prints it — '<' + the 2 bytes after it replaced by the plural
  -- name of the target item (the generator's splice 0x436932; target > 10 → its record), line ends trimmed
  function N.text(body, item)
    if not body then return nil end
    local plural
    if item and item > 10 then
      local s = lookup_slot(item)
      if s >= 0 then plural = mem.read_cstr(IREC + s * ISTRIDE + 0x8a, 64) end
    end
    body = body:gsub('<..', function() return plural or '' end)
    return (body:gsub('[\r\n%s]+$', ''))
  end
  -- today's news: {item (-1 = a category / attribute), id, trend (-2..2, 100 generic), days, body}
  -- 1.15: + text (N.text: the item spliced in), rate (the definition's: -2..2, 0 = a boom / fad), last_day (days = 1:
  -- the next morning's pass ends it)
  function N.active()
    local t, b0 = {}, bank(mem) + 0x275c8
    for i = 0, 19 do
      local b = b0 + i * 12
      local id = mem.read_i32(b + 4)
      if id and id > 0 then
        local d = N.definition(id)
        local item, days = mem.read_i32(b), mem.read_u8(b + 9)
        t[#t + 1] = { item = item, id = id, trend = mem.read_i8(b + 8), days = days,
                      body = d and d.body, text = d and N.text(d.body, item), rate = d and d.rate, last_day = days == 1 }
      end
    end
    return t
  end
  function N.headlines()           -- the summary rows as Tear shows them
    local t, b = {}, bank(mem)
    for r = 0, math.min(bd(mem, 0xa9b0) or 0, 64) - 1 do
      t[#t + 1] = (mem.read_cstr(b + 0x2a6c4 + r * 0x100, 256) or ''):gsub('%s+$', '')
    end
    return t
  end
  function N.booms()               -- {item, ttl} pairs (bank +0x2dde4)
    local t, b = {}, bank(mem) + 0x2dde4
    for i = 0, 19 do
      local id = mem.read_i16(b + 4 * i)
      if id and id > 0 then t[#t + 1] = { item = id, ttl = mem.read_i16(b + 4 * i + 2) } end
    end
    return t
  end
  -- retail's trend for a handle: -2..1 (0x4361b2; it also writes the debug-text screen = render scratch)
  function N.trend(h) return ffi.cast(FN_I_I, 0x4361b2)(h) end
  return N
end

-- ── calendar, debt, merchant level (bank dwords 0xb0f6..0xb100, 0xb759) ──
function B.calendar(mem)
  local K = {}
  K.TIMES = { [0] = 'morning', 'noon', 'afternoon', 'evening', 'night' }
  function K.day() return bd(mem, 0xb0fb) end                  -- 0-based (the HUD shows +1)
  function K.time() return bd(mem, 0xb0fc) end                 -- 0 morning .. 3 evening; 4 ends the day
  function K.game_mode() return bd(mem, 0xb759) end
  function K.payment_day() return bd(mem, 0xb0fa) end          -- the next payment day (cached)
  -- story mode's payment due by payment day (0x48d997): survival / endless use a weekly table → nil here
  function K.payment_due(pday)
    pday = pday or K.payment_day()
    if not pday then return nil end
    if pday <= 8 then return 10000 elseif pday <= 15 then return 30000 elseif pday <= 22 then return 80000
    elseif pday <= 29 then return 200000 else return 500000 end
  end
  function K.gold() return bd(mem, 3) end
  function K.day_start_gold() return bd(mem, 0xb0f6) end
  function K.score() return bd(mem, 0xb0f7), bd(mem, 0xb0f8) end   -- total, today
  function K.level() return bd(mem, 0xb100) end                -- merchant level, 0-based
  function K.exp() return { exp = bd(mem, 0xb0fd), from = bd(mem, 0xb0fe), to = bd(mem, 0xb0ff) } end
  return K
end

-- ── dungeon (openrecet tools/drive/vars.json; bosses/combat-core.md) ──
function B.dungeon(mem, sym, hook, log)
  local G = {}
  function G.here() return (mem.read_i32(0x438b4dc) or 0) >= 4 and (mem.read_i32(0x438b1c0) or 0) == 1 end
  function G.id() return mem.read_i32(0x438b4c8) end
  function G.floor() return mem.read_i32(0x438b4cc) end        -- 0-based (HUD +1)
  function G.leader() return { hp = mem.read_f32(0x56db0bc), sp = mem.read_f32(0x56db0c0), atk = mem.read_i32(0x56db0ac),
                               def = mem.read_i32(0x56db0b0) } end
  function G.exit_cell() return mem.read_i32(0x438b43c), mem.read_i32(0x438b440) end
  function G.portal() return mem.read_i32(0x438be9c), mem.read_i32(0x438bea8) == 1 end   -- prompt up, a return portal
  function G.control() return mem.read_i32(0x438b8b0) == -1 end
  -- 1.16 (openrecet probes/mod-loader-s17-dungeon-hud.md): drops = items lying on the floor (record table C 0x6956cb0,
  -- 200 × 0x94; type ≥ 7 = item id type − 7; state 0 falling, 1 at rest, 2 rising into the bag by itself (a chest's)).
  -- → { {slot, id, plus, unappraised, handle (the bag handle it becomes), state, x, y, z, reach (the item A takes now)} }
  function G.drops()
    local t = {}
    local reach = mem.read_i32(0x56dae40) or -1
    for i = 0, 199 do
      local b = 0x6956cb0 + i * 0x94
      local ty = mem.read_i32(b + 0x28)
      if ty and ty >= 7 then
        local id, un, plus = ty - 7, (mem.read_i32(b + 0x38) or 0) ~= 0, mem.read_i32(b + 0x3c) or 0
        t[#t + 1] = { slot = i, id = id, plus = plus, unappraised = un, handle = id * 64 + (un and 16 or 0) + plus,
                      state = mem.read_i32(b + 0x40), x = mem.read_f32(b), y = mem.read_f32(b + 4), z = mem.read_f32(b + 8),
                      reach = reach == i }
      end
    end
    return t
  end
  -- boss_floor() (retail's 0x4319d6, pure); bosses() = boss-class actors (0x431990(type), pure) in use and alive:
  -- {index, type, hp, max_hp, bar (the displayed, easing value), level, ai (8 = the intro)}
  local BOSS_FLOOR = ffi.cast(ffi.typeof('int (__cdecl *)(void)'), 0x4319d6)
  local BOSS_TYPE = ffi.cast(ffi.typeof('int (__cdecl *)(int)'), 0x431990)
  function G.boss_floor() return G.here() and BOSS_FLOOR() ~= 0 end
  function G.bosses()
    local t = {}
    for i = 0, 127 do
      local b = 0x76b970 + i * 0xba4
      local use = mem.read_i32(b + 0x428) or 0
      local ty = mem.read_i32(b + 0x424)
      if use ~= 0 and use ~= 2 and ty and ty >= 0 and BOSS_TYPE(ty) ~= 0 then
        local hp = mem.read_f32(b + 0x42c) or 0
        if hp > 0 then
          t[#t + 1] = { index = i, type = ty, hp = hp, max_hp = mem.read_f32(b + 0x434), bar = mem.read_f32(b + 0x430),
                        level = mem.read_i32(b + 0xae0), ai = mem.read_i32(b + 0xa54) }
        end
      end
    end
    return t
  end
  function G.hud_slide() return mem.read_f32(0x438b1dc) end   -- 1 = the HUD slid off (a boss intro), 0 = in play
  -- on_drop(fn(e)) (API 1.17) — an enemy's drop roll (0x42e1a6(actor), every call site): retail draws r = rand()%1000
  -- against five weights (floats 0x438bef4 + 4k, × 1000, cumulative): kinds 0 / 1 = fixed lists, 2 / 3 / 4 = the enemy's
  -- own item at rarity 0 / 1 / 2 (0x43183e(type, rarity, variant): a table lookup, no rand), the rest = nothing.
  -- (call sites 0x42ea2b, 0x431337.)  e = {actor, type, variant, items = {[0] = id, id, id}, weights = {[0] = w0 .. w4}}; a handler returns a new weights
  -- table (any of [0..4]) or nil.  Written before the roll; after it each weight still holding the written value gets
  -- retail's back (the roll's own refresh 0x435fbb may already have replaced them).  No rand is added; a different
  -- outcome changes the draws after it (an item spawn draws 5).  openrecet probes/mod-loader-s18-drops.md.
  local W0 = 0x438bef4
  local LOOK = ffi.cast(FN_I_III, 0x43183e)
  local drop_fns, drop_hooked, drop_saved = {}, false, nil
  local done_fns, drop_e = {}, nil
  local function drop_pre(ctx)
    drop_saved, drop_e = nil, nil
    if #done_fns > 0 then
      local a = mem.read_u32(ctx.esp)
      if a and a ~= 0 then
        local ty, var = mem.read_i32(a + 0x424), mem.read_i32(a + 0xae4)
        drop_e = { actor = a, type = ty, variant = var, x = mem.read_f32(a + 0x3e4), y = mem.read_f32(a + 0x3e8), z = mem.read_f32(a + 0x3ec) }
      end
    end
    if #drop_fns == 0 then return end
    local a = mem.read_u32(ctx.esp)
    if not a or a == 0 then return end
    local ty, var = mem.read_i32(a + 0x424), mem.read_i32(a + 0xae4)
    local e = { actor = a, type = ty, variant = var, items = {}, weights = {} }
    for r = 0, 2 do e.items[r] = LOOK(ty, r, var) end
    for k = 0, 4 do e.weights[k] = mem.read_f32(W0 + 4 * k) end
    local w
    for i = 1, #drop_fns do
      local ok, r = pcall(drop_fns[i], e)
      if not ok then if log then log('[dungeon] on_drop: ' .. tostring(r)) end elseif type(r) == 'table' then w = r end
    end
    if not w then return end
    drop_saved = {}
    for k = 0, 4 do
      if w[k] and w[k] ~= e.weights[k] then
        mem.write_f32(W0 + 4 * k, w[k])
        drop_saved[k] = { old = e.weights[k], new = mem.read_f32(W0 + 4 * k) }
      end
    end
  end
  local function drop_post()
    if drop_e then
      local e = drop_e
      drop_e = nil
      e.items = {}
      for r = 0, 2 do e.items[r] = LOOK(e.type, r, e.variant) end
      e.boss = G.is_boss(e.type)
      for i = 1, #done_fns do local ok, r = pcall(done_fns[i], e) if not ok and log then log('[dungeon] on_drop_done: ' .. tostring(r)) end end
    end
    if not drop_saved then return end
    for k, v in pairs(drop_saved) do if mem.read_f32(W0 + 4 * k) == v.new then mem.write_f32(W0 + 4 * k, v.old) end end
    drop_saved = nil
  end
  function G.drop_weights() local t = {} for k = 0, 4 do t[k] = mem.read_f32(W0 + 4 * k) end return t end
  function G.drop_items(ty, var) local t = {} for r = 0, 2 do t[r] = LOOK(ty, r, var) end return t end
  -- is_boss(type) (0x431990: the boss classes, whose kills skip the fixed lists); spawn_drop(x, y, z, id [, unappraised])
  -- = retail's own drop spawn 0x44b0f3(&leader 0x56da1b8, x, y, z, id + 7, 1, 0, unappraised, 0) (5 rand draws: age, +N, …);
  -- on_drop_done(fn(e{actor, type, variant, x, y, z, items, boss})) after an enemy's roll (a place to add a drop).
  local IS_BOSS = ffi.cast(FN_I_I, 0x431990)
  local SPAWN = ffi.cast('int (__cdecl *)(int, float, float, float, int, int, float, int, int)', 0x44b0f3)
  function G.is_boss(ty) return ty ~= nil and IS_BOSS(ty) ~= 0 end
  function G.spawn_drop(x, y, z, id, unappraised)
    if not id or id <= 0 then return false end
    SPAWN(0x56da1b8, x, y, z, id + 7, 1, 0, unappraised and 1 or 0, 0)          -- the leader record itself
    return true
  end
  local RAND = ffi.cast(FN_I_V, 0x471084)
  function G.rand() return RAND() end                -- retail's own rand (the CRT stream every roll draws from)
  function G.on_drop_done(fn)
    assert(type(fn) == 'function', 'on_drop_done(fn)')
    if not drop_hooked then G.on_drop(function() end) end
    if drop_hooked then done_fns[#done_fns + 1] = fn end
    return drop_hooked
  end
  -- ── quick use (API 1.17; openrecet probes/mod-loader-s18-drops.md "Item use") ──
  -- heal_state() → {hp, sp, max_hp, max_sp, can} — can = the pause menu's own Use would be allowed now on the field:
  -- control not locked (0x438b8b0 == −1), no floor end (0x438be98), no portal prompt (0x438be9c), skill timers 0
  -- (0x56dae9c / 0x56daea4), alive.  heals(h) → HP, SP retail's food would give (0x4848c4 / 0x484948; 0 = none).
  -- use_item(h) — the bag's item h used as the menu's Use does: food 0x4849a6(h, &dHP, &dSP) (1–2 rand draws), else
  -- medicine 0x484bcb(h); off the bag (compacted, −1 at the end); the gain popped over the leader (0x44b1c0, kind 1 HP /
  -- 6 SP).  → dHP, dSP or nil.  Changes the sim.
  local HP_OF = ffi.cast(FN_I_I, 0x4848c4)
  local SP_OF = ffi.cast(FN_I_I, 0x484948)
  local EAT = ffi.cast('int (__cdecl *)(int, int *, int *)', 0x4849a6)
  local MEDS = ffi.cast(FN_I_I, 0x484bcb)
  local IS_KIND = ffi.cast('int (__cdecl *)(int, const char *)', 0x49ef78)
  local POP = ffi.cast('void (__cdecl *)(float, float, float, int, int)', 0x44b1c0)
  local outs = ffi.new('int[2]')
  local function chara() return bank(mem) + 0x2ceb0 + 0x6c * (mem.read_i32(0x438b7d8) or 0) end
  function G.heal_state()
    local c = chara()
    local t = { hp = mem.read_f32(0x56db0bc), sp = mem.read_f32(0x56db0c0),
                max_hp = (mem.read_i16(c + 0x3c) or 0) + (mem.read_i16(c + 0x3e) or 0),
                max_sp = (mem.read_i16(c + 0x40) or 0) + (mem.read_i16(c + 0x42) or 0) }
    t.can = G.here() and mem.read_i32(0x438b8b0) == -1 and (mem.read_i32(0x438be98) or 1) == 0 and (mem.read_i32(0x438be9c) or 1) == 0
            and (mem.read_i32(0x56dae9c) or 1) == 0 and (mem.read_i32(0x56daea4) or 1) == 0 and (t.hp or 0) > 0
    return t
  end
  function G.heals(h) if not h or h < 0 then return 0, 0 end return HP_OF(h), SP_OF(h) end
  function G.is_food(h) return h and h >= 0 and IS_KIND(h, 'Food') ~= 0 end
  function G.use_item(h)
    local n, at = mem.read_i32(0x5c5a98) or 0, nil
    for i = 0, n - 1 do if mem.read_i32(0x438b5ec + 4 * i) == h then at = i break end end
    if not at then return nil end
    local dhp, dsp = 0, 0
    if IS_KIND(h, 'Food') ~= 0 then
      outs[0], outs[1] = 0, 0
      local r = EAT(h, outs, outs + 1)
      if r == 1 or r == 3 then dhp = outs[0] end
      if r == 2 or r == 3 then dsp = outs[1] end
    elseif IS_KIND(h, 'Medicines') ~= 0 then MEDS(h)
    else return nil end
    for i = at, n - 2 do mem.write_i32(0x438b5ec + 4 * i, mem.read_i32(0x438b5ec + 4 * (i + 1)) or -1) end
    mem.write_i32(0x438b5ec + 4 * (n - 1), -1)
    local x, y, z = mem.read_f32(0x56da1b8 + 0x3e4), mem.read_f32(0x56da1b8 + 0x3e8), mem.read_f32(0x56da1b8 + 0x3ec)
    if dhp > 0 then POP(x, y, z, dhp, 1) end
    if dsp > 0 then POP(x, y + 0.6, z, dsp, 6) end
    return dhp, dsp
  end
  -- on_chest(fn(e)) (API 1.17) — a chest's item (0x43824b's tier pick, spawn call 0x4385ea → 0x44aef0(&leader, x, y,
  -- z, id + 7)): e = {tier (0x6a46f90, 0-based), id (retail's pick), x, y, z, candidates = {{id, w}…} (the tier's items
  -- with retail's weights: item bytes +0x44..0x46, v ≥ 10 → tier v/10 weight 11 − v%10, else tier v weight 1)}; a
  -- handler returns another id (or nil).  Not offered when retail's pick is not in that tier's list (d5's rest-floor
  -- lists use the same call).  rng_state() = the CRT seed 0x6023a0 (read, never advanced: a mod's own draw).
  local chest_fns, chest_hooked = {}, false
  local function tier_list(t1)
    local list, n = {}, mem.read_i32(0x5c80ac) or 0
    for slot = 0, n - 1 do
      local b = 0x95d37d0 + slot * 0x2cc
      if mem.read_i32(b) == 1 and (mem.read_i32(b + 4) or 0) > 0 then
        local w = 0
        for k = 0, 2 do
          local v = mem.read_i8(b + 0x44 + k) or 0
          local wt = 1
          if v >= 10 then wt = 11 - v % 10; v = math.floor(v / 10) end
          if v == t1 then w = w + wt end
        end
        if w > 0 then list[#list + 1] = { id = mem.read_i32(b + 0x34), w = w } end
      end
    end
    return list
  end
  G.chest_tier_list = tier_list
  function G.rng_state() return mem.read_u32(0x6023a0) end
  function G.on_chest(fn)
    assert(type(fn) == 'function', 'on_chest(fn)')
    if not chest_hooked then
      chest_hooked = hook and hook.callsite(0x4385ea, { pre = function(ctx)
        local id = (mem.read_i32(ctx.esp + 16) or 7) - 7
        local tier = mem.read_i32(0x6a46f90) or 0
        local list = tier_list(tier + 1)
        local inlist = false
        for _, c in ipairs(list) do if c.id == id then inlist = true break end end
        if not inlist then return end
        local e = { tier = tier, id = id, x = mem.read_f32(ctx.esp + 4), y = mem.read_f32(ctx.esp + 8), z = mem.read_f32(ctx.esp + 12), candidates = list }
        for i = 1, #chest_fns do
          local ok, r = pcall(chest_fns[i], e)
          if not ok then if log then log('[dungeon] on_chest: ' .. tostring(r)) end
          elseif type(r) == 'number' and r > 0 then mem.write_i32(ctx.esp + 16, r + 7); return end
        end
      end }) and true or false
    end
    if chest_hooked then chest_fns[#chest_fns + 1] = fn end
    return chest_hooked
  end
  -- on_leave(fn(e)) (API 1.17) — the result screen's leave (0x48f931, before its teardown call 0x48f9da and the kept-items
  -- loop): e = {kind (0x74b2f64: 1 defeat, 2 / 3 a return), keep_all (0x74b2f5c: a return keeps the whole bag), kept
  -- {handles the player picked, 0x438b71c..24}, bag {handles 0x438b5ec}}.  keep(h) runs retail's per-item keep for one
  -- more item (brought list 0x438b684 cleared or the find logged 0x460083(h, 2); the 0x10 bit off; storage 0x468d22;
  -- score 0x48f8bb) — call it from on_leave on a defeat.  Changes the sim.
  local LOGF = ffi.cast(FN_I_II, 0x460083)
  local STORE = ffi.cast(FN_I_I, 0x468d22)
  local SCORE = ffi.cast(FN_I_I, 0x48f8bb)
  local leave_fns, leave_hooked = {}, false
  function G.keep(h)
    if not h or h < 0 then return false end
    local brought = false
    for i = 0, 37 do
      local a = 0x438b684 + 4 * i
      if mem.read_i32(a) == h then mem.write_i32(a, -1); brought = true break end
    end
    h = bit.band(h, bit.bnot(0x10))
    if not brought then LOGF(h, 2) end
    STORE(h); SCORE(h)
    return true
  end
  function G.on_leave(fn)
    assert(type(fn) == 'function', 'on_leave(fn)')
    if not leave_hooked then
      leave_hooked = hook and hook.callsite(0x48f9da, { pre = function()
        local e = { kind = mem.read_i32(0x74b2f64), keep_all = (mem.read_i32(0x74b2f5c) or 0) ~= 0, kept = {}, bag = {} }
        for i = 0, 2 do local h = mem.read_i32(0x438b71c + 4 * i) if h and h ~= -1 then e.kept[#e.kept + 1] = h end end
        for i = 0, (mem.read_i32(0x5c5a98) or 0) - 1 do local h = mem.read_i32(0x438b5ec + 4 * i) if not h or h == -1 then break end e.bag[#e.bag + 1] = h end
        for i = 1, #leave_fns do local ok, r = pcall(leave_fns[i], e) if not ok and log then log('[dungeon] on_leave: ' .. tostring(r)) end end
      end }) and true or false
    end
    if leave_hooked then leave_fns[#leave_fns + 1] = fn end
    return leave_hooked
  end
  -- ── floor retry pieces (API 1.19; openrecet probes/mod-loader-s19-boss-retry.md) ──
  -- floor_end() → kind, timer: 0x438be98 (0 in play, 1 the party fell, 2 / 3 a return portal), 0x438be94 (counts to
  -- 118: the defeat voice at 60; at 118 a defeat waits for Tear's first-defeat line + Button 1; 119 opens the result
  -- screen).  hold_floor_end(t) keeps the timer at t (call it every tick: retail adds 1 a tick).
  -- snapshot() → the run state a floor starts with: bag 0x438b5ec[38], brought list 0x438b684[38], the leader's HP /
  -- SP (0x56db0bc / 0x56db0c0), the active chara's record (bank +0x2ceb0 + 0x6c·c: level, exp, stats, gear, counters).
  -- restore(s) writes it back.  reload_floor() = retail's own floor change to the same floor: 0x452f16(stage 0x438b4dc,
  -- 0, 0, floor 0x438b4cc) — fade out 17, the stage loader (layout, actors, the boss and its intro), fade in; the floor
  -- end cleared and the party's down state undone.  Change the sim.
  local LOAD = ffi.cast('int (__cdecl *)(int, int, int, int)', 0x452f16)
  local ANIM = ffi.cast('void (__cdecl *)(int, int)', 0x482a51)
  function G.floor_end() return mem.read_i32(0x438be98) or 0, mem.read_i32(0x438be94) or 0 end
  function G.hold_floor_end(t) mem.write_i32(0x438be94, t) end
  function G.snapshot()
    local c = mem.read_i32(0x438b7d8) or 0
    local s = { dungeon = G.id(), floor = G.floor(), stage = mem.read_i32(0x438b4dc), hp = mem.read_f32(0x56db0bc),
                sp = mem.read_f32(0x56db0c0), chara = c, bag = {}, brought = {} }
    for i = 0, 37 do s.bag[i] = mem.read_i32(0x438b5ec + 4 * i); s.brought[i] = mem.read_i32(0x438b684 + 4 * i) end
    s.record = mem.read_bytes(bank(mem) + 0x2ceb0 + 0x6c * c, 0x6c)
    return s
  end
  function G.restore(s)
    if not s then return false end
    for i = 0, 37 do mem.write_i32(0x438b5ec + 4 * i, s.bag[i]); mem.write_i32(0x438b684 + 4 * i, s.brought[i]) end
    if s.record and (mem.read_i32(0x438b7d8) or 0) == s.chara then mem.write_bytes(bank(mem) + 0x2ceb0 + 0x6c * s.chara, s.record) end
    mem.write_f32(0x56db0bc, s.hp); mem.write_f32(0x56db0c0, s.sp)
    return true
  end
  function G.reload_floor()
    if (mem.read_i32(0x6a49954) or 1) ~= 0 or (mem.read_i32(0x6a49964) or 1) ~= 0 then return false end   -- loader busy / a load pending
    mem.write_i32(0x438be98, 0); mem.write_i32(0x438be94, 0)
    mem.write_i32(0x56db048, 0); mem.write_i32(0x56daeb0, 0)   -- the leader's down flag + hurt timer (the floor's own fall path)
    ANIM(0x56daae8, 0)
    LOAD(mem.read_i32(0x438b4dc) or 0, 0, 0, G.floor() or 0)
    return true
  end
  -- warp(floor) (API 1.20): retail's own floor change to another floor of this dungeon (0-based), as a portal does
  -- (tests / tools: changes the run; the deepest-floor record follows retail's own rule)
  function G.warp(floor)
    if not G.here() then return false end
    if (mem.read_i32(0x6a49954) or 1) ~= 0 or (mem.read_i32(0x6a49964) or 1) ~= 0 then return false end
    mem.write_i32(0x438be98, 0); mem.write_i32(0x438be94, 0)
    LOAD(mem.read_i32(0x438b4dc) or 0, 0, 0, floor)
    return true
  end
  function G.on_drop(fn)
    assert(type(fn) == 'function', 'on_drop(fn)')
    if not drop_hooked then
      local n = 0
      for _, site in ipairs({ 0x42ea2b, 0x431337 }) do if hook and hook.callsite(site, { pre = drop_pre, post = drop_post }) then n = n + 1 end end
      drop_hooked = n > 0
      if log then log(('[dungeon] on_drop: %d call sites'):format(n)) end
    end
    if drop_hooked then drop_fns[#drop_fns + 1] = fn end
    return drop_hooked
  end
  return G
end

-- ── actors: the dungeon actor table 0x76b970 + i * 0xba4, 128 records (combat-core.md) ──
function B.actors(mem)
  local A = {}
  A.BASE, A.STRIDE, A.MAX = 0x76b970, 0xba4, 128
  function A.get(i)
    local b = A.BASE + i * A.STRIDE
    local use = mem.read_i32(b + 0x428)
    if not use or use == 0 then return nil end
    return { index = i, type = mem.read_i32(b + 0x424), state = use, x = mem.read_f32(b + 0x3f0), y = mem.read_f32(b + 0x3f4),
             z = mem.read_f32(b + 0x3f8), yaw = mem.read_f32(b + 0x420), hp = mem.read_f32(b + 0x42c),
             max_hp = mem.read_f32(b + 0x434), level = mem.read_i32(b + 0xae0), ai = mem.read_i32(b + 0xa54),
             age = mem.read_i32(b + 0x398) }
  end
  function A.list()
    local t = {}
    for i = 0, A.MAX - 1 do local a = A.get(i) if a then t[#t + 1] = a end end
    return t
  end
  return A
end

-- ── text (API 1.16): Tear's lessons (data/tuto1..3.txt, loaded once at boot by 0x475270) — openrecet
-- probes/mod-loader-s17-text-and-scenes.md.  Record (lesson 0 sell / 1 buy / 2 recommend, i) = 0x5d1fc8 + 0xe740·lesson
-- + 0x128·i: +0 id (GOTO label), +4 opcode (0 Recette speaks, 1 Tear, −1 end), +8 text[256] (<BR> rows, <C> pages),
-- +0x124 face.  i = the i-th line of the file that is not a comment.  Rows: about 26 characters, 3 rows a box; no wrap.
function B.text(mem)
  local T = {}
  local BASE, LSTRIDE, RSTRIDE = 0x5d1fc8, 0xe740, 0x128
  local orig = {}
  local function rec(lesson, i) return BASE + LSTRIDE * lesson + RSTRIDE * i end
  function T.tuto(lesson, i)
    if lesson < 0 or lesson > 2 or i < 0 or i >= 200 then return nil end
    local b = rec(lesson, i)
    return { id = mem.read_i32(b), op = mem.read_i32(b + 4), text = mem.read_cstr(b + 8, 256), face = mem.read_i32(b + 0x124) }
  end
  -- tuto_set(lesson, i, text, expect) → ok: the record's text (≤ 255 bytes), the first time only if its current text
  -- starts with `expect` (the shipped line: another edition, or the table not loaded yet → false, nothing written).
  -- text = nil puts the shipped line back.  Don't change the line on screen (0x730b270 points into the record).
  function T.tuto_set(lesson, i, text, expect)
    local r = T.tuto(lesson, i)
    if not r then return false end
    local key = lesson * 1000 + i
    if text == nil then
      if orig[key] then mem.write_bytes(rec(lesson, i) + 8, orig[key] .. '\0'); orig[key] = nil end
      return true
    end
    if not orig[key] then
      if expect and r.text:sub(1, #expect) ~= expect then return false end
      orig[key] = r.text
    end
    text = text:sub(1, 255)
    return mem.write_bytes(rec(lesson, i) + 8, text .. '\0') and true or false
  end
  function T.tuto_shown() return mem.read_u32(0x730b270) end   -- the line on screen (a pointer into a record, or a page copy)
  T.tuto_addr = function(lesson, i) return rec(lesson, i) + 8 end
  return T
end

-- ── events (API 1.16): event scripts iv/iv<g>_<s>.ivt — seen flags, the loop, retail's fast-forward ──
-- Seen = bank byte +0x2d3a0 + 60·g + s (set when a script reaches its end:, in this game), and the header copy
-- 0x56e5790 (any game on this save.dat).  Loop = bank dword 0xb0f9 (0 the first playthrough, +1 per game over / New
-- Game + / Survival), mode 0xb759 (1 NG+, 2 Survival).  fast_forward(fn): before each step of the script walk 0x46c320
-- fn(e{group, sub, seen, loop}) → true = this step runs as if Button 3 were held (retail: 80 steps a tick, voices off,
-- every command run, the seen mark set at the end) — only where retail allows it (a seen script, or Options →
-- "Unread Text Skip").  The held mask is put back after the call: nothing else sees the button.
function B.events(mem, sym, hook, log)
  local E = {}
  local log_ = log or function() end
  function E.current()
    if (mem.read_i32(0x438b1c8) or 0) == 0 then return nil end
    return { group = mem.read_i32(0x5c7a2c), sub = mem.read_i32(0x5c7a30), state = mem.read_i32(0x438b1c8) }
  end
  function E.seen(g, s) return (mem.read_u8(bank(mem) + 0x2d3a0 + 60 * g + s) or 0) ~= 0 end
  function E.seen_any(g, s) return (mem.read_u8(0x56e5790 + 60 * g + s) or 0) ~= 0 end
  function E.loop() return bd(mem, 0xb0f9) end
  function E.mode() return bd(mem, 0xb759) end
  function E.held() return mem.read_u8(0x73dddd0) or 0 end      -- the pad bits held this tick (0x20 B, 0x40 C, 0x80 D)
  local ff_fns, ff_ok, saved = {}, nil, nil
  local function pre()
    if #ff_fns == 0 or (mem.read_i32(0x438b1c8) or 0) ~= 1 then return end
    local g, s = mem.read_i32(0x5c7a2c), mem.read_i32(0x5c7a30)
    local e = { group = g, sub = s, seen = E.seen(g, s), loop = E.loop() }
    local on = false
    for i = 1, #ff_fns do
      local ok, r = pcall(ff_fns[i], e)
      if not ok then log_('[events] fast_forward handler: ' .. tostring(r)) elseif r then on = true end
    end
    if on then
      local h = mem.read_u8(0x73dddd0) or 0
      if bit.band(h, 0x40) == 0 then saved = h; mem.write_u8(0x73dddd0, bit.bor(h, 0x40)) end
    end
  end
  local function post() if saved then mem.write_u8(0x73dddd0, saved); saved = nil end end
  function E.fast_forward(fn)
    assert(type(fn) == 'function', 'fast_forward(fn)')
    if ff_ok == nil then
      local n = 0
      for _, s in ipairs(hook and hook.calls_to(0x46c320) or {}) do
        if hook.callsite(s, { pre = pre, post = post }) then n = n + 1 end
      end
      ff_ok = n > 0
      log_(('[events] fast_forward: %d call site(s) of the script walk 0x46c320'):format(n))
    end
    if ff_ok then ff_fns[#ff_fns + 1] = fn end
    return ff_ok
  end
  return E
end

-- ── sprites (API 1.20): a custom character drawn in place of a retail one ──────────────────────────────────────
-- Retail's character sprites (openrecet scene1-char-sprite-render.md; leaf 0x45a56f, anim tick 0x482a71): 68 char
-- ids, each with a descriptor (0x438ce88 + 0x5058·c: name[32], idx path[32], +0x40 texture w / h (the load size: retail
-- reads the file into a w·h·8 buffer — never shrink it; a replacement's size goes through mod.assets.replace),
-- +0x48 frame w, +0x4c frame h, +0x50 scale ×100, +0x54 y origin, +0x58 LUT: 20 anims × 0x100 dwords, a frame = 6
-- dwords {form for facing banks 0..4, duration in ticks}, 0x3ff×6 = HALT (hold), −1 in dword 0 = the end), a
-- formdata block (the blob's malloc'd pointer at 0x438abe0: BE u32 offset at +4·c; from it u16 BE tables: +0x400 + 2f cell count of
-- form f, +0x600 + 2f its first atlas cell, +0x800 + 2i the atlas cell's place in the frame (row-major, frame w / 32
-- per row, rows down from y origin)), and a texture slot 0x73a9b18 + 16·c ({tex, w, h, group}) loaded from
-- bmp/chr/chrNN.bmp (an atlas of 32×32 cells, row-major).  Only the leaf reads frame w / scale / y origin and the
-- forms (render); the tick reads the durations (sim): an overlay keeps every duration and marker of the char's own
-- LUT, so the sim runs exactly as retail's — only what each frame shows changes.
local SPR = { DESC = 0x438ce88, DSTRIDE = 0x5058, LUT = 0x58, FORMDATA_PTR = 0x438abe0, SLOTS = 0x73a9b18, N = 68 }
local spr_state = {}     -- char → {desc = backup bytes, base = old BE offset bytes, buf = our block (kept alive), def}
local spr_pending, spr_hooked = {}, false   -- overlays asked for before retail parsed the descriptors (boot: 0x475270)
function B.sprites(mem, sym, hook, log, cfg_get, cfg_set, extras)
  local S = { N = SPR.N }
  local assets = extras and extras.assets
  local function desc(c) return SPR.DESC + SPR.DSTRIDE * c end
  local function fdata() return mem.read_u32(SPR.FORMDATA_PTR) or 0 end
  local function lut_row(c, a, f) return desc(c) + SPR.LUT + 4 * (0x100 * a + 6 * f) end
  -- the char's animations as retail has them now: {[a] = {{forms = {5}, dur}, …, halt = true?}} (a 0-based)
  function S.anims(c)
    local t = {}
    for a = 0, 19 do
      local fr = {}
      for f = 0, 41 do
        local r = lut_row(c, a, f)
        local f0 = mem.read_i32(r)
        if f0 == nil or f0 == -1 then break end
        if f0 == 0x3ff then fr.halt = true; break end
        fr[#fr + 1] = { forms = { f0, mem.read_i32(r + 4), mem.read_i32(r + 8), mem.read_i32(r + 12), mem.read_i32(r + 16) },
                        dur = mem.read_i32(r + 20) }
      end
      if #fr == 0 and not fr.halt then break end
      t[a] = fr
    end
    return t
  end
  function S.info(c)
    local d = desc(c)
    return { name = mem.read_cstr(d, 32), idx = mem.read_cstr(d + 0x20, 32), tex_w = mem.read_i32(d + 0x40),
             tex_h = mem.read_i32(d + 0x44), frame_w = mem.read_i32(d + 0x48), frame_h = mem.read_i32(d + 0x4c),
             scale = mem.read_i32(d + 0x50), y_origin = mem.read_i32(d + 0x54), sheet = ('bmp/chr/chr%02d.bmp'):format(c),
             overlaid = spr_state[c] ~= nil, anims = S.anims(c), slot = SPR.SLOTS + 16 * c,
             loaded = (mem.read_u32(SPR.SLOTS + 16 * c) or 0) ~= 0 }
  end
  -- load(path) → def: a sprite description file (a Lua table literal, no code: see MOD-FORMAT "sprites")
  function S.load(path)
    local f = io.open(path, 'rb')
    if not f then return nil, 'cannot open ' .. path end
    local text = f:read('*a'); f:close()
    local fn, err = loadstring('return ' .. text, '=' .. path)
    if not fn then return nil, err end
    setfenv(fn, {})
    local ok, def = pcall(fn)
    if not ok or type(def) ~= 'table' then return nil, ok and 'not a table' or def end
    def.dir = def.dir or path:match('^(.*[\\/])') or ''
    return def
  end
  local function be16(buf, o, v) buf[o] = bit.band(bit.rshift(v, 8), 255); buf[o + 1] = bit.band(v, 255) end
  -- overlay(c, def [, map]) → true | nil, err.  def = {atlas (file), atlas_w, atlas_h, frame_w, frame_h, scale,
  -- y_origin, forms = {{n, start}…} (form f = forms[f + 1]), cells = {place…} (atlas cell i = cells[i + 1]),
  -- anims = {name = {frames = {form | {5 forms}…}}…}}; map = {[retail anim a] = def anim name} (default def.map).
  -- Each of the char's frames shows the def frame at the same fraction of its animation (retail's durations kept).
  -- Mods init during boot's loading screen, before retail's tables loader 0x475270 parses the .idx descriptors (which
  -- would overwrite ours): an overlay asked for then waits for that loader's return.
  function S.ready() return (mem.read_u8(desc(0)) or 0) ~= 0 and fdata() ~= 0 end
  function S.overlay(c, def, map)
    if c < 0 or c >= SPR.N then return nil, 'bad char' end
    if not S.ready() then
      spr_pending[c] = { def, map }
      if not spr_hooked and hook then
        spr_hooked = hook.typed(0x475270, 'void __cdecl (void)', { post = function()
          for pc, p in pairs(spr_pending) do
            spr_pending[pc] = nil
            local ok, err = S.overlay(pc, p[1], p[2])
            if not ok then log('[sprites] overlay ' .. pc .. ': ' .. tostring(err)) end
          end
        end }) and true or false
      end
      return true, 'pending'
    end
    map = map or def.map or {}
    if #def.cells + 0x400 > 0x7fff or #def.forms > 256 then return nil, 'too many cells / forms' end
    local d = desc(c)
    local st = spr_state[c]
    if not st then
      if fdata() == 0 then return nil, 'formdata not loaded yet' end
      st = { desc = mem.read_bytes(d, SPR.DSTRIDE), base = mem.read_bytes(fdata() + 4 * c, 4) }
      if not st.desc or not st.base then return nil, 'descriptor not readable' end
    else   -- re-overlay: start from retail's LUT again
      mem.write_bytes(d, st.desc)
    end
    local orig = S.anims(c)
    -- the formdata block
    local size = 0x800 + 2 * #def.cells
    local buf = ffi.new('uint8_t[?]', size)
    for f, e in ipairs(def.forms) do be16(buf, 0x400 + 2 * (f - 1), e[1]); be16(buf, 0x600 + 2 * (f - 1), e[2]) end
    for i, p in ipairs(def.cells) do be16(buf, 0x800 + 2 * (i - 1), p) end
    -- the LUT: forms swapped, durations / markers untouched
    local nf = #def.forms
    for a, fr in pairs(orig) do
      local mine = def.anims[map[a] or ''] or (def.anims.default)
      local seq = mine and mine.frames
      if seq and #seq > 0 then
        local total, acc = 0, 0
        for _, e in ipairs(fr) do total = total + math.max(e.dur, 1) end
        for k, e in ipairs(fr) do
          local t = total > 0 and acc / total or 0
          acc = acc + math.max(e.dur, 1)
          local pick = seq[math.min(#seq, math.floor(t * #seq + 1e-6) + 1)]
          if mine.hold and k == #fr then pick = seq[#seq] end
          local forms = type(pick) == 'table' and pick or { pick, pick, pick, pick, pick }
          local r = lut_row(c, a, k - 1)
          for b = 0, 4 do
            local fm = forms[b + 1] or forms[1]
            if fm < 0 or fm >= nf then fm = forms[1] end
            mem.write_i32(r + 4 * b, fm)
          end
        end
      end
    end
    -- extra animations (1.24): def.extra = {[a] = {anim = def anim name, dur = ticks | {per frame}, loop}} written
    -- whole into LUT row a (0..19; a row the char's own code never plays, or one it plays that retail left empty):
    -- the def's frames with their own durations, then HALT (hold the last frame) or −1 (loop).  The anim tick 0x482a71
    -- reads the row like any other, so 0x482a51(anim rec, a) plays it.
    for a, ex in pairs(def.extra or {}) do
      local an = def.anims[ex.anim or '']
      if type(a) == 'number' and a >= 0 and a <= 19 and an and #an.frames > 0 then
        local n = math.min(#an.frames, 41)
        for k = 1, n do
          local pick = an.frames[k]
          local forms = type(pick) == 'table' and pick or { pick, pick, pick, pick, pick }
          local r = lut_row(c, a, k - 1)
          for b = 0, 4 do
            local fm = forms[b + 1] or forms[1]
            if fm < 0 or fm >= nf then fm = forms[1] end
            mem.write_i32(r + 4 * b, fm)
          end
          mem.write_i32(r + 20, math.max(1, type(ex.dur) == 'table' and (ex.dur[k] or ex.dur[#ex.dur]) or ex.dur or 4))
        end
        mem.write_i32(lut_row(c, a, n), ex.loop and -1 or 0x3ff)
      end
    end
    mem.write_i32(d + 0x48, def.frame_w); mem.write_i32(d + 0x4c, def.frame_h or def.frame_w)
    mem.write_i32(d + 0x50, def.scale or 100); mem.write_i32(d + 0x54, def.y_origin)
    local off = (tonumber(ffi.cast('uint32_t', buf)) - fdata()) % 4294967296
    mem.write_bytes(fdata() + 4 * c, string.char(bit.band(bit.rshift(off, 24), 255), bit.band(bit.rshift(off, 16), 255),
                                                       bit.band(bit.rshift(off, 8), 255), bit.band(off, 255)))
    st.buf, st.def = buf, def
    spr_state[c] = st
    local sheet = ('bmp/chr/chr%02d.bmp'):format(c)
    if assets then
      local atlas = def.atlas:match('^%a:') and def.atlas or (def.dir or '') .. def.atlas
      local ok, err = assets.replace(sheet, atlas, def.atlas_w, def.atlas_h)
      if not ok then log('[sprites] ' .. sheet .. ': ' .. tostring(err)) end
      if (mem.read_u32(SPR.SLOTS + 16 * c) or 0) ~= 0 then assets.reload(sheet) end
    end
    return true
  end
  -- restore(c): retail's descriptor, formdata offset and sheet back (the sheet reloads if resident)
  function S.restore(c)
    spr_pending[c] = nil
    local st = spr_state[c]
    if not st then return false end
    mem.write_bytes(desc(c), st.desc)
    mem.write_bytes(fdata() + 4 * c, st.base)
    spr_state[c] = nil
    local sheet = ('bmp/chr/chr%02d.bmp'):format(c)
    if assets then
      assets.replace(sheet, nil)
      if (mem.read_u32(SPR.SLOTS + 16 * c) or 0) ~= 0 then assets.reload(sheet) end
    end
    return true
  end
  function S.overlaid(c) return spr_state[c] and spr_state[c].def or nil end
  function S.list() local t = {} for c in pairs(spr_state) do t[#t + 1] = c end table.sort(t) return t end
  -- pack(frames, anims, opts) → def | nil, err: RGBA frames → an atlas TGA (written to opts.atlas, an absolute path) +
  -- the def overlay() takes.  frames[i] = {w, h, px (RGBA bytes, top-down: a Lua string or a uint8_t pointer), ax, ay
  -- (the foot point in the picture)}; anims = {name = {frames = {i | {5 indices for the facing banks}…}, hold}} with
  -- 1-based frame indices; opts = {atlas, scale (×100, default 100), atlas_w (default 512), map, flip (true = mirror
  -- the frames: retail's sheets face LEFT in the side banks — the leaf 0x45a56f mirrors facings 0..4 — so frames
  -- drawn facing right need it; checked on Louie / Charme 2026-12-07), extra (1.24: {[retail anim row] = {anim, dur,
  -- loop}}: whole animations with their own timing in free LUT rows, see overlay)}.  Identical frames share a form; empty cells are
  -- left out.
  function S.pack(frames, anims, opts)
    opts = opts or {}
    local up, down, half = 1, 1, 1
    for _, f in ipairs(frames) do
      up = math.max(up, f.ay); down = math.max(down, f.h - f.ay)
      half = math.max(half, f.ax, f.w - f.ax)
    end
    local function c32(v) return math.ceil(v / 32) * 32 end
    local fw = c32(2 * half)
    local yo = c32(up) - 0                    -- the frame's top above the feet
    local fh = c32(yo + down)
    local cpr = fw / 32
    local AW = opts.atlas_w or 512
    local acols = AW / 32
    local cells, forms, form_of, cellbytes = {}, {}, {}, {}
    local canvas = ffi.new('uint8_t[?]', fw * fh * 4)
    for i, f in ipairs(frames) do
      ffi.fill(canvas, fw * fh * 4, 0)
      local src = type(f.px) == 'string' and ffi.cast('const uint8_t *', f.px) or f.px
      local ox, oy = fw / 2 - f.ax, yo - f.ay
      if opts.flip then ox = fw / 2 - (f.w - f.ax) end
      for y = 0, f.h - 1 do
        local cy = oy + y
        if cy >= 0 and cy < fh then
          for x = 0, f.w - 1 do
            local sx = opts.flip and (f.w - 1 - x) or x
            local cx = ox + x
            local so = 4 * (y * f.w + sx)
            if cx >= 0 and cx < fw and src[so + 3] > 0 then
              local co = 4 * (cy * fw + cx)
              canvas[co], canvas[co + 1], canvas[co + 2], canvas[co + 3] = src[so], src[so + 1], src[so + 2], src[so + 3]
            end
          end
        end
      end
      -- cut into cells
      local key, list = {}, {}
      for p = 0, cpr * (fh / 32) - 1 do
        local col, row = p % cpr, math.floor(p / cpr)
        local any = false
        local parts = {}
        for y = 0, 31 do
          local o = 4 * ((row * 32 + y) * fw + col * 32)
          parts[y + 1] = ffi.string(canvas + o, 128)
          if not any then
            for x = 0, 31 do if canvas[o + 4 * x + 3] ~= 0 then any = true break end end
          end
        end
        if any then
          local b = table.concat(parts)
          list[#list + 1] = { p, b }
          key[#key + 1] = p .. ':' .. b
        end
      end
      local k = table.concat(key, '|')
      local hit
      for fi, fk in pairs(form_of) do if fk == k then hit = fi break end end
      if hit then forms[i] = forms[hit]
      else
        local start = #cells
        for _, e in ipairs(list) do cells[#cells + 1] = e[1]; cellbytes[#cellbytes + 1] = e[2] end
        forms[i] = { #list, start, uid = i }
        form_of[i] = k
      end
    end
    -- forms in first-use order → 0-based form ids
    local fid, flist = {}, {}
    for i = 1, #frames do
      local e = forms[i]
      if not fid[e] then flist[#flist + 1] = { e[1], e[2] }; fid[e] = #flist - 1 end
    end
    if #flist > 256 then return nil, 'more than 256 distinct frames' end
    local rows = math.ceil(#cells / acols) * 32
    local AH = 32
    while AH < rows do AH = AH * 2 end
    if AH > 2048 then return nil, ('%d cells do not fit a %d-wide atlas'):format(#cells, AW) end
    -- the atlas: 32-bit TGA, top-left origin
    local f, err = io.open(opts.atlas, 'wb')
    if not f then return nil, 'cannot write ' .. tostring(opts.atlas) end
    f:write(string.char(0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, AW % 256, math.floor(AW / 256), AH % 256, math.floor(AH / 256), 32, 0x28))
    local img = ffi.new('uint8_t[?]', AW * AH * 4)
    for i, b in ipairs(cellbytes) do
      local a = i - 1
      local ax, ay = (a % acols) * 32, math.floor(a / acols) * 32
      local sp = ffi.cast('const uint8_t *', b)
      for y = 0, 31 do
        local d = 4 * ((ay + y) * AW + ax)
        for x = 0, 31 do   -- RGBA → BGRA
          local so = 4 * (32 * y + x)
          img[d + 4 * x], img[d + 4 * x + 1], img[d + 4 * x + 2], img[d + 4 * x + 3] = sp[so + 2], sp[so + 1], sp[so], sp[so + 3]
        end
      end
    end
    f:write(ffi.string(img, AW * AH * 4))
    f:close()
    local A = {}
    for name, an in pairs(anims) do
      local seq = {}
      for j, v in ipairs(an.frames) do
        if type(v) == 'table' then
          local t = {}
          for b = 1, 5 do t[b] = fid[forms[v[b] or v[1]]] end
          seq[j] = t
        else seq[j] = fid[forms[v]] end
      end
      A[name] = { frames = seq, hold = an.hold }
    end
    return { atlas = opts.atlas, atlas_w = AW, atlas_h = AH, frame_w = fw, frame_h = fh, y_origin = yo,
             scale = opts.scale or 100, forms = flist, cells = cells, anims = A, map = opts.map, extra = opts.extra }
  end
  -- save(def, path): the def as a sprite file (S.load reads it back)
  function S.save(def, path)
    local function ser(v, ind)
      if type(v) == 'table' then
        local out, n = {}, #v
        for i = 1, n do out[#out + 1] = ser(v[i], ind) end
        for k, x in pairs(v) do
          if not (type(k) == 'number' and k >= 1 and k <= n and k % 1 == 0) then
            local kk = type(k) == 'string' and k:match('^[%a_][%w_]*$') and k or ('[' .. ser(k) .. ']')
            out[#out + 1] = kk .. '=' .. ser(x, ind)
          end
        end
        return '{' .. table.concat(out, ',') .. '}'
      elseif type(v) == 'string' then return ('%q'):format(v)
      else return tostring(v) end
    end
    local f = io.open(path, 'wb')
    if not f then return false end
    f:write(ser(def)); f:close()
    return true
  end
  -- the char id retail draws an adventurer with in dungeons (0x474a9a's switch)
  S.ADVENTURER_CHR = { [0] = 3, 27, 28, 30, 40, 31, 41, 42 }
  return S
end

-- ── adventurers (API 1.20): variants — a new adventurer played through one of retail's eight slots ─────────────
-- The save has eight adventurer records (bank +0x2ceb0 + 0x6c·id), so a new character can't get a ninth: a variant
-- lives ON a base slot (its combat code / skills), with its own name, list title, profile, fee, portrait, stat
-- curve, field sprite and its own record (level, EXP, gear) kept in mod.store.  In the Adventurers' Guild list
-- (0x45c051; Left / Right are unused there) Left / Right on the base's row cycles base → variants.  While a variant
-- is chosen its overlay is live (guild, the trip, its result screen); it comes off when the party leaves the guild
-- without departing or the trip is over.  Retail's save write 0x4905a8 always sees the base's own record: saves stay
-- vanilla.  Addresses: openrecet adventurers-guild-RE.md, tables_chara.h (stats 0x73ae058 + 0x40·id), the list
-- strings 0x5c65d4 / profile 0x5c6550 + 16·id, records 0x5cc680 + 128·id (name, +0x28 fee, +0x2c fee per level),
-- portraits 0x73da0a0 + 16·id (st_*.tga slots).
local ADV = { NAMES = 0x5c65d4, PROFILE = 0x5c6550, REC = 0x5cc680, STATS = 0x73ae058, PORTRAIT = 0x73da0a0,
              LIST_ON = 0x6a49b5c, ROW = 0x5c5a9c, IDS = 0x7477e70, EDGE = 0x73dddd4, MODE = 0x438b1c0,
              STAGE = 0x438b4dc, COMMIT = 0x6a49b44, HIRED = 0x438b7d8, L = 0x20000, R = 0x10000 }
local MV_, moves_install   -- movesets (API 1.23): tables + hooks shared by every B.adventurers call
local adv = { list = {}, by_id = {}, sel = {}, applied = nil, keep = {}, names = {}, installed = false,
              departing = false, trip = false, ports = {}, port_wait = {}, port_said = {}, fns = {} }
function B.adventurers(mem, sym, hook, log, cfg_get, cfg_set, extras)
  local A = {}
  local SP = B.sprites(mem, sym, hook, log, cfg_get, cfg_set, extras)
  local store = extras and extras.store and extras.store.view and extras.store.view('rml.adventurers')
  local assets = extras and extras.assets
  local SE = ffi.cast(FN_I_I, 0x499519)
  local function rec_addr(id) return bank(mem) + 0x2ceb0 + 0x6c * id end
  local function cstr(s) local b = ffi.new('char[?]', #s + 1, s) adv.keep[#adv.keep + 1] = b return tonumber(ffi.cast('uint32_t', b)) end
  local function hex(s) return (s:gsub('.', function(c) return ('%02x'):format(c:byte()) end)) end
  local function unhex(h) return (h:gsub('..', function(x) return string.char(tonumber(x, 16)) end)) end
  local function fire(ev, ...) for _, f in ipairs(adv.fns[ev] or {}) do pcall(f, ...) end end

  -- ── movesets (API 1.23; openrecet probes/mod-loader-s21-adventurer-movesets.md) ──────────────────────────────
  -- Two ids drive a party member: chara 0x438b7d8 (record, stats, SP costs, skills, voices, guard) and chr
  -- 0x56da1cc (the sprite char AND the action-code key of the per-tick dispatch 0x48cdcc).  chr is written per floor
  -- load from chara by two switches (0x436f97, sheet load 0x474a9a), so:
  --   moveset = donor base → while the variant is applied the base's two switch arms give the donor's chr (imm32 of
  --     `mov [0x56da1cc], imm` and imm8 of `push imm` — Louie's arm has no imm: a jmp to the donor's arm), the
  --     sprite goes on the donor's chr, the donor's SP-cost row (0x5ce520 + 20·chara) and skill-level row (0x5c5060
  --     + 24·chara) are copied over the base's (def.sp_costs / def.skill_levels override them);
  --   moves = {attack | follow | skill1..skill5 = fn(m)} → that state's retail function (per chr, table MV.FN) runs
  --     the Lua script instead (fn(m) once per tick; m = the move context below; m.retail() = run retail's tick);
  --   hits = {[kind] = rule} | fn(kind) → rule: the party's hit-record spawns 0x44376a are re-parameterised (rule =
  --     {kind (spawn this kind instead), power, power_mul, reach, speed (velocity ×), crit, particle = {kind, scale, n
  --     [, dx, dy, dz]}, se, fan = {n, spread (rad)}: n records, the extras turned ±spread, ±2·spread …}).
  -- Hit records: table 0x69324b0 + 0x124·i (512): owner +0x10, velocity +0x68..70, reach +0xa8, power +0xb4, crit
  -- +0xb8, seq +0x11c (from the counter 0x6a46fb8, one per spawn).
  local MV = MV_ or {
    STATES = { attack = 2, follow = 3, skill1 = 4, skill2 = 5, skill3 = 6, skill4 = 7, skill5 = 8 },
    FN = { [3] = { [2] = 0x49831c, [4] = 0x496fca, [5] = 0x496f12 },
           [27] = { [2] = 0x4977df, [4] = 0x494f87, [5] = 0x49511d, [6] = 0x49508c },
           [28] = { [2] = 0x497e3a, [4] = 0x495a32, [5] = 0x495c3c, [6] = 0x495d8f, [7] = 0x495f3b, [8] = 0x49630d },
           [30] = { [2] = 0x49791f, [4] = 0x4964bf, [5] = 0x4965af, [6] = 0x49671f, [7] = 0x4967c1 },
           [31] = { [2] = 0x497c83, [4] = 0x496a63, [5] = 0x496c68, [6] = 0x496d6f, [7] = 0x496e50 },
           [40] = { [2] = 0x494ca4, [3] = 0x494dc5, [4] = 0x495305, [5] = 0x495524, [6] = 0x49594e, [7] = 0x495601 },
           [41] = { [2] = 0x4984bf, [4] = 0x49708e, [5] = 0x49733d, [6] = 0x497408 },
           [42] = { [2] = 0x4986ee, [4] = 0x49755c, [5] = 0x496f12 } },
    CHR_IMM = { [1] = 0x437313, [2] = 0x437324, [3] = 0x437334, [4] = 0x437345, [5] = 0x437356 },
    SHEET_IMM = { [1] = 0x474b9d, [2] = 0x474ba6, [3] = 0x474bae, [4] = 0x474bb7, [5] = 0x474bc0 },
    CHR_ARM = { [1] = 0x43730d, [2] = 0x43731e, [3] = 0x43732e, [4] = 0x43733f, [5] = 0x437350 },
    SHEET_ARM = { [1] = 0x474b9c, [2] = 0x474ba5, [3] = 0x474bad, [4] = 0x474bb6, [5] = 0x474bbf },
    LOUIE_CHR = 0x437300, LOUIE_SHEET = 0x474b93, SP_ROW = 0x5ce520, SKILL_ROW = 0x5c5060,
    P = 0x56da1b8, CHR = 0x56da1cc, REC = 0x69324b0, RSIZE = 0x124, NREC = 512, SEQ = 0x6a46fb8, HITSTOP = 0x438bed8,
    hooked = {}, spawn_hooked = false,
  }
  MV_ = MV
  local P = MV.P
  -- the party struct (0x56da1b8): pos +32/36/40, velocity +2308/2312/2316 (+2344 its ticks), anim rec +2352, input
  -- ptr +3624 (word +0 held, +4 pressed: A 0x10, B 0x20, skill keys 0x3e00), state +3728, tick +3732, facing +3748
  -- (rad), crit +3756, invulnerability +3900, +3648 / +3644 = retail's per-move flag / charge counter
  local PO = { X = 32, Y = 36, Z = 40, VX = 2308, VY = 2312, VZ = 2316, VT = 2344, ANIM = 2352, INPUT = 3624,
               ACT = 3728, ACTT = 3732, FACE = 3748, CRIT = 3756, INV = 3900 }
  local F_ANIM = ffi.cast('void (__cdecl *)(int, int)', 0x482a51)
  local F_SPAWN = ffi.cast('int (__cdecl *)(int, int, int)', 0x44376a)
  local F_PART = ffi.cast('int (__cdecl *)(int, float, float, float, int, float, int)', 0x447f4f)
  local F_RAND = ffi.cast('float (__cdecl *)(void)', 0x471089)
  local F_SKILL_KEY = ffi.cast('void (__cdecl *)(int)', 0x489d52)
  local F_SKILL_B = ffi.cast('void (__cdecl *)(int)', 0x489c79)
  local F_VOICE = ffi.cast('int (__cdecl *)(const char *)', 0x49933c)
  local function records_since(s0, owner)
    local s1 = mem.read_i32(MV.SEQ) or s0
    local out = {}
    if s1 <= s0 then return out end
    for i = 0, MV.NREC - 1 do
      local a = MV.REC + MV.RSIZE * i
      local s = mem.read_i32(a + 0x11c)
      if s and s >= s0 and s < s1 and mem.read_u32(a + 0x10) == owner then out[#out + 1] = a end
    end
    return out
  end
  local function shape(recs, o)
    for _, a in ipairs(recs) do
      if o.power then mem.write_f32(a + 0xb4, o.power) end
      if o.power_mul then mem.write_f32(a + 0xb4, (mem.read_f32(a + 0xb4) or 1) * o.power_mul) end
      if o.reach then mem.write_f32(a + 0xa8, o.reach) end
      if o.speed then for k = 0, 2 do mem.write_f32(a + 0x68 + 4 * k, (mem.read_f32(a + 0x68 + 4 * k) or 0) * o.speed) end end
      if o.vx or o.vy or o.vz then
        if o.vx then mem.write_f32(a + 0x68, o.vx) end
        if o.vy then mem.write_f32(a + 0x6c, o.vy) end
        if o.vz then mem.write_f32(a + 0x70, o.vz) end
      end
      if o.crit ~= nil then mem.write_i32(a + 0xb8, o.crit and 1 or 0) end
    end
  end
  local function particle(kind, dx, dy, dz, scale, n)
    F_PART(0, (mem.read_f32(P + PO.X) or 0) + (dx or 0), (mem.read_f32(P + PO.Y) or 0) + (dy or 0),
           (mem.read_f32(P + PO.Z) or 0) + (dz or 0), kind, scale or 1, n or 1)
  end
  local vstr = {}
  -- the move context: one table, refreshed per call
  local m = { A = 0x10, B = 0x20, SKILLS = 0x3e00, p = P }
  -- anim(n | name): a retail anim row, or (1.24) one of the sprite's extra animations by its def name
  local function anim_index(v, n)
    if type(n) ~= 'string' then return n end
    local sp = v and v.sprite
    if not sp or not sp.extra then return nil end
    if not sp.extra_index then
      sp.extra_index = {}
      for a, ex in pairs(sp.extra) do if ex.anim and sp.extra_index[ex.anim] == nil then sp.extra_index[ex.anim] = a end end
    end
    return sp.extra_index[n]
  end
  function m.anim(n, restart)
    local a = anim_index(m.v, n)
    if not a then return false end
    if restart then mem.write_i32(P + PO.ANIM + 20, -1) end
    F_ANIM(P + PO.ANIM, a)
    return true
  end
  function m.charge() return mem.read_i32(P + 3644) or 0 end      -- retail's per-move charge counter / flag
  function m.flag() return mem.read_i32(P + 3648) or 0 end
  -- records(kind) → the party's live hit records of that kind {addr…} (+0x98 timer, +0x5c pos, +0x68 velocity)
  function m.records(kind)
    local out = {}
    for i = 0, MV.NREC - 1 do
      local a = MV.REC + MV.RSIZE * i
      if mem.read_i32(a) == kind and mem.read_u32(a + 0x10) == P then out[#out + 1] = a end
    end
    return out
  end
  function m.se(id) SE(id) end
  function m.voice(path) if not vstr[path] then vstr[path] = ffi.new('char[?]', #path + 1, path) end F_VOICE(vstr[path]) end
  function m.held(mask) local ip = mem.read_u32(P + PO.INPUT) return ip and ip ~= 0 and bit.band(mem.read_u16(ip) or 0, mask or 0x10) ~= 0 end
  function m.pressed(mask) local ip = mem.read_u32(P + PO.INPUT) return ip and ip ~= 0 and bit.band(mem.read_u16(ip + 4) or 0, mask or 0x10) ~= 0 end
  function m.connected() return bit.band(mem.read_u32(P) or 0, 2) ~= 0 end
  function m.crit_roll()       -- retail's: rand < the stat row's crit rate (chara's row: the variant's stats)
    local chara = mem.read_i32(ADV.HIRED) or 0
    if F_RAND() < (mem.read_f32(ADV.STATS + 0x40 * chara + 0x24) or 0) then mem.write_i32(P + PO.CRIT, 1) return true end
    return false
  end
  function m.crit() return (mem.read_i32(P + PO.CRIT) or 0) ~= 0 end
  function m.crit_flash()      -- retail's crit beat: invulnerable ≥ 8, hit-stop 30, SE 342, the flash particle 44
    m.inv(8); m.hitstop(30); SE(342); particle(44, 0, 1.5, 0, 1.0, 1)
  end
  function m.inv(n) if (mem.read_i32(P + PO.INV) or 0) < n then mem.write_i32(P + PO.INV, n) end end
  function m.hitstop(n) mem.write_i32(MV.HITSTOP, n) end
  function m.face() return mem.read_f32(P + PO.FACE) or 0 end
  function m.pos() return mem.read_f32(P + PO.X), mem.read_f32(P + PO.Y), mem.read_f32(P + PO.Z) end
  function m.push(speed, ticks)  -- velocity along the facing (retail's dash: sin / cos of +3748, +2344 = 20)
    local f = m.face()
    mem.write_f32(P + PO.VX, math.sin(f) * speed); mem.write_f32(P + PO.VZ, math.cos(f) * speed)
    mem.write_i32(P + PO.VT, ticks or 20)
  end
  function m.vy(v) mem.write_f32(P + PO.VY, v) end
  function m.particle(kind, dx, dy, dz, scale, n) particle(kind, dx, dy, dz, scale, n) end
  function m.ahead(d)          -- a point d units in front: dx, dz
    local f = m.face() return math.sin(f) * d, math.cos(f) * d
  end
  -- hit(kind, o) → records: retail's spawner (preamble: owner, crit, seq; per-kind body), then o's fields
  function m.hit(kind, o)
    local s0 = mem.read_i32(MV.SEQ) or 0
    m.in_hit = true
    F_SPAWN(P, kind, -1)
    m.in_hit = false
    local recs = records_since(s0, P)
    if o then shape(recs, o) end
    return recs
  end
  -- rotate(recs, a): the records' velocity turned by a radians about the vertical axis (a fan of projectiles)
  local function rotate(recs, a)
    local c, sn = math.cos(a), math.sin(a)
    for _, r in ipairs(recs) do
      local vx, vz = mem.read_f32(r + 0x68) or 0, mem.read_f32(r + 0x70) or 0
      mem.write_f32(r + 0x68, vx * c + vz * sn); mem.write_f32(r + 0x70, vz * c - vx * sn)
    end
  end
  m.rotate = rotate
  -- fan(kind, n, spread, o) → records: n spawns of kind, turned (i − (n − 1) / 2)·spread radians each
  function m.fan(kind, n, spread, o)
    local all = {}
    for i = 0, n - 1 do
      local recs = m.hit(kind, o)
      rotate(recs, (i - (n - 1) / 2) * spread)
      for _, r in ipairs(recs) do all[#all + 1] = r end
    end
    return all
  end
  function m.skill_keys()      -- retail's chain after a connected hit: a skill key or B starts that skill
    local ip = mem.read_u32(P + PO.INPUT)
    local e = ip and ip ~= 0 and mem.read_u16(ip + 4) or 0
    if bit.band(e, 0x3e00) ~= 0 then F_SKILL_KEY(P) return true end
    if bit.band(e, 0x20) ~= 0 then F_SKILL_B(P) return true end
    return false
  end
  function m.done() mem.write_i32(P + PO.ACTT, 0); mem.write_i32(P + PO.ACT, 0) end
  function m.restart() mem.write_i32(P + PO.ACTT, 0); m.t = 0 end
  function m.retail()          -- retail's own tick for this state (the hook is busy: goes straight to the original)
    mem.write_i32(P + PO.ACTT, m.t - 1)
    ffi.cast('void (__cdecl *)(int)', m.va)(P)
  end
  local scratch = {}
  local STATE_NAME = {}
  for k, st in pairs(MV.STATES) do STATE_NAME[st] = k end
  -- anims (1.24): the pose a retail move shows.  Retail's code keeps asking for its own anim (0x482a51 compares the
  -- rec's +20); the rec's +0 is the row the tick / the leaf read — after the state function ran, +0 gets the variant's
  -- row while +20 keeps retail's, so retail's next set is still a no-op and its own next anim resets both.
  local function anims_apply(ap, s, t)
    local A = ap.v.anims
    local req, shown = mem.read_i32(P + PO.ANIM + 20), mem.read_i32(P + PO.ANIM)
    if not req or req ~= shown then return end
    local name = STATE_NAME[s]
    local want
    if type(A) == 'function' then
      m.v, m.t, m.state = ap.v, t, s
      local ok, r = pcall(A, name, req, m)
      if not ok then log('[adventurers] anims: ' .. tostring(r)); ap.v.anims = nil return end
      want = r
    else
      want = A[name] and A[name][req]
    end
    local a = want ~= nil and anim_index(ap.v, want) or nil
    if a and a ~= req then mem.write_i32(P + PO.ANIM, a) end
  end
  moves_install = function(def)
    local chr = SP.ADVENTURER_CHR[def.moveset or def.base]
    for st, va in pairs(MV.FN[chr] or {}) do
      if not MV.hooked[va] and (def.moves or def.anims) then
        MV.hooked[va] = true
        hook.typed(va, 'void __cdecl (int)', { post = function(ctx)
          local ap = adv.applied
          local e = ctx.rml_anim
          if e and ap and ap.v.anims and ctx.args[1] == P then anims_apply(ap, e[1], e[2]) end
        end, pre = function(ctx)
          local ap = adv.applied
          if ap and ap.v.anims and ctx.args[1] == P then
            ctx.rml_anim = { mem.read_i32(P + PO.ACT), (mem.read_i32(P + PO.ACTT) or 0) + 1 }
          end
          local mv = ap and ap.v.moves
          if not mv or ctx.args[1] ~= P then return end
          local s = mem.read_i32(P + PO.ACT)
          local c = mem.read_i32(MV.CHR)
          local fn
          for k, f in pairs(mv) do if MV.STATES[k] == s then fn = f end end
          if not fn or not MV.FN[c] or MV.FN[c][s] ~= ctx.va then return end
          ctx.blocked = true
          local t = (mem.read_i32(P + PO.ACTT) or 0) + 1
          mem.write_i32(P + PO.ACTT, t)
          local key = ap.v.id .. ':' .. s
          if t == 1 or not scratch[key] then scratch[key] = {} end
          m.t, m.state, m.va, m.data, m.v = t, s, ctx.va, scratch[key], ap.v
          local ok, err = pcall(fn, m)
          if not ok then
            log('[adventurers] move ' .. key .. ': ' .. tostring(err) .. ' (retail move from now on)')
            ap.v.moves = nil
            m.done()
          end
        end })
      end
    end
    -- on_skill (1.24): fn(k 1..5, m) → false = that skill press does nothing (no SP spent, no state): the skill
    -- start 0x489c79 (the skill-key path 0x489d52 and the B path both end there; +3872 = the skill index)
    if def.on_skill and not MV.skill_hooked then
      MV.skill_hooked = true
      hook.typed(0x489c79, 'int __cdecl (int)', { pre = function(ctx)
        local ap = adv.applied
        local f = ap and ap.v.on_skill
        if not f or ctx.args[1] ~= P then return end
        m.v, m.t, m.state = ap.v, mem.read_i32(P + PO.ACTT) or 0, mem.read_i32(P + PO.ACT) or 0
        local ok, r = pcall(f, (mem.read_i32(P + 3872) or 0) + 1, m)
        if not ok then log('[adventurers] on_skill: ' .. tostring(r)); ap.v.on_skill = nil return end
        if r == false then ctx.blocked = true; ctx.ret = 0 end
      end })
    end
    if def.hits and not MV.spawn_hooked then
      MV.spawn_hooked = true
      hook.typed(0x44376a, 'int __cdecl (int, int, int)', { pre = function(ctx)
        local ap = adv.applied
        local H = ap and ap.v.hits
        if not H or ctx.args[1] ~= P or m.in_hit then return end
        local kind = ctx.args[2]
        local r = type(H) == 'function' and H(kind) or (type(H) == 'table' and H[kind])
        if not r then return end
        if r.kind then ctx.args[2] = r.kind end
        ctx.rml_rule = { r, mem.read_i32(MV.SEQ) or 0 }
      end, post = function(ctx)
        local e = ctx.rml_rule
        if not e then return end
        local r = e[1]
        local kind = ctx.args[2]
        shape(records_since(e[2], P), r)
        if r.fan and r.fan[1] > 1 then     -- the extra copies either side of the first (which flies straight)
          for i = 1, r.fan[1] - 1 do
            local s0 = mem.read_i32(MV.SEQ) or 0
            m.in_hit = true; F_SPAWN(P, kind, -1); m.in_hit = false
            local recs = records_since(s0, P)
            shape(recs, r)
            rotate(recs, (i % 2 == 1 and 1 or -1) * math.ceil(i / 2) * (r.fan[2] or 0.3))
          end
        end
        if r.particle then particle(r.particle[1], r.particle[4], r.particle[5] or 0.5, r.particle[6], r.particle[2], r.particle[3]) end
        if r.se then SE(r.se) end
      end })
    end
  end
  local function moveset_on(ap)
    local v, base, d = ap.v, ap.base, ap.v.moveset
    if not d then return end
    local bk = { patches = {} }
    local function patch(addr, bytes)
      bk.patches[#bk.patches + 1] = { addr, mem.read_bytes(addr, #bytes) }
      mem.patch(addr, bytes)
    end
    local chr = SP.ADVENTURER_CHR[d]
    if base == 0 then
      patch(MV.LOUIE_CHR, string.char(0xeb, MV.CHR_ARM[d] - (MV.LOUIE_CHR + 2)))
      patch(MV.LOUIE_SHEET, string.char(0xeb, MV.SHEET_ARM[d] - (MV.LOUIE_SHEET + 2)))
    else
      patch(MV.CHR_IMM[base], string.char(chr, 0, 0, 0))
      patch(MV.SHEET_IMM[base], string.char(chr))
    end
    bk.sp = mem.read_bytes(MV.SP_ROW + 20 * base, 20)
    bk.sk = mem.read_bytes(MV.SKILL_ROW + 24 * base, 24)
    local sp = mem.read_bytes(MV.SP_ROW + 20 * d, 20)
    local sk = mem.read_bytes(MV.SKILL_ROW + 24 * d, 24)
    if v.sp_costs then
      local b = ffi.new('int32_t[5]') for i = 0, 4 do b[i] = v.sp_costs[i + 1] or 0 end sp = ffi.string(b, 20)
    end
    if v.skill_levels then
      local b = ffi.new('int32_t[6]') b[0] = math.min(5, #v.skill_levels)
      for i = 1, 5 do b[i] = v.skill_levels[i] or 0 end sk = ffi.string(b, 24)
    end
    mem.write_bytes(MV.SP_ROW + 20 * base, sp)
    mem.write_bytes(MV.SKILL_ROW + 24 * base, sk)
    ap.moveset = bk
  end
  local function moveset_off(ap)
    local bk = ap.moveset
    if not bk then return end
    for i = #bk.patches, 1, -1 do mem.patch(bk.patches[i][1], bk.patches[i][2]) end
    mem.write_bytes(MV.SP_ROW + 20 * ap.base, bk.sp)
    mem.write_bytes(MV.SKILL_ROW + 24 * ap.base, bk.sk)
    ap.moveset = nil
  end

  -- add(def) → true | nil, err.  def = {id, base (0..7), name, title (the list's "Level:N <title>"), profile {≤ 4
  -- lines}, portrait (a 512×512 picture file), sprite (a sprites def or .spr path; map = retail anim → def anim),
  -- stats {lv1 = {hp, sp, at, df, mt, mf, walk, dash, crit}, lv100 = {hp, sp, at, df, mt, mf}}, fee {base, per},
  -- textures = {[game picture path] = file} (swapped in while the variant is on: e.g. a copy of bmp/hpmp_base.tga with
  -- the variant's face in the base's HUD circle), voices = {[retail clip path] = file | {files…}} (1.22: played instead
  -- of retail's clip while the variant is on; openrecet probes/mod-loader-s21-adventurer-voices.md lists the clips),
  -- available = fn() → bool (default: always)}
  function A.add(def)
    if type(def) ~= 'table' or not def.id or not def.base or def.base < 0 or def.base > 7 then return nil, 'bad def' end
    if adv.by_id[def.id] then return nil, 'duplicate id ' .. def.id end
    if type(def.sprite) == 'string' then
      local d, err = SP.load(def.sprite)
      if not d then return nil, err end
      def.sprite = d
    end
    if def.moveset ~= nil then
      local d = def.moveset
      if type(d) ~= 'number' or d < 0 or d > 7 or d == def.base then return nil, 'bad moveset' end
      if def.base >= 6 then return nil, 'moveset: base 6 / 7 (computed chr) not supported' end
      if def.base == 0 and (d < 1 or d > 5) then return nil, 'moveset: Louie\'s slot takes donors 1..5' end
    end
    if def.moves ~= nil then
      if type(def.moves) ~= 'table' then return nil, 'bad moves' end
      local chr = SP.ADVENTURER_CHR[def.moveset or def.base]
      for k, fn in pairs(def.moves) do
        local st = MV.STATES[k]
        if not st or type(fn) ~= 'function' then return nil, 'moves.' .. tostring(k) .. ': not a move' end
        if not (MV.FN[chr] or MV.FN[3])[st] then return nil, ('moves.%s: chr %d has no state %d'):format(k, chr, st) end
      end
    end
    adv.by_id[def.id] = def
    adv.list[def.base] = adv.list[def.base] or {}
    table.insert(adv.list[def.base], def)
    if def.moves or def.hits or def.anims or def.on_skill then moves_install(def) end
    return true
  end
  function A.variants(base) return adv.list[base] or {} end
  function A.selected(base) local v = adv.sel[base] return v and v.id or nil end
  function A.active() return adv.applied and adv.applied.v or nil end
  function A.on(ev, fn) adv.fns[ev] = adv.fns[ev] or {} table.insert(adv.fns[ev], fn) end   -- 'apply' / 'revert' (v, base)
  function A.record(id) local h = store and store.get('rec.' .. id) return h and unhex(h) or nil end
  function A.trip() return adv.trip end
  function A.portraits() local t = {} for id, sl in pairs(adv.ports) do t[id] = { slot = sl, tex = mem.read_u32(sl) } end return t end

  local function stats_bytes(st, base_bytes)
    local b = ffi.new('uint8_t[64]')
    ffi.copy(b, base_bytes, 64)
    local i32 = ffi.cast('int32_t *', b)
    local f32 = ffi.cast('float *', b)
    local l1, l100 = st.lv1 or {}, st.lv100 or {}
    if l1.hp then i32[1] = l1.hp end; if l1.sp then i32[2] = l1.sp end
    if l1.at then i32[3] = l1.at end; if l1.df then i32[4] = l1.df end
    if l1.mt then i32[5] = l1.mt end; if l1.mf then i32[6] = l1.mf end
    if l1.walk then f32[7] = l1.walk end; if l1.dash then f32[8] = l1.dash end; if l1.crit then f32[9] = l1.crit end
    if l100.hp then i32[10] = l100.hp end; if l100.sp then i32[11] = l100.sp end
    if l100.at then i32[12] = l100.at end; if l100.df then i32[13] = l100.df end
    if l100.mt then i32[14] = l100.mt end; if l100.mf then i32[15] = l100.mf end
    return ffi.string(b, 64)
  end
  -- labels (list title, profile, record name, fee): pointer / .data swaps, safe to leave on for any row
  local function labels_on(base, v)
    if adv.names[base] then return end
    local bk = { title = mem.read_u32(ADV.NAMES + 4 * base), prof = {}, rec = mem.read_bytes(ADV.REC + 128 * base, 0x30) }
    for i = 0, 3 do bk.prof[i] = mem.read_u32(ADV.PROFILE + 16 * base + 4 * i) end
    adv.names[base] = bk
    if v.title then mem.write_u32(ADV.NAMES + 4 * base, cstr(v.title)) end
    if v.profile then
      for i = 0, 3 do mem.write_u32(ADV.PROFILE + 16 * base + 4 * i, cstr(v.profile[i + 1] or '')) end
    end
    if v.name then mem.write_bytes(ADV.REC + 128 * base, v.name:sub(1, 0x27) .. '\0') end
    if v.fee then
      if v.fee.base then mem.write_i32(ADV.REC + 128 * base + 0x28, v.fee.base) end
      if v.fee.per then mem.write_i32(ADV.REC + 128 * base + 0x2c, v.fee.per) end
    end
  end
  local function labels_off(base)
    local bk = adv.names[base]
    if not bk then return end
    mem.write_u32(ADV.NAMES + 4 * base, bk.title)
    for i = 0, 3 do mem.write_u32(ADV.PROFILE + 16 * base + 4 * i, bk.prof[i]) end
    mem.write_bytes(ADV.REC + 128 * base, bk.rec)
    adv.names[base] = nil
  end
  -- the full overlay (record, stats, sprite) for one base at a time
  local function revert()
    local ap = adv.applied
    if not ap then return end
    local cur = mem.read_bytes(ap.rec, 0x6c)
    if cur and store and not ap.stale then store.set('rec.' .. ap.v.id, hex(cur)) end
    if not ap.stale then mem.write_bytes(ap.rec, ap.base_rec) end
    mem.write_bytes(ADV.STATS + 0x40 * ap.base, ap.stats)
    moveset_off(ap)
    SP.restore(ap.chr or SP.ADVENTURER_CHR[ap.base])
    if assets then for path in pairs(ap.v.textures or {}) do assets.replace(path, nil); assets.reload(path) end end
    if mem.read_i32(ADV.MODE) ~= 11 then for b in pairs(adv.names) do labels_off(b) end end
    adv.applied = nil
    adv.trip, adv.departing = false, false
    fire('revert', ap.v, ap.base)
  end
  local function apply(base, v)
    local ap = adv.applied
    if ap and ap.base == base and ap.v == v then return end
    revert()
    if not v then return end
    local ra = rec_addr(base)
    local base_rec = mem.read_bytes(ra, 0x6c)
    local stats = mem.read_bytes(ADV.STATS + 0x40 * base, 0x40)
    if not base_rec or not stats then return end
    local mine = A.record(v.id)
    if not mine or #mine ~= 0x6c then        -- first time: the base's level / EXP, nothing worn or kept
      local b = ffi.new('uint8_t[0x6c]')
      ffi.copy(b, base_rec, 0x6c)
      local d = ffi.cast('int32_t *', b)
      for k = 1, 10 do d[k] = -1 end
      mine = ffi.string(b, 0x6c)
    end
    mem.write_bytes(ra, mine)
    if v.stats then mem.write_bytes(ADV.STATS + 0x40 * base, stats_bytes(v.stats, stats)) end
    local chr = SP.ADVENTURER_CHR[v.moveset or base]
    if v.sprite then
      local ok, err = SP.overlay(chr, v.sprite, v.sprite.map)
      if not ok then log('[adventurers] sprite ' .. v.id .. ': ' .. tostring(err)) end
    end
    if assets then
      for path, f in pairs(v.textures or {}) do
        local ok, err = assets.replace(path, f)
        if ok then assets.reload(path) else log('[adventurers] ' .. path .. ': ' .. tostring(err)) end
      end
    end
    adv.applied = { base = base, v = v, rec = ra, base_rec = base_rec, stats = stats, chr = chr }
    moveset_on(adv.applied)
    fire('apply', v, base)
  end
  local function choose(base, v)
    adv.sel[base] = v
    labels_off(base)
    if v then labels_on(base, v) end
  end
  -- select(base, id | nil): what the guild's Left / Right does (tests / mods)
  function A.select(base, id)
    local v = id and adv.by_id[id] or nil
    if v and v.base ~= base then return false end
    choose(base, v)
    if adv.applied and adv.applied.base == base or v then apply(base, v) end
    return true
  end
  local function avail(v) return not v.available or v.available() end
  local function cycle(base, dir)
    local opts = { false }
    for _, v in ipairs(adv.list[base] or {}) do if avail(v) then opts[#opts + 1] = v end end
    if #opts < 2 then return false end
    local cur = 1
    for i, o in ipairs(opts) do if o == (adv.sel[base] or false) then cur = i end end
    local nxt = opts[(cur - 1 + dir) % #opts + 1]
    choose(base, nxt or nil)
    apply(base, nxt or nil)
    return true
  end
  function A.guild_row()   -- the base id under the guild list's cursor (nil = "Leave" / not listing)
    if mem.read_i32(ADV.MODE) ~= 11 then return nil end
    local row = mem.read_i32(ADV.ROW) or 0
    if row <= 0 then return nil end
    return mem.read_i32(ADV.IDS + 4 * row)
  end

  local function install()
    if adv.installed or not hook then return end
    adv.installed = true
    hook.typed(0x45c051, 'char __cdecl (void)', { pre = function()
      if mem.read_i32(ADV.MODE) ~= 11 then return end
      if (mem.read_i32(ADV.COMMIT) or 0) == 1 then adv.departing = true end
      local base = A.guild_row()
      if not base then return end
      if (mem.read_i32(ADV.LIST_ON) or 0) ~= 0 then
        local e = mem.read_u32(ADV.EDGE) or 0
        local dir = bit.band(e, ADV.R) ~= 0 and 1 or bit.band(e, ADV.L) ~= 0 and -1 or 0
        if dir ~= 0 and adv.list[base] and cycle(base, dir) then SE(326) end
      end
      for b, v in pairs(adv.sel) do if v and not adv.names[b] then labels_on(b, v) end end
      local want = adv.sel[base]
      if want and not avail(want) then choose(base, nil) want = nil end
      local ap = adv.applied
      if (want or nil) ~= (ap and ap.base == base and ap.v or nil) or (ap and ap.base ~= base) then apply(base, want) end
    end })
    -- voices (1.22): retail's one voice call 0x49933c (path → DirectMusic segment, loaded at each play) gets the
    -- variant's file for a retail clip while the variant is applied.  Key = retail's path ('bin/se/02li/action/
    -- 02li_04.bin', any case / slash); value = a file or a list (one picked at random: Lua's RNG, not the game's).
    -- Only files that exist are used: a missing one is retail's modal "File not found" box.
    local vbuf, vok = {}, {}
    local function vkey(p) return (p:lower():gsub('\\', '/')) end
    local function usable(f)
      if vok[f] == nil then local h = io.open(f, 'rb') vok[f] = h and true or false if h then h:close() end end
      return vok[f]
    end
    hook.typed(0x49933c, 'int __cdecl (const char *)', { pre = function(ctx)
      local ap = adv.applied
      local V = ap and ap.v.voices
      if not V or ctx.args[1] == nil then return end
      if not ap.vmap then ap.vmap = {} for k, f in pairs(V) do ap.vmap[vkey(k)] = f end end
      local f = ap.vmap[vkey(ffi.string(ctx.args[1]))]
      if type(f) == 'table' then
        local ok = {}
        for _, x in ipairs(f) do if usable(x) then ok[#ok + 1] = x end end
        f = ok[math.random(math.max(1, #ok))]
      elseif f and not usable(f) then f = nil end
      if not f then return end
      if not vbuf[f] then vbuf[f] = ffi.new('char[?]', #f + 1, f) end
      ctx.args[1] = vbuf[f]
    end })
    -- the portrait: our picture in the base's slot while the guild draws
    local swapped = {}
    hook.typed(0x45cc85, 'void __cdecl (void)', { pre = function()
      for base, v in pairs(adv.sel) do
        if v and v.portrait and assets then
          local slot = adv.ports[v.id]
          if not slot then                -- a failed load (the guild's own textures still loading) is retried
            adv.port_wait[v.id] = (adv.port_wait[v.id] or 0) - 1
            if adv.port_wait[v.id] <= 0 then
              local err
              slot, err = assets.load(v.portrait, 512, 512)
              if slot then adv.ports[v.id] = slot
              else adv.port_wait[v.id] = 30; if not adv.port_said[v.id] then adv.port_said[v.id] = true; log('[adventurers] portrait ' .. v.id .. ': ' .. tostring(err)) end end
            end
          end
          if slot then
            local a = ADV.PORTRAIT + 16 * base
            swapped[#swapped + 1] = { a, mem.read_u32(a) }
            mem.write_u32(a, mem.read_u32(slot))
          end
        end
      end
    end, post = function()
      for i = #swapped, 1, -1 do mem.write_u32(swapped[i][1], swapped[i][2]); swapped[i] = nil end
    end })
    -- saves: retail always writes the base's own record
    local held
    hook.typed(0x4905a8, 'void __cdecl (int)', { pre = function()
      local ap = adv.applied
      if not ap or ap.stale then return end
      held = mem.read_bytes(ap.rec, 0x6c)
      mem.write_bytes(ap.rec, ap.base_rec)
    end, post = function()
      local ap = adv.applied
      if held and ap then mem.write_bytes(ap.rec, held) end
      held = nil
    end })
    -- the trip: on from the departure into a dungeon, off once the party is home / on the map / at the title
    if extras and extras.on_tick then
      extras.on_tick(function()
        local ap = adv.applied
        local mode, stage = mem.read_i32(ADV.MODE) or 0, mem.read_i32(ADV.STAGE) or 0
        if not ap then     -- labels only live in the guild (the record name is printed elsewhere too)
          if mode ~= 11 and next(adv.names) then for b in pairs(adv.names) do labels_off(b) end end
          return
        end
        if mode == 11 then return end
        if mode == 0 then ap.stale = true; revert(); return end   -- the title: that bank is gone
        if adv.departing or adv.trip then
          if mode == 1 and stage >= 4 then adv.trip, adv.departing = true, false
          elseif adv.trip and (mode == 8 or (mode == 1 and stage < 4)) then revert() end
        else
          revert()      -- left the guild without departing
        end
      end)
    end
    if store then store.on_load(function(reason)
      if reason ~= 'load' and reason ~= 'new' then return end   -- 'restore' = retail's own bank backups (its save path)
      if adv.applied then adv.applied.stale = true; revert() end
      for base in pairs(adv.names) do labels_off(base) end
      adv.sel = {}
    end) end
  end
  install()
  return A
end

-- ── dungeons (API 1.20): variants — a new dungeon run through one of retail's six ──────────────────────────────
-- The save keeps the dungeon index (work 0xb37f), its deepest floor and floor-group flags, so a new dungeon rides on a
-- base dungeon's floors 1..N (its generator, floor events and boss-floor code), with its own name (0x5c65f4 + 4·d: the
-- map plate and the HUD), enemy lists (the parsed enemylist sections 0x53f8e8 + (60·d + i)·0x2f0: floor range, 31 ×
-- {type, variant, count}, 31 × 3 drop ids — openrecet tables_enemylist.h), enemy stats / skins (records 0x5c23f0 +
-- 0x68·type: +0x24 char id, +0x2c HP, EXP, AT, DF, MA, MD, +0x44 size), textures (mod.assets.replace) and its own
-- progress in mod.store.  On the guild's dungeon map Up on the base cycles base → variants (retail uses Up only from
-- dungeon 5).  The base dungeon's own progress (deepest floor, floor-group dwords) is put back after the trip; on the
-- variant's last floor the boss floor raises only the return portal (0x44b2e6(0) skipped).
local DNG = { NAMES = 0x5c65f4, SECT = 0x53f8e8, SSIZE = 0x2f0, NSECT = 60, ENEMY = 0x5c23f0, ESIZE = 0x68,
              MAPON = 0x6a49b48, FLOORS_ON = 0x6a49b4c, CURSOR = 0x6a49b50, ROWS = 0x6a49b2c, MODE = 0x438b1c0,
              STAGE = 0x438b4dc, DUNGEON = 0x438b4c8, FLOOR = 0x438b4cc, COMMIT = 0x6a49b44, EDGE = 0x73dddd4, UP = 0x40000 }
local dng = { list = {}, by_id = {}, sel = {}, applied = nil, installed = false, departing = false, trip = false, keep = {}, fns = {} }
function B.dungeons(mem, sym, hook, log, cfg_get, cfg_set, extras)
  local D = {}
  local SP = B.sprites(mem, sym, hook, log, cfg_get, cfg_set, extras)
  local AU = B.audio(mem, sym, hook, log)
  local segs = {}      -- wav path → loaded segment (kept: retail's loader caches it too)
  local store = extras and extras.store and extras.store.view and extras.store.view('rml.dungeons')
  local assets = extras and extras.assets
  local SE = ffi.cast(FN_I_I, 0x499519)
  local function fire(ev, ...) for _, f in ipairs(dng.fns[ev] or {}) do pcall(f, ...) end end
  local function cstr(s) local b = ffi.new('char[?]', #s + 1, s) dng.keep[#dng.keep + 1] = b return tonumber(ffi.cast('uint32_t', b)) end
  local function bk_dword(i) return bank(mem) + 4 * i end
  -- add(def) → true | nil, err.  def = {id, base (0..4), name, floors (1..: base floors 0..floors−1), sections =
  -- {{lo, hi (0-based floors), enemies = {{type, variant, count}…} (≤ 30), drops = {{id, id, id}…}}…}, stats = {[type]
  -- = {hp, exp, at, df, ma, md, size}}, skins = {[type] = sprite def}, textures = {[game path] = file (+ w, h: {file,
  -- w, h})}, bgm = {[retail track] = wav file} (audio.load_track / set_track while on), available = fn() → bool}
  function D.add(def)
    if type(def) ~= 'table' or not def.id or not def.base or def.base < 0 or def.base > 4 then return nil, 'bad def' end
    if dng.by_id[def.id] then return nil, 'duplicate id' end
    def.floors = def.floors or 5
    dng.by_id[def.id] = def
    dng.list[def.base] = dng.list[def.base] or {}
    table.insert(dng.list[def.base], def)
    return true
  end
  function D.on(ev, fn) dng.fns[ev] = dng.fns[ev] or {} table.insert(dng.fns[ev], fn) end   -- 'apply' / 'revert' / 'start' / 'end'
  function D.active() return dng.applied and dng.applied.v or nil end
  function D.selected(base) local v = dng.sel[base] return v and v.id or nil end
  function D.trip() return dng.trip end
  function D.progress(id) return store and store.get('prog.' .. id) or nil end
  function D.section(d, i)   -- a parsed enemylist section
    local a = DNG.SECT + (DNG.NSECT * d + i) * DNG.SSIZE
    local t = { lo = mem.read_i32(a), hi = mem.read_i32(a + 4), enemies = {}, drops = {} }
    for k = 0, 30 do
      local id = mem.read_i32(a + 8 + 12 * k)
      if id == -1 then break end
      t.enemies[k + 1] = { id, mem.read_i32(a + 12 + 12 * k), mem.read_i32(a + 16 + 12 * k) }
      t.drops[k + 1] = { mem.read_i32(a + 0x17c + 12 * k), mem.read_i32(a + 0x180 + 12 * k), mem.read_i32(a + 0x184 + 12 * k) }
    end
    return t
  end
  function D.enemy(t)
    local a = DNG.ENEMY + DNG.ESIZE * t
    return { chr = mem.read_i32(a + 0x24), hp = mem.read_i32(a + 0x2c), exp = mem.read_i32(a + 0x30), at = mem.read_i32(a + 0x34),
             df = mem.read_i32(a + 0x38), ma = mem.read_i32(a + 0x3c), md = mem.read_i32(a + 0x40), size = mem.read_f32(a + 0x44),
             boss = mem.read_i32(a + 0x20), drops = { mem.read_i32(a + 0x60), mem.read_i32(a + 0x64) } }
  end

  local function sect_bytes(sec)
    local b = ffi.new('int32_t[188]')
    b[0], b[1] = sec.lo, sec.hi
    for k = 0, 30 do
      local e = sec.enemies and sec.enemies[k + 1]
      b[2 + 3 * k] = e and e[1] or -1
      b[3 + 3 * k] = e and (e[2] or 0) or 0
      b[4 + 3 * k] = e and (e[3] or 1) or 0
      local dr = sec.drops and sec.drops[k + 1] or {}
      b[95 + 3 * k], b[96 + 3 * k], b[97 + 3 * k] = dr[1] or -1, dr[2] or -1, dr[3] or -1
    end
    return ffi.string(b, 752)
  end
  local function revert()
    local ap = dng.applied
    if not ap then return end
    mem.write_bytes(ap.sect_addr, ap.sect)
    mem.write_u32(DNG.NAMES + 4 * ap.base, ap.name)
    for t, bytes in pairs(ap.enemies) do mem.write_bytes(DNG.ENEMY + DNG.ESIZE * t, bytes) end
    for c in pairs(ap.chrs) do SP.restore(c) end
    if assets then for path in pairs(ap.v.textures or {}) do assets.replace(path, nil); assets.reload(path) end end
    if ap.rows then mem.write_i32(DNG.ROWS + 4 * ap.base, ap.rows) end
    for t in pairs(ap.v.bgm or {}) do AU.set_track(t, nil) end
    dng.applied = nil
    fire('revert', ap.v)
  end
  local function apply(base, v)
    local ap = dng.applied
    if ap and ap.v == v then return end
    revert()
    if not v then return end
    ap = { base = base, v = v, enemies = {}, chrs = {} }
    ap.sect_addr = DNG.SECT + DNG.NSECT * base * DNG.SSIZE
    ap.sect = mem.read_bytes(ap.sect_addr, DNG.NSECT * DNG.SSIZE)
    -- our sections, then empty ones (floor range −1)
    local parts = {}
    for i = 1, DNG.NSECT do
      local sec = v.sections[i]
      parts[i] = sec and sect_bytes(sec) or sect_bytes({ lo = -1, hi = -1 })
    end
    mem.write_bytes(ap.sect_addr, table.concat(parts))
    ap.name = mem.read_u32(DNG.NAMES + 4 * base)
    if v.name then mem.write_u32(DNG.NAMES + 4 * base, cstr(v.name)) end
    for t, st in pairs(v.stats or {}) do
      local a = DNG.ENEMY + DNG.ESIZE * t
      ap.enemies[t] = ap.enemies[t] or mem.read_bytes(a, DNG.ESIZE)
      if st.hp then mem.write_i32(a + 0x2c, st.hp) end
      if st.exp then mem.write_i32(a + 0x30, st.exp) end
      if st.at then mem.write_i32(a + 0x34, st.at) end
      if st.df then mem.write_i32(a + 0x38, st.df) end
      if st.ma then mem.write_i32(a + 0x3c, st.ma) end
      if st.md then mem.write_i32(a + 0x40, st.md) end
      if st.size then mem.write_f32(a + 0x44, st.size) end
      if st.drops then mem.write_i32(a + 0x60, st.drops[1] or -1); mem.write_i32(a + 0x64, st.drops[2] or -1) end
    end
    for t, sdef in pairs(v.skins or {}) do
      local a = DNG.ENEMY + DNG.ESIZE * t
      ap.enemies[t] = ap.enemies[t] or mem.read_bytes(a, DNG.ESIZE)
      local c = mem.read_i32(a + 0x24)
      if c and c >= 0 and c < SP.N and not ap.chrs[c] then
        local ok, err = SP.overlay(c, sdef, sdef.map)
        if ok then ap.chrs[c] = true else log('[dungeons] skin type ' .. t .. ': ' .. tostring(err)) end
      end
    end
    if assets then
      for path, f in pairs(v.textures or {}) do
        if type(f) == 'table' then assets.replace(path, f[1], f[2], f[3]) else assets.replace(path, f) end
        assets.reload(path)
      end
    end
    for t, path in pairs(v.bgm or {}) do
      if segs[path] == nil then
        local seg, err = AU.load_track(path)
        segs[path] = seg or false
        if not seg then log('[dungeons] bgm ' .. path .. ': ' .. tostring(err)) end
      end
      if segs[path] then AU.set_track(t, segs[path]) end
    end
    local rows = mem.read_i32(DNG.ROWS + 4 * base)
    if mem.read_i32(DNG.MODE) == 11 and rows then ap.rows = rows; mem.write_i32(DNG.ROWS + 4 * base, math.ceil(v.floors / 5)) end
    dng.applied = ap
    fire('apply', v)
  end
  local function avail(v) return not v.available or v.available() end
  -- select(base, id | nil): what Up on the guild's dungeon map does (tests / mods)
  function D.select(base, id)
    local v = id and dng.by_id[id] or nil
    if v and v.base ~= base then return false end
    dng.sel[base] = v
    apply(base, v)
    return true
  end
  local function cycle(base)
    local opts = { false }
    for _, v in ipairs(dng.list[base] or {}) do if avail(v) then opts[#opts + 1] = v end end
    if #opts < 2 then return false end
    local cur = 1
    for i, o in ipairs(opts) do if o == (dng.sel[base] or false) then cur = i end end
    local nxt = opts[cur % #opts + 1]
    dng.sel[base] = nxt or nil
    apply(base, nxt or nil)
    return true
  end
  function D.guild_cursor()   -- the dungeon under the guild map's cursor, nil when the map is not up
    if mem.read_i32(DNG.MODE) ~= 11 or (mem.read_i32(DNG.MAPON) or 0) == 0 then return nil end
    return mem.read_i32(DNG.CURSOR)
  end
  local snap   -- the base dungeon's progress dwords at the departure
  local function progress_snapshot(base)
    local s = { [0xb101 + base] = mem.read_i32(bk_dword(0xb101 + base)) }
    for k = 0, 19 do s[0xb10a + 20 * base + k] = mem.read_i32(bk_dword(0xb10a + 20 * base + k)) end
    return s
  end
  local function trip_end()
    local ap = dng.applied
    if ap and snap then
      local deepest = (mem.read_i32(bk_dword(0xb101 + ap.base)) or -1)
      if store then
        local p = store.get('prog.' .. ap.v.id) or { deepest = -1, trips = 0, clears = 0 }
        p.trips = (p.trips or 0) + 1
        if deepest > (p.deepest or -1) then p.deepest = math.min(deepest, ap.v.floors - 1) end
        if dng.cleared then p.clears = (p.clears or 0) + 1 end
        store.set('prog.' .. ap.v.id, p)
      end
      for k, val in pairs(snap) do mem.write_i32(bk_dword(k), val) end
    end
    snap, dng.trip, dng.departing, dng.cleared = nil, false, false, false
    fire('end', ap and ap.v)
    revert()
  end
  function D.cleared() dng.cleared = true end   -- a mod marks the run as a clear (its boss is down)

  local function install()
    if dng.installed or not hook then return end
    dng.installed = true
    hook.typed(0x45c051, 'char __cdecl (void)', { pre = function()
      if mem.read_i32(DNG.MODE) ~= 11 then return end
      local c = D.guild_cursor()
      if (mem.read_i32(DNG.COMMIT) or 0) == 1 and dng.applied and mem.read_i32(DNG.CURSOR) == dng.applied.base then
        if not dng.departing then dng.departing = true; snap = progress_snapshot(dng.applied.base) end
      end
      if c and c >= 0 and c <= 4 and (mem.read_i32(DNG.FLOORS_ON) or 0) == 0 then
        local e = mem.read_u32(DNG.EDGE) or 0
        if bit.band(e, DNG.UP) ~= 0 and dng.list[c] and cycle(c) then SE(326) end
      end
      -- the selection follows the cursor: another dungeon highlighted = the base's own look back
      local ap = dng.applied
      if c and ap and ap.base ~= c and not dng.departing then revert() end
      if c and not dng.applied and dng.sel[c] then apply(c, dng.sel[c]) end
    end })
    -- the last floor's boss: only the return portal
    for _, site in ipairs(hook.calls_to(0x44b2e6)) do
      hook.callsite(site, { pre = function(ctx)
        local ap = dng.applied
        if not ap or not dng.trip then return end
        if mem.read_i32(ctx.esp) == 0 and (mem.read_i32(DNG.FLOOR) or 0) >= ap.v.floors - 1 then ctx.skip = true; dng.cleared = true end
      end })
    end
    if extras and extras.on_tick then
      extras.on_tick(function()
        local ap = dng.applied
        if not ap then return end
        local mode, stage = mem.read_i32(DNG.MODE) or 0, mem.read_i32(DNG.STAGE) or 0
        if mode == 11 then return end
        if mode == 0 then snap = nil; dng.trip, dng.departing = false, false; revert(); return end
        if dng.departing or dng.trip then
          if mode == 1 and stage >= 4 then
            if not dng.trip then dng.trip = true; fire('start', ap.v) end
            dng.departing = false
          elseif dng.trip and (mode == 8 or (mode == 1 and stage < 4)) then trip_end() end
        else
          revert()
        end
      end)
    end
    if store then store.on_load(function(reason)
      if reason ~= 'load' and reason ~= 'new' then return end
      snap, dng.trip, dng.departing = nil, false, false
      revert()
      dng.sel = {}
    end) end
  end
  install()
  return D
end

-- ── town (API 1.23): a mod's own place on the town map, run as retail's unused place scene 16 ───────────────────
-- openrecet probes/mod-loader-s21-town-location-events.md.  The map (mode 8) has 7 places from hard-coded counts and
-- .data tables; after its init 0x49de20 (each map entry, on the stage-load thread) the engine tick sets: place count 0x5fd588 = 8, map-pos 0x96435d8[7] = 7,
-- state 0x9643588[7] (0 shut: dim, Z only beeps / 1 open / 2 pulsing: something new), shut 0x964362c[7] = 0; the free
-- layout entry 0x5fd5e4 = {x, y, mappoint row 10} and the empty grid cell row 4 / column 1 (0x5fd620 + 4·13) = 7:
-- Down from home (row 3) reaches it, Up from the Chapel (row 1, column 1: row 0 is empty, the nav wraps) too; every
-- other move is retail's.  mappoint.tga rows 10.. are empty: the mod's picture (retail's + its label in row 10).
-- Select: the shared Market / Guild call 0x49e2fe (0x490e16) is skipped for sel 7 and the mode set to 16 (with 0x6a5d400 =
-- 0x6a5d404 = 0, what its unused init 0x45e2ce does); the tail then loads scene 16 (its own bg string 0x5c8b3c
-- 'bmp/ivent/bg_hiro1.bmp' → the place's background while it is on) and the render 0x45e353 draws it lit (the colour imm
-- 0x45e377, black in retail).  Scene 16's tick 0x45e2dd runs only while no script plays; the place's on_tick(T) runs
-- there (true = hold the scene: retail's tick, which leaves on Z, is skipped).  T.leave() = retail's own exit (fade
-- 0x4526f5(0, 17); when done the owed stop +0x2ce08 = 1, the map): a visit costs time like any town place.
local TW = { COUNT = 0x5fd588, STATE = 0x9643588, SHUT = 0x964362c, MAPPOS = 0x96435d8, SLOT7 = 0x5fd5e4, GRID = 0x5fd620,
             SEL = 0x9643684, MODE = 0x438b1c0, EXITING = 0x6a5d400, TICKS = 0x6a5d404, BGCOL = 0x45e377, EDGE = 0x73dddd4,
             SELECT_SITE = 0x49e2fe, BG = 'bmp/ivent/bg_hiro1.bmp', MAPPOINT = 'bmp/mappoint.tga' }
local town = { place = nil, active = false, installed = false, leaving = false, ticks = 0 }
function B.town(mem, sym, hook, log, cfg_get, cfg_set, extras)
  local T = {}
  local assets = extras and extras.assets
  local FADE = ffi.cast('void (__cdecl *)(int, int)', 0x4526f5)
  local function state_of(p)
    if not p.state then return 1 end
    local ok, v = pcall(p.state)
    return ok and tonumber(v) or 1
  end
  -- widescreen (1.24): the scene's picture path is retail's plaza (bg_hiro1): while the place is on, that path's wide
  -- strips (another mod's, for the plaza) are swapped for the place's own (def.wide = {left, right, inset}) or taken
  -- off, and put back when it closes
  local screen = extras and extras.screen
  local function wide_on(p)
    if not screen or town.wide_prev ~= nil then return end
    local cur = screen.widened()[TW.BG]
    town.wide_prev = cur or false
    local w = p.wide
    if w and w.left and w.right then
      local ok, err = screen.widen(TW.BG, w.left, w.right, nil, { inset = w.inset or 0 })
      if not ok then log('[town] wide strips: ' .. tostring(err)); screen.widen(TW.BG, nil) end
    elseif cur then screen.widen(TW.BG, nil) end
  end
  local function wide_off()
    if not screen or town.wide_prev == nil then return end
    local prev = town.wide_prev
    town.wide_prev = nil
    if prev then screen.widen(TW.BG, prev.left, prev.right, prev.rect, { inset = prev.inset or 0 })
    else screen.widen(TW.BG, nil) end
  end
  local function deactivate()
    if not town.active then return end
    town.active, town.leaving = false, false
    if town.bgcol then mem.patch(TW.BGCOL, town.bgcol); town.bgcol = nil end
    wide_off()
    if assets and town.place.background then assets.replace(TW.BG, nil) end
    if town.place.on_exit then pcall(town.place.on_exit, T) end
  end
  local function install()
    if town.installed or not hook then return end
    town.installed = true
    -- the map init 0x49de20 runs on the stage-load thread (0x45293d case 8): the node goes in from the engine tick
    -- once the count is retail's 7 again (each map entry)
    local function node()
      local p = town.place
      if not p or (p.visible and not p.visible()) then return end
      if mem.read_i32(TW.MODE) ~= 8 or mem.read_i32(TW.COUNT) ~= 7 then return end
      if (mem.read_i32(0x6a49958) or 0) ~= 0 or (mem.read_i32(0x6a49960) or 0) ~= 0 then return end   -- still loading
      mem.write_i32(TW.COUNT, 8)
      mem.write_i32(TW.MAPPOS + 4 * 7, 7)
      mem.write_i32(TW.STATE + 4 * 7, state_of(p))
      mem.write_i32(TW.SHUT + 4 * 7, 0)
      if not town.slot7 then
        town.slot7 = mem.read_bytes(TW.SLOT7, 12)
        town.grid0 = mem.read_bytes(TW.GRID + 4 * 13, 4)
      end
      mem.write_f32(TW.SLOT7, p.x); mem.write_f32(TW.SLOT7 + 4, p.y); mem.write_i32(TW.SLOT7 + 8, 10)
      mem.write_i32(TW.GRID + 4 * 13, 7)
    end
    hook.callsite(TW.SELECT_SITE, { pre = function(ctx)
      local p = town.place
      if not p or mem.read_i32(TW.SEL) ~= 7 then return end
      ctx.skip = true
      mem.write_i32(TW.MODE, 16)
      mem.write_i32(TW.EXITING, 0); mem.write_i32(TW.TICKS, 0)
      town.active, town.leaving, town.ticks = true, false, 0
      if not town.bgcol then town.bgcol = mem.read_bytes(TW.BGCOL, 4); mem.patch(TW.BGCOL, '\255\255\255\255') end
      if assets and p.background then
        local ok, err = assets.replace(TW.BG, p.background)
        if not ok then log('[town] background: ' .. tostring(err)) end
      end
      wide_on(p)
    end })
    hook.typed(0x45e2dd, 'void __cdecl (void)', { pre = function(ctx)
      local p = town.place
      if not town.active or not p or town.leaving or (mem.read_i32(TW.EXITING) or 0) ~= 0 then return end
      town.ticks = town.ticks + 1
      if town.ticks == 1 and p.on_enter then
        local ok, err = pcall(p.on_enter, T)
        if not ok then log('[town] on_enter: ' .. tostring(err)) end
      end
      local hold = true
      if p.on_tick then
        local ok, r = pcall(p.on_tick, T)
        if not ok then log('[town] on_tick: ' .. tostring(r)); r = false end
        hold = r and true or false
      end
      if hold and not town.leaving then
        ctx.blocked = true
        mem.write_i32(TW.TICKS, (mem.read_i32(TW.TICKS) or 0) + 1)
      end
    end })
    if extras and extras.on_tick then
      extras.on_tick(function()
        node()
        if not town.active then return end
        local mode = mem.read_i32(TW.MODE)
        if mode == 8 or mode == 0 or mode == 1 then deactivate() end
      end)
    end
  end
  -- add_place(def) → true | nil, err.  def = {id, name, x, y (the map's 640×480 frame: where the label plate sits),
  -- mappoint (a 256×1024 picture: retail's bmp/mappoint.tga with the place's label in row 10, y 560..615),
  -- background (a 1024×512 picture, 640×480 used: the scene between scripts), state = fn() → 0 | 1 | 2 (default 1),
  -- visible = fn() → bool, on_enter(T), on_tick(T) → hold (true = the place keeps the scene; false lets retail's tick
  -- run: Z leaves), on_exit(T)}.  One place (node 7).
  function T.add_place(def)
    if type(def) ~= 'table' or not def.id or type(def.x) ~= 'number' or type(def.y) ~= 'number' then return nil, 'bad def' end
    if town.place and town.place.id ~= def.id then return nil, 'only one mod place (node 7); taken by ' .. town.place.id end
    town.place = def
    if assets and def.mappoint then
      local ok, err = assets.replace(TW.MAPPOINT, def.mappoint)
      if not ok then return nil, 'mappoint: ' .. tostring(err) end
      pcall(assets.reload, TW.MAPPOINT)
    end
    install()
    return true
  end
  function T.place() return town.place end
  -- layout(i) → x, y, row: place i's label plate on the map's 640×480 frame (0x5fd590 + 12·i; 0 = home, 7 = the mod
  -- place) — for hints drawn over the map (ui.native on_draw "map")
  function T.layout(i)
    local a = 0x5fd590 + 12 * i
    return mem.read_f32(a), mem.read_f32(a + 4), mem.read_i32(a + 8)
  end
  function T.on_map() return mem.read_i32(TW.MODE) == 8 and mem.read_i32(TW.COUNT) == 8 end
  function T.active() return town.active end
  function T.cursor() return mem.read_i32(TW.SEL) end            -- the map's selection (7 = the mod place)
  function T.ticks() return town.ticks end
  function T.leave()                                            -- retail's exit: fade, then the map (time owed)
    if not town.active or town.leaving then return false end
    town.leaving = true
    mem.write_i32(TW.EXITING, 1)
    FADE(0, 17)
    return true
  end
  -- pad edges this tick (the map / scene input word 0x73dddd4): 'U' 'D' 'L' 'R' 'A' (Z) 'B' (X)
  local KEYS = { U = 0x40000, D = 0x80000, L = 0x20000, R = 0x10000, A = 0x10, B = 0x20 }
  function T.pressed(k) return bit.band(mem.read_u32(TW.EDGE) or 0, KEYS[k] or 0) ~= 0 end
  function T.se(id) ffi.cast(FN_I_I, 0x499519)(id) end
  return T
end

return B
