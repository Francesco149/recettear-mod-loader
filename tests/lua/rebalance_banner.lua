-- tests/lua/rebalance_banner.lua — the buy / sell banner on a customer REQUEST (kind 1), from a recorded session:
--   tools/rml up R --movie shop-session-week3 --cut 3500 --mods rebalance --cfg width=854 height=480 aspect=fill
--   tools/rml wait R 'mod.lockstep.frame() > 3520' ; tools/rml test R tests/lua/rebalance_banner.lua
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local c = mod.game.customers.current()
check('a request on the price dial', c ~= nil and c.kind == 1 and c.state == 6, c and (c.kind .. '/' .. c.state) or 'none')
local b = rebalance.banner()
check('banner: You are selling', b ~= nil and b[1] == 'You are selling', b and b[1] or 'nil')
local l = b and mod.ui.native.label(b[1], b[2])
check('painted label built (a texture, cached)', l ~= nil and l.w > 60 and l.h > 16 and l == mod.ui.native.label(b[1], b[2]),
      l and (l.w .. 'x' .. l.h) or 'nil')
check('the label texture is not taken for a file texture', l ~= nil and mod.assets.path(mod.mem.read_u32(l.slot)) == nil)
rebalance.cfg.set('deal_banner', false)
check('row off → no banner', rebalance.banner() == nil)
rebalance.cfg.set('deal_banner', true)
TEST.done = true
return 'started'
