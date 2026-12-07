#!/bin/bash
# go.sh RUN BASE ID [UP]: fresh guild-roster-8 run → hire guest ID on BASE → Jade Way 1F (UP=1: the Catacombs)
R=$1; B=$2; ID=$3; UP=${4:-0}
cd /opt/src/recettear-mod-loader; export RML_HOME=${RML_HOME:-/mnt/ephemeral/recettear-mod-loader}
tools/rml down $R >/dev/null 2>&1
timeout 230 tools/rml up $R --movie guild-roster-8 --cut 1330 --mods summoners --cfg setup_trust=summoners $SUMM_CFG --modcfg 'summoners.sotes_dir=Z:\mnt\ephemeral\opensummoners\game\enold\' | tail -1
# the camp's node (Down from home) is hidden until the movie's own input is over: it would walk into the camp
tools/rml lua $R 'local p = mod.game.town.place() if p then p.visible = function() return mod.frame() > 1370 end end' >/dev/null
timeout 200 tools/rml wait $R 'return mod.frame() > 1370' >/dev/null
tools/rml lua $R "mod.mem.write_i32(0x5c5a9c, $((B+1))) return {row=mod.game.adventurers.guild_row(), sel=mod.game.adventurers.select($B, '$ID')}"
tools/rml tap $R --wait '.*10' A '.*40' A '.*40' A '.*40' >/dev/null
[ "$UP" = 1 ] && tools/rml tap $R --wait U '.*20' >/dev/null
tools/rml tap $R --wait A '.*30' A >/dev/null
timeout 160 tools/rml wait $R 'return mod.mem.read_i32(0x438b1c0) == 1 and mod.mem.read_i32(0x438b4dc) >= 4 and not mod.game.scene.loading()' | tail -1
tools/rml tap $R --wait '.*120' >/dev/null
tools/rml lua $R 'local m=mod.mem REC={} mod.on_tick(function() if #REC < 3000 then REC[#REC+1] = string.format("%d/%d s%d", m.read_i32(0x56db048), m.read_i32(0x56db04c), m.read_i32(0x6a46fb8)) end end) return {chr=m.read_i32(0x56da1cc), chara=m.read_i32(0x438b7d8), active=mod.game.adventurers.active() and mod.game.adventurers.active().id, sp={m.read_i32(0x5ce520+20*'$B'),m.read_i32(0x5ce520+20*'$B'+4),m.read_i32(0x5ce520+20*'$B'+8)}, skills=m.read_i32(0x438b7dc+4*'$B')}'
