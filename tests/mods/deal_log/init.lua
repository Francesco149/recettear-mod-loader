-- tests/mods/deal_log — every on_deal event of a run: "[deal] f<frame> k=v …" in rml.log, and the table DEALS.
DEALS = {}
_G.DEALS = DEALS
local function enc(e)
  local t = {}
  for k, v in pairs(e) do
    if type(v) == 'table' then
      local x = {}
      for a, b in pairs(v) do x[#x + 1] = a .. ':' .. tostring(b) end
      table.sort(x); v = '{' .. table.concat(x, ',') .. '}'
    end
    t[#t + 1] = k .. '=' .. tostring(v)
  end
  table.sort(t)
  return table.concat(t, ' ')
end
-- customers.limit() (1.15) as it stood while the price was being confirmed (state 15): e.limit on the event
local lim
mod.on_tick(function()
  local C = mod.game.customers
  if C.state() == 15 then lim = C.limit() or false end
end)
mod.game.customers.on_deal(function(e)
  e.frame = mod.lockstep.frame() or -1
  e.limit, lim = lim, nil
  DEALS[#DEALS + 1] = e
  mod.log('[deal] f' .. e.frame .. ' ' .. enc(e))
end)
-- every morning's order list (mod.game.orders.on_morning): MORNINGS, "[morning]" lines
MORNINGS = {}
_G.MORNINGS = MORNINGS
mod.game.orders.on_morning(function(l, day)
  local t = {}
  for _, o in ipairs(l) do t[#t + 1] = ('%s/%d %s/d%d'):format(o.name, o.qty, o.kind_name, o.days) end
  MORNINGS[#MORNINGS + 1] = { day = day, frame = mod.lockstep.frame() or -1, orders = table.concat(t, ';'), toasts = #mod.ui.native.toasts() }
  mod.log(('[morning] f%d day %d %s'):format(mod.lockstep.frame() or -1, day, table.concat(t, ';')))
end)
