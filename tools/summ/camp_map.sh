#!/bin/bash
# map.sh RUN: guild-roster-8 → leave the guild → town map
R=$1; cd /opt/src/recettear-mod-loader; export RML_HOME=${RML_HOME:-/mnt/ephemeral/recettear-mod-loader}
tools/rml down $R >/dev/null 2>&1
timeout 230 tools/rml up $R --movie guild-roster-8 --cut 1330 --mods summoners --cfg setup_trust=summoners $SUMM_CFG --modcfg 'summoners.sotes_dir=Z:\mnt\ephemeral\opensummoners\game\enold\' | tail -1
tools/rml lua $R 'local p = mod.game.town.place() if p then p.visible = function() return mod.frame() > 1370 end end return p and p.id' 
timeout 200 tools/rml wait $R 'return mod.frame() > 1370' >/dev/null
tools/rml tap $R --wait B '.*30' B '.*30' >/dev/null
timeout 120 tools/rml wait $R 'return mod.mem.read_i32(0x438b1c0) == 8 and not mod.game.scene.loading()' | tail -1
tools/rml tap $R --wait '.*60' >/dev/null
tools/rml lua $R 'local m=mod.mem return {sel=m.read_i32(0x9643684), n=m.read_i32(0x5fd588), st7=m.read_i32(0x9643588+28)}'
