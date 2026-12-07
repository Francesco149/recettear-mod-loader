-- tests/mods/widebg_swap — any picture + strips in place of a picture a movie draws (seam checks for scenes no movie
-- reaches, e.g. bg_aluet).  swap.txt (gitignored), lines:
--   <shown game path> <picture file | -> <left strip> <right strip> [inset=k]
--   hd <dir>            → mod.assets.hd(dir) (put <dir>/<shown path>.png + <dir>/widebg/<strip name>.png there)
-- Files are absolute paths (wine sees Z:\...).  `rml lua R 'return mod.screen.widened()'`.
local f = io.open(mod.dir .. "swap.txt")
if not f then mod.log("widebg_swap: no swap.txt") return end
for line in f:lines() do
  local hd = line:match("^hd%s+(%S+)")
  if hd then mod.assets.hd(hd); mod.log("widebg_swap: hd " .. hd)
  else
    local path, pic, l, r, rest = line:match("^(%S+)%s+(%S+)%s+(%S+)%s+(%S+)%s*(.*)$")
    if path and not path:match("^#") then
      if pic ~= "-" then mod.assets.replace(path, pic) end
      local inset = tonumber(rest:match("inset=(%d+)"))
      local ok, err = mod.screen.widen(path, l, r, nil, inset and { inset = inset } or nil)
      mod.log(("widebg_swap: %s ← %s %s"):format(path, pic, ok and "ok" or tostring(err)))
    end
  end
end
f:close()
