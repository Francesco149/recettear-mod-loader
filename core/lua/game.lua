-- core/lua/game.lua — the first mod.game bindings (S2): title, save, scene.  Embedded into d3d8.dll;
-- core/recet_bindings.c registers each builder below as a togglable binding (mod.game.<id>).
-- Every address: docs/ENGINE-MAP.md (evidence tags there) → ../openrecet findings.
-- Builders get (mem, sym) and return the binding's API table.  Reads are guarded (nil on bad memory).
local B = {}
local ffi = require('ffi')
local FN_INT = ffi.typeof('int (*)(void)')   -- once: a declaration string per cast mints a new ctype every call

local STRIDE = 0x2dfc8                       -- one save bank (both arenas)
local SAVE_ARENA, SAVE_HEADER = 0x56e5770, 0xb10   -- save.dat = this arena; banks at +0xb10
local WORK = 0x44e3798                       -- the live working banks (slot 0x438b1e0)

-- ── mod.game.title ── title menu (0x49a43d build, 0x49a324 unlock scan, 0x49b4f4 picker filter) [port]
function B.title(mem, sym)
  local T = {}
  local CODES, COUNT, CURSOR, SUB = 0x9643358, 0x9643510, 0x9643540, 0x9643524
  T.CODE = { NEW_GAME = 0, LOAD = 1, OPTIONS = 2, EXIT = 3, NG_PLUS = 4, NEW_GAME_CLEARED = 5, SURVIVAL = 6,
             ENCYCLOPEDIA = 7, SURVIVAL_SCORE = 8 }
  function T.codes()               -- the current rows (codes), top to bottom
    local t = {}
    for i = 0, (mem.read_i32(COUNT) or 0) - 1 do t[#t + 1] = mem.read_i32(CODES + 4 * i) end
    return t
  end
  function T.cursor() return mem.read_i32(CURSOR) end
  function T.page() return mem.read_i32(SUB) end   -- 0 rows, 1 picker, 2 options, 3 encyclopedia, 4 records
  function T.unlock_mask()          -- retail's scan, run now (bit0 a cleared save, bit1 + a clear item)
    local va = sym.va('title_unlock_mask')
    return va and ffi.cast(FN_INT, va)() or nil
  end
  function T.rebuild()              -- re-run the row build (after changing what it reads)
    local va = sym.va('title_build')
    if va then ffi.cast(FN_INT, va)() end
    return T.codes()
  end
  function T.picker()               -- banks listed by the NG+/Survival picker (0x9643380, count 0x5d1bbc)
    local t = {}
    for i = 0, (mem.read_i32(0x5d1bbc) or 0) - 1 do t[#t + 1] = mem.read_i32(0x9643380 + 4 * i) end
    return t
  end
  return T
end

-- ── mod.game.save ── save.dat arena 0x56e5770 + the live working banks [port / probe]
function B.save(mem, sym)
  local S = {}
  S.ARENA, S.HEADER, S.STRIDE, S.BANKS = SAVE_ARENA, SAVE_HEADER, STRIDE, 100
  S.CHECKSUM = 0xb7f1                -- dword index; sum of dwords [0, 0xb7f0) (tools/craft_survival_save.py)
  function S.finished() return (mem.read_u16(SAVE_ARENA + 0x18) or 0) ~= 0 end   -- header +0x18
  function S.slot() return mem.read_i32(0x438b1e0) end                           -- active working bank
  function S.bank_va(i) return SAVE_ARENA + SAVE_HEADER + i * STRIDE end          -- in the save.dat arena
  function S.work_va(i) return WORK + (i or S.slot()) * STRIDE end              -- live working copy
  function S.bank(i)                -- a summary of save.dat bank i (nil if out of range)
    if i < 0 or i >= 100 then return nil end
    local b = S.bank_va(i)
    return { index = i, occupied = (mem.read_i32(b + 8) or 0) > 0, gold = mem.read_i32(b + 12),
             game_mode = mem.read_i32(b + 4 * 46937), day = mem.read_i32(b + 4 * 0xb0fb),
             clear_item = (mem.read_u8(0x96432f4 + i) or 0) ~= 0 }
  end
  function S.occupied()
    local t = {}
    for i = 0, 99 do if (mem.read_i32(S.bank_va(i) + 8) or 0) > 0 then t[#t + 1] = i end end
    return t
  end
  function S.checksum(i)            -- (stored, computed) for save.dat bank i
    local b = S.bank_va(i)
    local s = 0
    for k = 0, S.CHECKSUM - 2 do s = (s + mem.read_u32(b + 4 * k)) % 4294967296 end
    return mem.read_u32(b + 4 * S.CHECKSUM), s
  end
  return S
end

-- ── mod.game.scene ── what the game is doing [probe: ../openrecet/tools/drive/vars.json]
function B.scene(mem, sym)
  local C = {}
  local NAMES = { [0] = 'title', [1] = 'game', [2] = 'game_over', [6] = 'town', [8] = 'loading', [9] = 'pause',
                  [11] = 'adventurers_guild' }
  function C.id() return mem.read_i32(0x438b1c0) end
  function C.name() return NAMES[C.id()] or tostring(C.id()) end
  function C.dialog() return (mem.read_i32(0x438b1c8) or 0) ~= 0 end
  function C.mode() return mem.read_i32(0x438cc08) end               -- in-scene mode (0 free roam, 4 customer, 10 counter …)
  function C.stage() return mem.read_i32(0x438b4dc) end              -- < 4 shop stages, >= 4 dungeon
  function C.stage_class() return mem.read_i32(0x438b4e8) end        -- 0 follow, 1 event/cinematic, 2/3 pull-backs
  function C.loading() return (mem.read_i32(0x6a49958) or 0) ~= 0 or (mem.read_i32(0x6a49960) or 0) ~= 0 end
  function C.paused() return C.id() == 9 or (mem.read_i32(0x438b150) or 0) ~= 0 end
  function C.in_cinematic() return C.stage_class() == 1 or C.dialog() end
  return C
end

-- ── mod.game.options ── retail's own settings: save.dat header fields, edited in place by both Options pages
-- (title 0x49a59e, pause 0x47fc44); written to disk by retail's save (openrecet title-settings-submenu.md) [port]
function B.options(mem, sym)
  local O = {}
  local F = { music = { 0x56e5778, 9 }, sound = { 0x56e5774, 9 }, voice = { 0x56e577c, 9 },
              message_speed = { 0x56e5784, 2 }, skip_unread = { 0x56e5782, 1, 16 } }
  O.FIELDS = F
  function O.get(k)
    local f = F[k]; if not f then return nil end
    return f[3] == 16 and mem.read_u16(f[1]) or mem.read_i32(f[1])
  end
  function O.all() local t = {} for k in pairs(F) do t[k] = O.get(k) end return t end
  function O.max(k) return F[k] and F[k][2] end
  return O
end

return B
