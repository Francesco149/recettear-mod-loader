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
