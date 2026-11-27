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
    .globl _rml_hud_default
_rml_hud_default:
    .incbin "../profiles/en-1.108/hud.txt"
    .byte 0
