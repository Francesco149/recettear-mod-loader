-- tests/mods/widebg_demo — mod.screen.widen (S9): every <stem>_L.png / <stem>_R.png pair in this mod's strips/
-- (gitignored: copy them in from ../recettear-mods/tools/widebg `run.py export`) widens bmp/ivent/<stem>.bmp (or
-- the path in paths.txt: `stem path` per line).  `rml lua R 'return mod.screen.widened()'`.
local paths = {}
local f = io.open(mod.dir .. "paths.txt")
if f then for l in f:lines() do local s, p = l:match("^(%S+)%s+(%S+)"); if s then paths[s] = p end end f:close() end
local n = 0
for _, e in ipairs(mod.fs and mod.fs.list(mod.dir .. "strips") or {}) do
  local stem = e.name:match("^(.+)_L%.png$")
  if stem then
    local path = paths[stem] or ("bmp/ivent/" .. stem .. ".bmp")
    local ok, err = mod.screen.widen(path, mod.dir .. "strips/" .. stem .. "_L.png", mod.dir .. "strips/" .. stem .. "_R.png")
    if ok then n = n + 1 else mod.log("widen " .. path .. ": " .. tostring(err)) end
  end
end
mod.log("widebg_demo: " .. n .. " wide pictures")
