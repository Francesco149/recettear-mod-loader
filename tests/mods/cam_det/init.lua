-- tests/mods/cam_det — the free-camera render-only gate, on BOTH det sides (--base cam_det --mods cam_det,free-camera):
-- at the first house free-roam tick it presses Button 4 once (retail 0 → 2, both sides); 30 ticks later it asks for
-- the mod mode "free" (only the side with free-camera has it).  rml_mods.cfg cam_det.yaw = degrees turns it too
-- (expected to differ: turning steers retail's yaw target).  cam_det.mode = another mod mode (first_person).
local cam, P = mod.game.camera, mod.input.PAD
local step, at = 0, 0
mod.on_tick(function()
  if step == 0 and cam.house() and mod.game.scene.stage_class() == 0 and not mod.game.scene.dialog() then
    mod.input.inject(P.X); step, at = 1, mod.tick()
    mod.log(('cam_det: Button 4 at tick %d (lockstep f%d)'):format(at, mod.lockstep.frame()))
  elseif step == 1 and mod.tick() >= at + 30 then
    step = 2
    local want = (mod.config.get('mode') or '') ~= '' and mod.config.get('mode') or 'free'
    local ok = cam.set_mode(want)
    mod.log(('cam_det: retail mode %s, set_mode(%s) → %s'):format(tostring(cam.retail_mode()), want, tostring(ok)))
    local yaw = tonumber(mod.config and mod.config.get and mod.config.get('yaw') or nil)
    if ok and _G.free_camera and mod.config.get("help") == "off" then _G.free_camera.help = 0 end
    if ok and yaw and _G.free_camera then _G.free_camera.yaw = math.rad(yaw) end
  end
end)
-- transitions (what the free camera does across counter / customers / cinematics)
local last = ''
mod.on_tick(function()
  local s = ('mode=%s active=%s class=%s smode=%s scene=%s'):format(tostring(cam.mode()), tostring(cam.active()),
    tostring(mod.game.scene.stage_class()), tostring(mod.game.scene.mode()), tostring(mod.game.scene.id()))
  if s ~= last then last = s; mod.log(('cam_det f%d %s'):format(mod.lockstep.frame(), s)) end
end)
