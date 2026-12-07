-- tests/lua/setup.lua — first-time mod setup (API 1.20) at bring-up, on the REAL exe:
--   RML_STEAM=$PWD/tests/fixtures/steamlib tools/rml up R --mods setup_demo,setup_fail,setup_nosteam,setup_nosteam1,setup_list \
--     --cfg setup_trust=setup_demo,setup_fail,setup_list
--   tools/rml test R tests/lua/setup.lua
-- setup_nosteam* are NOT trusted: if the source check let them through, their consent dialog would hold bring-up and
-- `up` would time out.  Checks: the setup's files (mod.fs + mod.image), its state, mod.setup in setup.lua vs init.lua,
-- a failing setup (mod off, offered again), missing Steam apps (single + list: off, no dialog), the first found app of
-- a list (+ a marker for all), and that bring-up still verified every symbol (no hook armed early).
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. tostring(detail)) or '')
end
local fs, image = mod.fs, mod.image
local root = fs.game_dir .. 'mod_data\\'
local log = fs.read(fs.game_dir .. 'rml.log') or ''
local function has(s) return log:find(s, 1, true) ~= nil end

-- setup_demo: ran once, wrote its files, then its init loaded
local D = rawget(_G, 'setup_demo')
check('setup_demo init ran after its setup', D ~= nil and D.done == true and D.tga == true)
check('mod.data_dir = <game>\\mod_data\\<mod>\\', D and D.data_dir == root .. 'setup_demo\\', D and D.data_dir)
check('init.lua has mod.store', D and D.store == true)
check('state file', (fs.read(root .. 'setup_demo\\setup.state') or ''):match('^version=1\r?\n$'))
local t = fs.read(root .. 'setup_demo\\demo.tga')
local img = t and image.decode(t)
local r, g, b, a = 0, 0, 0, 0
if img then r, g, b, a = img:get(5, 3) end
check('32-bit TGA round trip', img and img.w == 8 and img.h == 4 and r == 160 and g == 192 and b == 200 and a == 128,
      img and ('%dx%d %d %d %d %d'):format(img.w, img.h, r, g, b, a) or 'no file')
check('TGA header: 32 bpp, top-left', t and t:byte(3) == 2 and t:byte(17) == 32 and t:byte(18) == 40)
local rle = image.decode(fs.read(root .. 'setup_demo\\demo_rle.tga') or '')
check('RLE TGA = raw', rle and img and select(4, rle:get(5, 3)) == 128 and select(1, rle:get(7, 0)) == 224)
local bmp = image.decode(fs.read(root .. 'setup_demo\\sub\\demo.bmp') or '')
check('24-bit BMP (nested folder made)', bmp and bmp.w == 8 and select(2, bmp:get(1, 2)) == 128)
local info = fs.read(root .. 'setup_demo\\info.txt') or ''
check('setup.lua env: running, not done, needed, no mod.store, mod.steam',
      info:find('running=true', 1, true) and info:find('done=false', 1, true) and info:find('needed=true', 1, true)
      and info:find('store=false', 1, true) and info:find('steam=function', 1, true), info)
check('log: pre-approved + done', has('[setup] setup_demo: pre-approved') and has('[setup] setup_demo: done in')
      and has('[mod] setup_demo: setup ran'))
local listed = {}
for _, e in ipairs(fs.list(root .. 'setup_demo') or {}) do listed[#listed + 1] = e.name .. (e.dir and '/' or '') end
check('mod.fs.list', table.concat(listed, ',') == 'demo.tga,demo_rle.tga,info.txt,setup.state,sub/', table.concat(listed, ','))

-- setup_fail: error → mod off, no state (offered again next start)
check('failed setup: init not run', rawget(_G, 'setup_fail') == nil)
check('failed setup: no state', not fs.exists(root .. 'setup_fail\\setup.state'))
check('failed setup: logged', has('[setup] setup_fail: FAILED') and has('deliberate failure'))

-- setup_nosteam (list) / setup_nosteam1 (single): not installed → off, no dialog, setup never ran
for _, n in ipairs { 'setup_nosteam', 'setup_nosteam1' } do
  check(n .. ': off', rawget(_G, n) == nil and not fs.exists(root .. n .. '\\ran.txt') and not fs.exists(root .. n .. '\\setup.state'))
  check(n .. ': one log line, no consent asked', has('[setup] ' .. n .. ': needs Steam app') and not has('[setup] ' .. n .. ': asking'))
end
check('list named in the log', has('needs Steam app 999999901 (RML No Such Game), 999999902 (RML No Such Game 2)'))

-- setup_list: 4242001's folder lacks the marker → 4242002 (by its appmanifest) wins
local L = rawget(_G, 'setup_list')
local src = fs.read(root .. 'setup_list\\source.txt') or ''
check('list: second app found in setup.lua', src:match('^4242002\n') and src:find('RML Second Game', 1, true), src)
check('list: init sees mod.setup.source', L and L.source and L.source.appid == 4242002 and L.version == '2')
check('list: state', (fs.read(root .. 'setup_list\\setup.state') or ''):match('^version=2\r?\n$'))

-- mod.steam / mod.fs in a running game
local app = mod.steam.app(4242002)
check('mod.steam.app(appid) by appmanifest', app and app.name == 'RML Second Game' and fs.is_dir(app.dir), app and app.dir)
check('mod.steam.app missing → nil, why', select('#', mod.steam.app(999999901)) == 2 and mod.steam.app(999999901) == nil)
check('code hashes verified (nothing hooked early)', has(' verified, 0 disabled'))
TEST.done = true
