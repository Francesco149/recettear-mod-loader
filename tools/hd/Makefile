# tools/hd — rml-hd (the HD texture pack builder): `make` = the Linux build (tests on maximus), `make win` = the
# shipped x86_64 Windows exe.  Static: no runtime DLLs beside it.
SRC := rml_hd.c vendor/bmp_lzw.c
CFLAGS := -O2 -Wall -Wno-unused-function -Ivendor
all: ../../build/hd/rml-hd
win: ../../build/hd/rml-hd.exe
../../build/hd/rml-hd: $(SRC) vendor/*.h
	@mkdir -p $(dir $@)
	gcc $(CFLAGS) -o $@ $(SRC) -lm
../../build/hd/rml-hd.exe: $(SRC) vendor/*.h
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc $(CFLAGS) -static -s -o $@ $(SRC) -lm
.PHONY: all win
