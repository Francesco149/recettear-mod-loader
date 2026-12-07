-- tests/mods/hd_demo — mod.assets.hd (S9): HD pictures from the folder named in dir.txt (a tools/hd rml-hd pack,
-- e.g. Z:\mnt\ephemeral\rml-hd\pack2\), then every resident picture reloaded.  `rml lua R 'return mod.assets.hd_stats()'`.
local f = io.open(mod.dir .. "dir.txt")
local dir = f and f:read("*l")
if f then f:close() end
if not dir or dir == "" then mod.log("hd_demo: no dir.txt") return end
mod.assets.hd(dir)
mod.log("hd_demo: HD from " .. dir)
