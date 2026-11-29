-- core/lua/store.lua — mod.store (API 1.12): per-save mod data that follows retail's own save / load calls.
-- Embedded into d3d8.dll; ONE instance shared by every mod (built once by lua_host.c with mem, hook, log, gamedir,
-- mkdir, on_tick); each mod gets a view of its own table (S.view(id)).
--
-- save.dat stays vanilla: the data lives beside it, one text file per save slot — <game>\rml_saves\slot_NN.txt —
-- stamped with the slot's bank checksum.  A slot the unmodded game (or another install) saved over has another
-- checksum: its file is ignored, the store starts empty and info().stale says so.
--
-- What "the current game" is in retail (openrecet docs/findings/save-working-arena.md, src/scene_pause.c):
--   working bank 0x44e3798 (slot 0x438b1e0, always 0) = the live game; save.dat arena 0x56e5770, 100 banks × 0x2dfc8
--   0x4905a8(slot)  working bank → save bank `slot` (+ checksum at dword 0xb7f1) → save.dat   (−1 = header only)
--   0x490259(slot)  save bank → working bank           (the Continue / New Game + / Survival picker)
--   0x47f172(i) / 0x47f1a0(i)  working bank → backup i / back.  Backup 0 = the state at the Adventurers' Guild, the
--                   one a save inside a dungeon writes (store 1, restore 0, commit, restore 1)
--   0x4902aa()      Clear Save Data: every bank re-seeded
-- The live table follows each of these at its call sites, so a dungeon save stores the pre-dungeon table exactly as
-- retail stores the pre-dungeon bank.  Reaching the title (scene 0x438b1c0 = 0) empties it: a New Game starts empty; a
-- New Game + / Survival start begins with its source save's table (the picker loads that bank first).
local mem, hook, log, gamedir, mkdir, on_tick = ...
local S = {}
local DIR = gamedir .. 'rml_saves\\'
local ARENA, HEADER, STRIDE, CK = 0x56e5770, 0xb10, 0x2dfc8, 0xb7f1

local live = {}            -- mod id → table
local backups = {}         -- retail's backup index → deep copy of `live`
local listeners = {}       -- { id, fn }
local info = { slot = nil, stale = false, reason = 'boot', loads = 0, saves = 0 }
-- the run (API 1.14): which game this is.  Minted when a game starts (New Game, New Game +, Survival), read back from
-- the slot's file on Continue (a slot without a valid file gets a fresh id), written into every file a save makes.
-- slots = the save slots this run was loaded from or saved into this session.  nil at the title.
local run = nil
local seq = 0
local peek = {}            -- slot → { sum, run } (slot_run cache, keyed by the bank checksum)
local function mint()
  seq = seq + 1
  return ('%x-%x-%d'):format(os.time(), math.floor(os.clock() * 1000) % 0x100000, seq)
end
local START = { [1] = 'continue', [4] = 'ng_plus', [6] = 'survival' }   -- title codes (0x9643358) that reach the load

-- ── values: nil / boolean / number / string / tables of those (string or integer keys) ──
local function copy(v, depth)
  if type(v) ~= 'table' then return v end
  depth = depth or 0
  if depth > 16 then error('mod.store: table nested too deep (a cycle?)') end
  local t = {}
  for k, x in pairs(v) do t[k] = copy(x, depth + 1) end
  return t
end
local function check(v, depth)
  local tv = type(v)
  if tv == 'nil' or tv == 'boolean' or tv == 'string' then return end
  if tv == 'number' then if v ~= v or v == math.huge or v == -math.huge then error('mod.store: nan / inf') end return end
  if tv ~= 'table' then error('mod.store: cannot keep a ' .. tv) end
  depth = depth or 0
  if depth > 16 then error('mod.store: table nested too deep (a cycle?)') end
  for k, x in pairs(v) do
    if type(k) ~= 'string' and not (type(k) == 'number' and k == math.floor(k)) then error('mod.store: key must be a string or an integer') end
    check(x, depth + 1)
  end
end

-- ── the file format: a data-only literal, read by our own parser (never loadstring: a save file may come from
-- anywhere) ──
local function ser(v, out, ind)
  local tv = type(v)
  if tv == 'string' then out[#out + 1] = ('%q'):format(v):gsub('\\\n', '\\n'):gsub('\r', '\\r')
  elseif tv == 'number' then out[#out + 1] = (v == math.floor(v) and math.abs(v) < 2 ^ 53) and ('%d'):format(v) or ('%.17g'):format(v)
  elseif tv == 'boolean' then out[#out + 1] = tostring(v)
  elseif tv == 'table' then
    local keys = {}
    for k in pairs(v) do keys[#keys + 1] = k end
    table.sort(keys, function(a, b)
      if type(a) == type(b) then return a < b end
      return type(a) == 'number'
    end)
    out[#out + 1] = '{\n'
    for _, k in ipairs(keys) do
      out[#out + 1] = ind .. ' ['
      ser(k, out, ind)
      out[#out + 1] = '] = '
      ser(v[k], out, ind .. ' ')
      out[#out + 1] = ',\n'
    end
    out[#out + 1] = ind .. '}'
  else out[#out + 1] = 'nil' end
end
function S.encode(v) local out = {}; ser(v, out, ''); return table.concat(out) end
function S.decode(s)
  local i = 1
  local function ws() i = s:find('%S', i) or #s + 1 end
  local value
  local function str()
    local out, j = {}, i + 1
    while true do
      local c = s:sub(j, j)
      if c == '' then error('unterminated string') end
      if c == '"' then i = j + 1; return table.concat(out) end
      if c == '\\' then
        local d = s:sub(j + 1, j + 1)
        local num = s:match('^%d%d?%d?', j + 1)
        if num then out[#out + 1] = string.char(tonumber(num)); j = j + 1 + #num
        else out[#out + 1] = (d == 'n' and '\n') or (d == 'r' and '\r') or (d == 't' and '\t') or d; j = j + 2 end
      else out[#out + 1] = c; j = j + 1 end
    end
  end
  function value(depth)
    ws()
    local c = s:sub(i, i)
    if c == '"' then return str() end
    if c == '{' then
      if depth > 16 then error('nested too deep') end
      local t = {}
      i = i + 1
      while true do
        ws()
        if s:sub(i, i) == '}' then i = i + 1; return t end
        if s:sub(i, i) ~= '[' then error('expected [ at ' .. i) end
        i = i + 1
        local k = value(depth + 1)
        ws(); if s:sub(i, i) ~= ']' then error('expected ] at ' .. i) end
        i = i + 1
        ws(); if s:sub(i, i) ~= '=' then error('expected = at ' .. i) end
        i = i + 1
        if type(k) ~= 'string' and type(k) ~= 'number' then error('bad key at ' .. i) end
        t[k] = value(depth + 1)
        ws(); if s:sub(i, i) == ',' then i = i + 1 end
      end
    end
    local w = s:match('^[%w%.%+%-]+', i)
    if not w then error('unexpected character at ' .. i) end
    i = i + #w
    if w == 'true' then return true elseif w == 'false' then return false elseif w == 'nil' then return nil end
    local n = tonumber(w)
    if not n then error('bad value "' .. w .. '"') end
    return n
  end
  local ok, v = pcall(value, 0)
  if not ok then return nil, v end
  return v
end

local function path(slot) return ('%sslot_%02d.txt'):format(DIR, slot) end
local function bank_sum(slot) return mem.read_u32(ARENA + HEADER + slot * STRIDE + 4 * CK) or 0 end
local function fire(reason)
  info.reason = reason
  for _, l in ipairs(listeners) do
    local ok, err = pcall(l.fn, reason, info.slot)
    if not ok then log(('[store] %s on_load error: %s'):format(l.id, tostring(err))) end
  end
end
local function empty(t) return next(t) == nil end
local function all_empty()
  for _, t in pairs(live) do if not empty(t) then return false end end
  return true
end

local function write(slot, tag)
  local f0 = io.open(path(slot), 'rb')
  if all_empty() and not f0 and not run and not tag then return end   -- nothing to say and no older file to replace
  if f0 then f0:close() end
  mkdir(DIR)
  local mods = {}
  for id, t in pairs(live) do if not empty(t) then mods[id] = t end end
  local f, err = io.open(path(slot), 'wb')
  if not f then log('[store] cannot write ' .. path(slot) .. ': ' .. tostring(err)); return end
  f:write('-- Recettear Mod Loader: mod data for save slot ', tostring(slot), ' (kept beside save.dat; the save itself is vanilla)\n')
  f:write(S.encode({ format = 1, slot = slot, checksum = bank_sum(slot), run = run and run.id, tag = tag, mods = mods }), '\n')
  f:close()
  info.slot, info.stale, info.saves = slot, false, info.saves + 1
  peek[slot] = nil
end
local function read(slot)
  for id in pairs(live) do live[id] = {} end
  info.slot, info.stale, info.loads = slot, false, info.loads + 1
  local f = io.open(path(slot), 'rb')
  if not f then return nil end
  local text = f:read('*a')
  f:close()
  local t, err = S.decode((text:gsub('^%-%-[^\n]*\n', '')))
  if type(t) ~= 'table' or type(t.mods) ~= 'table' then
    log(('[store] slot %d: unreadable mod data (%s) — starting empty'):format(slot, tostring(err)))
    info.stale = true
    return
  end
  if t.checksum ~= bank_sum(slot) then
    log(('[store] slot %d: the save was written without its mod data (checksum %s, file has %s) — starting empty')
        :format(slot, tostring(bank_sum(slot)), tostring(t.checksum)))
    info.stale = true
    return
  end
  for id, v in pairs(t.mods) do if type(v) == 'table' then live[id] = v end end
  return type(t.run) == 'string' and t.run or nil
end

-- ── the run (API 1.14; mod.game.save reads it) ──
local function run_copy()
  if not run then return nil end
  local sl = {}
  for k in pairs(run.slots) do sl[#sl + 1] = k end
  table.sort(sl)
  return { id = run.id, start = run.start, slot = run.slot, slots = sl }
end
function S.run() return run_copy() end
-- the run id kept beside save slot `slot` (nil: no file, unreadable, or the bank was saved over without it), and
-- the tag a mod wrote it with (save.write(slot, {tag}): "autosave")
local function peek_slot(slot)
  if type(slot) ~= 'number' or slot < 0 or slot >= 100 then return nil end
  local sum = bank_sum(slot)
  local c = peek[slot]
  if c and c.sum == sum then return c end
  local id, tag
  local f = io.open(path(slot), 'rb')
  if f then
    local t = S.decode((f:read('*a'):gsub('^%-%-[^\n]*\n', '')))
    f:close()
    if type(t) == 'table' and t.checksum == sum then
      if type(t.run) == 'string' then id = t.run end
      if type(t.tag) == 'string' then tag = t.tag end
    end
  end
  c = { sum = sum, run = id, tag = tag }
  peek[slot] = c
  return c
end
function S.slot_run(slot) local c = peek_slot(slot) return c and c.run end
function S.slot_tag(slot) local c = peek_slot(slot) return c and c.tag end
-- the mod data for `slot` written now (after retail wrote the bank there outside its own save call: save.write)
function S.write_slot(slot, tag) write(slot, tag) end
-- slot `slot` holds this game: this session loaded it or saved into it, or its file names this run
function S.same_run(slot)
  if not run then return false end
  if run.slots[slot] then return true end
  local id = S.slot_run(slot)
  return id ~= nil and id == run.id
end

-- ── per-mod view ──
function S.view(id)
  live[id] = live[id] or {}
  local V = {}
  function V.get(key, default)
    local v = live[id][key]
    if v == nil then return default end
    return v
  end
  function V.set(key, value)
    if type(key) ~= 'string' then error('mod.store.set: key must be a string') end
    check(value)
    live[id][key] = copy(value)
    return value
  end
  function V.all() return live[id] end
  function V.active() return (mem.read_i32(0x438b1c0) or 0) ~= 0 end     -- a game is running (not the title)
  function V.clear() live[id] = {} end
  -- fn(reason, slot) after the table changed under the mod: "load" (a save was loaded), "new" (the title: empty),
  -- "restore" (retail put a bank backup back)
  function V.on_load(fn) listeners[#listeners + 1] = { id = id, fn = fn } end
  function V.info() return { slot = info.slot, stale = info.stale, reason = info.reason, loads = info.loads, saves = info.saves,
                             dir = DIR } end
  return V
end

-- ── hooks ──
local installed = false
function S.install()
  if installed then return end
  installed = true
  local n = 0
  local function sites(target, t)
    for _, site in ipairs(hook.calls_to(target)) do n = n + 1; hook.callsite(site, t) end
  end
  local function guarded(name, f)
    return function(c)
      local ok, err = pcall(f, c)
      if not ok then log(('[store] %s error: %s'):format(name, tostring(err))) end
    end
  end
  local arg = {}
  local function pre(name) return function(c) arg[name] = mem.read_i32(c.esp) end end
  sites(0x4905a8, { pre = pre('save'), post = guarded('save', function()
    local slot = arg.save
    if slot and slot >= 0 and slot < 100 then
      if not run then run = { id = mint(), start = 'unknown', slots = {} } end
      write(slot)
      run.slot, run.slots[slot] = slot, true
    end
  end) })
  sites(0x490259, { pre = function(c)
    arg.load = mem.read_i32(c.esp)
    arg.code = mem.read_i32(0x9643358 + 4 * (mem.read_i32(0x9643540) or 0))
  end, post = guarded('load', function()
    local slot = arg.load
    if slot and slot >= 0 and slot < 100 then
      local file_run = read(slot)
      local start = START[arg.code] or 'continue'
      if start == 'continue' then
        run = { id = file_run or mint(), start = start, slot = slot, slots = { [slot] = true } }
      else          -- New Game + / Survival: a new game that starts from the source save's bank (and its mod data)
        run = { id = mint(), start = start, slot = nil, slots = {} }
      end
      log(('[store] run %s (%s, slot %s)'):format(run.id, run.start, tostring(run.slot)))
      fire('load')
    end
  end) })
  sites(0x47f172, { pre = pre('bstore'), post = guarded('backup', function() backups[arg.bstore or 0] = copy(live) end) })
  sites(0x47f1a0, { pre = pre('brestore'), post = guarded('restore', function()
    local b = backups[arg.brestore or 0]
    if not b then return end
    for id in pairs(live) do live[id] = copy(b[id] or {}) end
    fire('restore')
  end) })
  sites(0x4902aa, { post = guarded('clear', function()
    for slot = 0, 99 do os.remove(path(slot)) end
    peek = {}
    log('[store] Clear Save Data: mod data removed')
  end) })
  local prev = -1
  on_tick(function()
    local scene = mem.read_i32(0x438b1c0)
    if scene == 0 and prev ~= 0 then
      for id in pairs(live) do live[id] = {} end
      backups = {}
      info.slot, info.stale = nil, false
      run = nil
      fire('new')
    elseif scene ~= 0 and prev == 0 and not run then   -- left the title without a load: a New Game
      run = { id = mint(), start = 'new', slots = {} }
      log(('[store] run %s (new)'):format(run.id))
    end
    prev = scene
  end)
  log(('[store] per-save mod data in %s (%d call sites: save 0x4905a8, load 0x490259, backups 0x47f172 / 0x47f1a0, clear 0x4902aa)')
      :format(DIR, n))
end

return S
