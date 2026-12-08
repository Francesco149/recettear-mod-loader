# core/Makefile — the Recettear Mod Loader host (proxy d3d8.dll) + its LuaJIT runtime.
#
#   nix develop --command make -C core        # -> ../build/d3d8.dll
#
# Stage 1: LuaJIT copied from $(LUAJIT_SRC) into ../build/luajit and cross-built (i686 Windows, JIT
# off, FFI on; a 32-bit host cc for buildvm).  Stage 2: the host C -> d3d8.dll.  -static*: the game's
# DLL search path has no libgcc_s.

CC   := i686-w64-mingw32-gcc
CXX  := i686-w64-mingw32-g++
OUT  ?= ../build/d3d8.dll
OBJ  := obj

LJ_SRC ?= $(LUAJIT_SRC)
LJ_DIR := ../build/luajit
LJ_LIB := $(LJ_DIR)/src/libluajit.a
LJ_INC := $(LJ_DIR)/src
LJ_HOSTCC ?= $(LUAJIT_HOST_CC)

CSRC    := media.c loader.c d3d8_wrap.c edition.c lua_host.c mem.c game_bindings.c executor.c config.c hooks.c \
           native_bridge.c crashlog.c devserver.c callsite.c input.c lockstep.c sym.c gen/recet_syms.c recet_bindings.c \
           gfx.c d3d9_shim.c wide.c assets.c imgfile.c recolor.c interp.c pace.c label.c bgmloop.c setup.c widebg.c proc.c bootui.c
# backend=d3d9: vendored d3d8to9 (d3d8to9/PATCHES.md) + the ImGui dev overlay (DX9 + Win32 backends)
D89SRC  := $(wildcard d3d8to9/*.cpp)
IMGUI   ?= $(IMGUI_DIR)
IMSRC   := imgui.cpp imgui_draw.cpp imgui_tables.cpp imgui_widgets.cpp backends/imgui_impl_dx9.cpp backends/imgui_impl_win32.cpp
CXXOBJ  := $(addprefix $(OBJ)/d89_, $(notdir $(D89SRC:.cpp=.o))) $(addprefix $(OBJ)/im_, $(notdir $(IMSRC:.cpp=.o))) \
           $(OBJ)/overlay.o $(OBJ)/ui_imgui.o
MINHOOK := minhook/src/hook.c minhook/src/buffer.c minhook/src/trampoline.c \
           minhook/src/hde/hde32.c minhook/src/hde/hde64.c
COBJ    := $(addprefix $(OBJ)/, $(CSRC:.c=.o)) $(addprefix $(OBJ)/, $(notdir $(MINHOOK:.c=.o))) $(OBJ)/embed.o $(CXXOBJ)
LUASRC  := $(wildcard lua/*.lua)

CFLAGS  := -O2 -Wall -Wextra -I. -I$(OBJ) -I$(LJ_INC) -Iminhook/include -DDIRECT3D_VERSION=0x0800
CXXFLAGS := -O2 -std=c++17 -I. -I$(OBJ) -I$(IMGUI) -DD3D8TO9NOLOG -DNOMINMAX -DIMGUI_DISABLE_OBSOLETE_FUNCTIONS
LDFLAGS := -shared -static -static-libgcc -static-libstdc++ -s -Wl,--kill-at -Wl,--enable-stdcall-fixup
LIBS    := $(LJ_LIB) -lkernel32 -luser32 -lgdi32 -lws2_32 -ldxguid -luuid -ld3d9 -ldwmapi -limm32 -lole32

.PHONY: all clean clean-luajit
all: $(OUT)

$(OUT): $(COBJ) d3d8.def
	@mkdir -p $(dir $@)
	$(CXX) $(LDFLAGS) -o $@ $(COBJ) d3d8.def $(LIBS)
	@echo "  built $@"

$(OBJ)/d3d8_fwd.h: ../tools/gen_d3d8_fwd.py
	@mkdir -p $(OBJ)
	python3 ../tools/gen_d3d8_fwd.py auto > $@

$(OBJ)/d3d8_wrap.o: $(OBJ)/d3d8_fwd.h

$(OBJ)/d3d9_fwd.h: ../tools/gen_d3d8_fwd.py
	@mkdir -p $(OBJ)
	python3 ../tools/gen_d3d8_fwd.py d3d9 auto > $@

$(OBJ)/d3d9_shim.o: $(OBJ)/d3d9_fwd.h

$(OBJ)/d89_%.o: d3d8to9/%.cpp $(wildcard d3d8to9/*.hpp)
	@mkdir -p $(OBJ)
	$(CXX) $(CXXFLAGS) -w -c $< -o $@
$(OBJ)/im_%.o: $(IMGUI)/%.cpp
	@mkdir -p $(OBJ)
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(OBJ)/im_%.o: $(IMGUI)/backends/%.cpp
	@mkdir -p $(OBJ)
	$(CXX) $(CXXFLAGS) -c $< -o $@
$(OBJ)/overlay.o: overlay.cpp overlay.h gfx.h ui_imgui.h loader_internal.h
	@mkdir -p $(OBJ)
	$(CXX) $(CXXFLAGS) -Wall -c $< -o $@
$(OBJ)/ui_imgui.o: ui_imgui.cpp ui_imgui.h overlay.h lua_host.h
	@mkdir -p $(OBJ)
	$(CXX) $(CXXFLAGS) -I$(LJ_INC) -Wall -c $< -o $@

# interp.c keeps QPC-ms doubles (~1e8): x87 math would run at the 24-bit precision D3D leaves after CreateDevice /
# Reset without FPU_PRESERVE (openrecet quirk §138) — 16–32 ms steps, measured (S10.2).  SSE2 math ignores the x87 CW.
$(OBJ)/interp.o: CFLAGS += -msse2 -mfpmath=sse
$(OBJ)/pace.o: CFLAGS += -msse2 -mfpmath=sse
# the overlay's timers too: D3D's Reset leaves x87 at 24 bits, and QPC-ms doubles then round to 16-32 ms
$(OBJ)/overlay.o: CXXFLAGS += -msse2 -mfpmath=sse

$(OBJ)/%.o: %.c loader_internal.h $(LJ_LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ)/embed.o: embed.S $(LUASRC) ../profiles/en-1.108/hud.txt fonts/ComicRelief.ttf fonts/ComicRelief-Bold.ttf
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
