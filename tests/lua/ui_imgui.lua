-- tests/lua/ui_imgui.lua — mod.ui ImGui panels / windows in the dev overlay (S11).  Any scene, d3d9 backend.
-- rml test R tests/lua/ui_imgui.lua
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end
local ui = mod.ui

local co = coroutine.create(function()
  -- outside a build: inert, returns its input
  local v, ch = ui.slider_int('x', 7, 0, 10)
  check('widget outside a build is inert', v == 7 and ch == false)
  check('button outside a build', ui.button('b') == false)

  local n, flag = 0, true
  ui.panel('T panel', function()
    n = n + 1
    ui.text('hello ' .. n)
    flag = ui.checkbox('flag', flag)
    ui.table('t', { 'a', 'b' }, { { 1, 'one' }, { 2, true } })
    ui.tree('node', function() ui.text('inside') end)
  end)
  ui.window('T window', function() ui.text_colored(1, 0.5, 0, 1, 'win') ; ui.progress(0.5, 'half') end)
  ui.panel('T bad', function() error('boom') end)
  local names = ui.list()
  check('list has the three', #names >= 3, table.concat(names, ','))

  check('hidden: no builds', ui.last('T panel').builds == 0)
  ui.show(true)
  frames(10)
  local p, w, b = ui.last('T panel'), ui.last('T window'), ui.last('T bad')
  check('panel builds while shown', p.builds >= 5, tostring(p.builds))
  check('panel text recorded', p.lines[1] and p.lines[1]:match('^hello %d+$') ~= nil, tostring(p.lines[1]))
  check('table rows recorded', p.lines[2] == '1 | one' and p.lines[3] == '2 | true', tostring(p.lines[2]) .. ' / ' .. tostring(p.lines[3]))
  check('window builds', w.builds >= 5 and w.lines[1] == 'win' and w.lines[2] == 'half', w.builds .. ' ' .. tostring(w.lines[1]))
  check('a raising panel is disabled after one build', b.dead and b.builds == 1, tostring(b.dead) .. ' ' .. b.builds)
  check('the others go on after it', ui.last('T panel').builds > p.builds - 1)

  ui.open('T window', false)
  local wb = ui.last('T window').builds
  frames(5)
  check('closed window stops building', ui.last('T window').builds == wb)
  ui.open('T window', true)
  frames(3)
  check('reopened window builds', ui.last('T window').builds > wb)

  check('remove', ui.remove('T bad') and ui.last('T bad') == nil)
  ui.show(false)
  local pb = ui.last('T panel').builds
  frames(5)
  check('hidden again: no builds', ui.last('T panel').builds == pb and ui.show() == false)
  ui.remove('T panel'); ui.remove('T window')
  TEST.done = true
end)
mod.on_frame(function() if coroutine.status(co) ~= 'dead' then
  local ok, e = coroutine.resume(co)
  if not ok then check('test raised', false, tostring(e)); TEST.done = true end
end end)
