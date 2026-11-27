-- core/lua/config.lua — mod.config: a mod's settings, declared in its mod.toml, kept in rml_mods.cfg, and (API 1.12)
-- shown as a page of the game's own Options with presets.  Embedded into d3d8.dll; chunk args = the raw
-- namespaced get / set (rml_mods.cfg, core/config.c).  Returns make_config(modid, toml_path, ui, store), read_meta.
--
-- mod.toml (a small TOML subset: one `key = value` per line, strings, numbers, booleans, flat arrays):
--   [presets]                    # optional, in menu order: id = "Label"
--   classic = "Classic+"
--   [config.ledger]
--   type    = "string"           # bool | int | float | string
--   values  = ["off", "hearts", "full"]      # a string with `values` = a choice row (the launcher: a drop-down)
--   labels  = ["Off", "Hearts", "Full"]      # what the row shows (default: the values)
--   default = "hearts"
--   min = 0  max = 10  step = 1  # int / float (one per line)
--   label   = "Customer ledger"  # the row's name
--   description = "…"            # one line under the page (and the launcher's tooltip); `help` overrides it in game
--   scope   = "save"             # kept per save (mod.store) once set in a game; else rml_mods.cfg
--   hidden  = true               # not on the generated page
--   preset_classic = "hearts"    # this setting's value in preset `classic` (default: `default`)
local raw_get, raw_set = ...

local function pval(v)
  local q = v:match('^"(.-)"'); if q then return q end           -- quoted: up to the first closing quote
  local arr = v:match('^%[(.*)%]')
  if arr then
    local t = {}
    for it in arr:gmatch('[^,]+') do
      it = it:gsub('^%s+', ''):gsub('%s+$', '')
      local s = it:match('^"(.-)"')
      if s then t[#t + 1] = s
      elseif it == 'true' then t[#t + 1] = true elseif it == 'false' then t[#t + 1] = false
      else t[#t + 1] = tonumber(it) or it end
    end
    return t
  end
  v = (v:gsub('%s*#.*$', '')):gsub('%s+$', '')                     -- unquoted: strip an inline comment + ws
  if v == 'true' then return true elseif v == 'false' then return false end
  return tonumber(v) or v
end
local function parse(path)
  local f = io.open(path, 'r'); if not f then return {}, {}, {} end
  local schema, order, presets = {}, {}, {}
  local cur, in_presets = nil, false
  for line in f:lines() do
    line = line:gsub('^%s+', ''):gsub('%s+$', '')
    if line ~= '' and line:sub(1, 1) ~= '#' then
      local sect = line:match('^%[config%.([%w_%-]+)%]$')
      if sect then cur = { key = sect }; schema[sect] = cur; order[#order + 1] = sect; in_presets = false
      elseif line:sub(1, 1) == '[' then cur = nil; in_presets = (line == '[presets]')
      else
        local k, v = line:match('^([%w_]+)%s*=%s*(.+)$')
        if k and cur then cur[k] = pval(v)
        elseif k and in_presets then presets[#presets + 1] = { id = k, label = tostring(pval(v)) } end
      end
    end
  end
  f:close(); return schema, order, presets
end
local function coerce(spec, raw)
  if raw == nil then return nil end
  local t = spec and spec.type
  if t == 'bool' then return raw == 'true' or raw == '1'
  elseif t == 'int' then return math.floor(tonumber(raw) or 0)
  elseif t == 'float' then return tonumber(raw) or 0
  elseif type(spec and spec.values) == 'table' then   -- a choice: only the declared values
    for _, v in ipairs(spec.values) do if tostring(v) == raw then return v end end
    return spec.default
  end
  return raw
end
local function read_meta(path)                 -- [loader] (api, min_version) for the load gate
  local f = io.open(path, 'r'); if not f then return {} end
  local m = {}; local inl = false
  for line in f:lines() do
    line = line:gsub('^%s+', ''):gsub('%s+$', '')
    if line:sub(1, 1) == '[' then inl = (line == '[loader]')
    elseif inl then local k, v = line:match('^([%w_]+)%s*=%s*(.+)$'); if k then m[k] = (v:match('^"(.-)"')) or (v:gsub('%s*#.*$', '')) end end
  end
  f:close(); return m
end

local function make_config(modid, toml_path, ui, store)
  local schema, order, presets = parse(toml_path)
  local cfg, watchers = {}, {}
  function cfg.schema() return schema, order end
  function cfg.presets() return presets end
  -- a `scope = "save"` setting lives in the save's mod data while a game is running; at the title it is the
  -- global value (what a save that never set it reads)
  local function per_save(spec) return spec and spec.scope == 'save' and store ~= nil and store.active() end
  function cfg.get(key)
    local spec = schema[key]
    if per_save(spec) then
      local v = (store.get('config') or {})[key]
      if v ~= nil then return v end
    end
    local v = coerce(spec, raw_get(modid .. '.' .. key))
    if v == nil and spec then return spec.default end
    return v
  end
  -- set(key, value [, where]): a `scope = "save"` setting goes to the save's mod data, unless where == "global"
  -- (the value new games start from)
  function cfg.set(key, value, where)
    local spec = schema[key]
    if spec and (spec.type == 'int' or spec.type == 'float') and type(value) == 'number' then
      if spec.min and value < spec.min then value = spec.min end
      if spec.max and value > spec.max then value = spec.max end
      if spec.type == 'int' then value = math.floor(value) end
    end
    if per_save(spec) and where ~= 'global' then
      local t = store.get('config') or {}
      t[key] = value
      store.set('config', t)
    else
      local s; if type(value) == 'boolean' then s = (value and 'true' or 'false') else s = tostring(value) end
      raw_set(modid .. '.' .. key, s)
    end
    local now = cfg.get(key)
    for _, fn in ipairs(watchers) do pcall(fn, key, now) end
    return now
  end
  function cfg.on_change(fn) watchers[#watchers + 1] = fn end

  -- ── presets ──
  function cfg.preset_value(id, key)
    local spec = schema[key]
    if not spec then return nil end
    local v = spec['preset_' .. id]
    if v == nil then return spec.default end
    return v
  end
  local function matches(id)
    for _, key in ipairs(order) do
      if not schema[key].hidden and cfg.get(key) ~= cfg.preset_value(id, key) then return false end
    end
    return true
  end
  -- the preset every visible setting matches, or "custom".  Two presets may agree (rows not built yet): the one
  -- picked last wins (rml_mods.cfg `<mod>._preset`), else the first in menu order.
  function cfg.preset()
    local last = raw_get(modid .. '._preset')
    for _, p in ipairs(presets) do if p.id == last and matches(p.id) then return p.id end end
    for _, p in ipairs(presets) do if matches(p.id) then return p.id end end
    return 'custom'
  end
  function cfg.apply_preset(id)
    for _, p in ipairs(presets) do
      if p.id == id then
        for _, key in ipairs(order) do if not schema[key].hidden then cfg.set(key, cfg.preset_value(id, key)) end end
        raw_set(modid .. '._preset', id)
        return true
      end
    end
    return false
  end

  -- ── the generated Options page ──
  -- page{ title =, menu = "options" (default) | "title.options" | "pause.options" | "pause", keys = { … } (default:
  -- every setting not `hidden`, in mod.toml order), preset_row = true (default when the mod declares presets),
  -- width = } → the ui page (rows may be edited / appended afterwards)
  function cfg.row(key)
    local spec = schema[key]
    if not spec then return nil end
    local label, help = spec.label or key, spec.help or spec.description
    local t = spec.type
    if t == 'bool' then
      return ui.choice{ label = label, help = help, values = { false, true }, labels = { 'OFF', 'ON' }, wrap = true,
                        get = function() return cfg.get(key) end, set = function(v) cfg.set(key, v) end }
    elseif type(spec.values) == 'table' then
      return ui.choice{ label = label, help = help, values = spec.values, labels = spec.labels,
                        get = function() return cfg.get(key) end, set = function(v) cfg.set(key, v) end }
    elseif t == 'int' or t == 'float' then
      local step = spec.step or 1
      return { label = label, help = help,
               value = function()
                 local v = cfg.get(key)
                 if spec.unit then return tostring(v) .. spec.unit end
                 return tostring(v)
               end,
               step = function(dir)
                 local v = cfg.get(key)
                 local n = v + dir * step
                 if spec.min and n < spec.min then n = spec.min end
                 if spec.max and n > spec.max then n = spec.max end
                 if n == v then return false end
                 cfg.set(key, n)
               end }
    end
    return { label = label, help = help, value = function() return tostring(cfg.get(key)) end, enabled = function() return false end }
  end
  function cfg.page(t)
    t = t or {}
    if not ui then return nil end
    local rows = {}
    if #presets > 0 and t.preset_row ~= false then
      rows[#rows + 1] = {
        label = t.preset_label or 'Preset',
        help = t.preset_help or 'Left / Right: set every row at once',
        value = function()
          local id = cfg.preset()
          for _, p in ipairs(presets) do if p.id == id then return p.label end end
          return 'Custom'
        end,
        step = function(dir)
          local id, i = cfg.preset(), nil
          for k, p in ipairs(presets) do if p.id == id then i = k end end
          if not i then i = dir > 0 and 0 or #presets + 1 end
          local j = i + dir
          if j < 1 or j > #presets then return false end
          cfg.apply_preset(presets[j].id)
        end }
    end
    for _, key in ipairs(t.keys or order) do
      local spec = schema[key]
      if spec and (t.keys or not spec.hidden) then rows[#rows + 1] = cfg.row(key) end
    end
    local p = ui.page(t.menu or 'options', t.title or modid, rows, modid)
    p.width = t.width
    return p
  end
  return cfg
end

return make_config, read_meta
