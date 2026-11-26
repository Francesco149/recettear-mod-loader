# core/Makefile — the Recettear Mod Loader host (proxy d3d8.dll) + its LuaJIT runtime.
#
#   nix develop --command make -C core        # -> ../build/d3d8.dll
#
# Stage 1: LuaJIT copied from $(LUAJIT_SRC) into ../build/luajit and cross-built (i686 Windows, JIT
# off, FFI on; a 32-bit host cc for buildvm).  Stage 2: the host C -> d3d8.dll.  -static*: the game's
# DLL search path has no libgcc_s.

CC   := i686-w64-mingw32-gcc
OUT  ?= ../build/d3d8.dll
OBJ  := obj

LJ_SRC ?= $(LUAJIT_SRC)
LJ_DIR := ../build/luajit
LJ_LIB := $(LJ_DIR)/src/libluajit.a
LJ_INC := $(LJ_DIR)/src
LJ_HOSTCC ?= $(LUAJIT_HOST_CC)

CSRC    := loader.c d3d8_wrap.c edition.c lua_host.c mem.c game_bindings.c executor.c config.c hooks.c \
           native_bridge.c crashlog.c devserver.c callsite.c input.c lockstep.c sym.c gen/recet_syms.c recet_bindings.c
MINHOOK := minhook/src/hook.c minhook/src/buffer.c minhook/src/trampoline.c \
           minhook/src/hde/hde32.c minhook/src/hde/hde64.c
COBJ    := $(addprefix $(OBJ)/, $(CSRC:.c=.o)) $(addprefix $(OBJ)/, $(notdir $(MINHOOK:.c=.o))) $(OBJ)/embed.o
LUASRC  := $(wildcard lua/*.lua)

CFLAGS  := -O2 -Wall -Wextra -I. -I$(OBJ) -I$(LJ_INC) -Iminhook/include -DDIRECT3D_VERSION=0x0800
LDFLAGS := -shared -static -static-libgcc -s -Wl,--kill-at -Wl,--enable-stdcall-fixup
LIBS    := $(LJ_LIB) -lkernel32 -luser32 -lgdi32 -lws2_32 -ldxguid -luuid

.PHONY: all clean clean-luajit
all: $(OUT)

$(OUT): $(COBJ) d3d8.def
	@mkdir -p $(dir $@)
	$(CC) $(LDFLAGS) -o $@ $(COBJ) d3d8.def $(LIBS)
	@echo "  built $@"

$(OBJ)/d3d8_fwd.h: ../tools/gen_d3d8_fwd.py
	@mkdir -p $(OBJ)
	python3 ../tools/gen_d3d8_fwd.py auto > $@

$(OBJ)/d3d8_wrap.o: $(OBJ)/d3d8_fwd.h

$(OBJ)/%.o: %.c loader_internal.h $(LJ_LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ)/embed.o: embed.S $(LUASRC)
	@mkdir -p $(OBJ)
	$(CC) -c embed.S -o $@

$(OBJ)/%.o: minhook/src/%.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -c $< -o $@
$(OBJ)/%.o: minhook/src/hde/%.c
	@mkdir -p $(OBJ)
	$(CC) $(CFLAGS) -c $< -o $@

$(LJ_LIB):
	@mkdir -p $(dir $(LJ_DIR))
	@if [ ! -e $(LJ_DIR)/Makefile ]; then \
	    echo "  staging LuaJIT source -> $(LJ_DIR)"; \
	    rm -rf $(LJ_DIR); cp -r $(LJ_SRC) $(LJ_DIR); chmod -R u+w $(LJ_DIR); \
	fi
	$(MAKE) -C $(LJ_DIR)/src libluajit.a HOST_CC="$(LJ_HOSTCC)" CROSS=i686-w64-mingw32- \
	    TARGET_SYS=Windows BUILDMODE=static XCFLAGS="-DLUAJIT_DISABLE_JIT"

clean:
	rm -rf $(OBJ) $(OUT)

clean-luajit:
	rm -rf $(LJ_DIR)
