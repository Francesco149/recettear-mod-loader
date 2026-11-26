-- core/lua/dev.lua — helpers for the dev server's persistent env (embedded into d3d8.dll).
-- dev.repr = a compact JSON encoder: a table whose keys are exactly 1..n → array, else object
-- (keys sorted); functions / userdata / cdata → their tostring.
dev = {}
mem, game = mod.mem, mod.game

local ESC = { ['"'] = '\\"', ['\\'] = '\\\\', ['\n'] = '\\n', ['\r'] = '\\r', ['\t'] = '\\t' }
local function esc(s)
  return (s:gsub('[%c"\\]', function(c) return ESC[c] or string.format('\\u%04x', c:byte()) end))
end

local function enc(v, depth)
  local t = type(v)
  if t == 'nil' then return 'null' end
  if t == 'boolean' then return tostring(v) end
  if t == 'number' then
    if v ~= v or v == math.huge or v == -math.huge then return 'null' end
    if v == math.floor(v) and math.abs(v) < 2^53 then return string.format('%d', v) end
    return string.format('%.17g', v)
  end
  if t == 'string' then return '"' .. esc(v) .. '"' end
  if t ~= 'table' or depth > 12 then return '"' .. esc(tostring(v)) .. '"' end
  local n, isarr = #v, true
  for k in pairs(v) do
    if type(k) ~= 'number' or k < 1 or k > n or k ~= math.floor(k) then isarr = false break end
  end
  local out = {}
  if isarr then
    for i = 1, n do out[i] = enc(v[i], depth + 1) end
    return '[' .. table.concat(out, ',') .. ']'
  end
  local keys = {}
  for k in pairs(v) do keys[#keys + 1] = k end
  table.sort(keys, function(a, b) return tostring(a) < tostring(b) end)
  for _, k in ipairs(keys) do out[#out + 1] = '"' .. esc(tostring(k)) .. '":' .. enc(v[k], depth + 1) end
  return '{' .. table.concat(out, ',') .. '}'
end

function dev.repr(...)
  local n = select('#', ...)
  if n == 0 then return 'null' end
  if n == 1 then return enc((...), 0) end
  return enc({...}, 0)
end
dev.json = enc

-- dev.tap(spec): rd-style input, one token per game tick, injected through the pad filter.
-- Tokens: U D L R A B C X Y 1..5 (combine: "UR"), "." = nothing, "~" = ESC, "*N" repeats ("A*3", ".*60").
local BTN = { R = 0x1, L = 0x2, U = 0x4, D = 0x8, A = 0x10, B = 0x20, C = 0x40, X = 0x80, Y = 0x100,
              ["1"] = 0x200, ["2"] = 0x400, ["3"] = 0x800, ["4"] = 0x1000, ["5"] = 0x2000 }
local tapq = {}
local tap_armed = false
function dev.tap(spec)
  for tok in spec:gmatch('%S+') do
    local body, n = tok:match('^(.-)%*(%d+)$')
    body = body or tok; n = tonumber(n) or 1
    local m, esc = 0, false
    if body == '~' then esc = true
    elseif body ~= '.' then for c in body:gmatch('.') do m = m + assert(BTN[c], 'bad button ' .. c) end end
    for _ = 1, n do tapq[#tapq + 1] = { m = m, esc = esc } end
  end
  if not tap_armed then
    tap_armed = true
    mod.on_tick(function()
      local e = table.remove(tapq, 1)
      if not e then return end
      if e.esc then dev.esc() else mod.input.inject(e.m) end
    end)
  end
  return #tapq
end
function dev.tap_left() return #tapq end
local ffi = require('ffi')
ffi.cdef[[ int PostMessageA(void *h, unsigned m, unsigned w, long l); ]]
function dev.esc()
  local h = ffi.cast('void*', mod.mem.read_u32(0x73dfc7c))
  ffi.C.PostMessageA(h, 0x100, 0x1b, 0x00010001); ffi.C.PostMessageA(h, 0x101, 0x1b, 0xC0010001)
end
