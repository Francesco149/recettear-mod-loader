# tools/librecolor — core/recolor.c + core/imgfile.c as a host shared library for the authoring tools
# (../recettear-mods/tools/wardrobe/wardrobe.py loads it with ctypes): the same code the loader runs.
#   make -C tools/librecolor     -> build/librecolor.so
OUT := ../../build/librecolor.so
SRC := ../../core/recolor.c ../../core/imgfile.c
$(OUT): $(SRC) ../../core/recolor.h ../../core/imgfile.h
	@mkdir -p $(dir $@)
	gcc -O2 -Wall -Wextra -shared -fPIC -o $@ $(SRC) -lm
