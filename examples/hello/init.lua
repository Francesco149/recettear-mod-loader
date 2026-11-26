-- examples/hello — the S1 smoke test: proves Lua is up on the main thread and the tick hook fires.
mod.log(("hello from %s %s (api %s) — edition %s / %s"):format(mod.loader, mod.loader_version,
  mod.api_version, mod.edition, mod.packaging))

local every = mod.config.get("every")
mod.on_frame(function()
  local f = mod.frame()
  if f % every == 0 then
    mod.log(("tick %d, presents %d"):format(f, mod.screen.presents()))
  end
end)
