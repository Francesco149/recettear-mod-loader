/* core/embed.S — Lua sources embedded into d3d8.dll (NUL-terminated). */
    .section .rdata,"dr"
    .globl _rml_lua_dev
_rml_lua_dev:
    .incbin "lua/dev.lua"
    .byte 0
    .globl _rml_lua_game
_rml_lua_game:
    .incbin "lua/game.lua"
    .byte 0
    .globl _rml_lua_world
_rml_lua_world:
    .incbin "lua/world.lua"
    .byte 0
    .globl _rml_lua_ui
_rml_lua_ui:
    .incbin "lua/ui.lua"
    .byte 0
    .globl _rml_lua_store
_rml_lua_store:
    .incbin "lua/store.lua"
    .byte 0
    .globl _rml_lua_config
_rml_lua_config:
    .incbin "lua/config.lua"
    .byte 0
    .globl _rml_lua_fs
_rml_lua_fs:
    .incbin "lua/fs.lua"
    .byte 0
    .globl _rml_lua_image
_rml_lua_image:
    .incbin "lua/image.lua"
    .byte 0
    .globl _rml_hud_default
_rml_hud_default:
    .incbin "../profiles/en-1.108/hud.txt"
    .byte 0
/* Comic Relief (OFL 1.1, fonts/ComicRelief-OFL.txt): metric-compatible Comic Sans MS stand-in for painted labels
   where the system has no Comic Sans (Wine / Proton / Steam Deck) — core/label.c. */
    .globl _rml_font_comicrelief
_rml_font_comicrelief:
    .incbin "fonts/ComicRelief.ttf"
    .globl _rml_font_comicrelief_end
_rml_font_comicrelief_end:
    .globl _rml_font_comicrelief_bold
_rml_font_comicrelief_bold:
    .incbin "fonts/ComicRelief-Bold.ttf"
    .globl _rml_font_comicrelief_bold_end
_rml_font_comicrelief_bold_end:
