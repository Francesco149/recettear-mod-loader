local s = mod.setup.source or {}
assert(mod.fs.write(mod.data_dir .. 'source.txt', tostring(s.appid) .. '\n' .. tostring(s.dir) .. '\n'))
