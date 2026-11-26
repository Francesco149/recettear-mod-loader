-- tests/lua/wide.lua — widescreen (core/wide.h) on the REAL exe: rml test R tests/lua/wide.lua with `--cfg aspect=fill`
-- (or 16:9, 21:9) and an output wider than 4:3.  Geometry, retail's 4:3 view globals, Hor+ projection, the 2D remap.
TEST = { done = false, fail = 0, pass = 0, log = {} }
local function check(name, ok, detail)
  if ok then TEST.pass = TEST.pass + 1 else TEST.fail = TEST.fail + 1 end
  TEST.log[#TEST.log + 1] = (ok and 'ok   ' or 'FAIL ') .. name .. (detail and (' — ' .. detail) or '')
end
local function frames(n) for _ = 1, n do coroutine.yield() end end

local co = coroutine.create(function()
  local g = mod.screen.info()
  check('widescreen active', g.wide == true, ('aspect %.4f'):format(g.aspect))
  check('picture wider than 4:3', g.game_w * 3 > g.game_h * 4, g.game_w .. 'x' .. g.game_h)
  check('view = 4:3 of the game height', g.view_w == math.floor(g.game_h * 4 / 3), tostring(g.view_w))
  check('retail 0x5cbc04/08 = view', mod.mem.read_u32(0x5cbc04) == g.view_w and mod.mem.read_u32(0x5cbc08) == g.game_h)
  frames(30)
  -- Hor+: D3DXMatrixPerspectiveFovRH → m00 = m11 / aspect (projection 0x73de2dc, row-major m00 @+0, m11 @+0x14)
  local m00, m11 = mod.mem.read_f32(0x73de2dc), mod.mem.read_f32(0x73de2dc + 0x14)
  local want = g.game_w / g.game_h
  check('projection aspect = picture aspect', m00 ~= 0 and math.abs(m11 / m00 - want) < 1e-3,
        ('m11/m00 %.4f want %.4f'):format(m00 ~= 0 and m11 / m00 or 0, want))
  local d = mod.screen.draws(nil, true)
  local acts, bad = {}, 0
  for _, q in ipairs(d) do acts[q.act] = (acts[q.act] or 0) + 1; if not q.act:match('^[CSLR]$') then bad = bad + 1 end end
  check('2D quads seen + remapped', #d > 0 and bad == 0, ('%d quads C%d S%d L%d R%d'):format(#d, acts.C or 0, acts.S or 0,
        acts.L or 0, acts.R or 0))
  TEST.done = true
end)
mod.on_frame(function()
  if coroutine.status(co) == 'suspended' then
    local ok, err = coroutine.resume(co)
    if not ok then TEST.fail = TEST.fail + 1; TEST.log[#TEST.log + 1] = 'ERROR ' .. tostring(err); TEST.done = true end
  end
end)
return 'started'
