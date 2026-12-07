-- setup_demo — loads only once its setup has run (tests/lua/setup.lua)
if not mod.setup.done then return end
_G.setup_demo = { done = mod.setup.done, data_dir = mod.data_dir, store = mod.store ~= nil,
                  tga = mod.fs.exists(mod.data_dir .. 'demo.tga') }
