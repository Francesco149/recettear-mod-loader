#!/usr/bin/env python3
"""gen_d3d8_fwd.py — C forwarder thunks + vtables for the d3d8 proxy (core/d3d8_wrap.c) and the d3d9 shim
(core/d3d9_shim.c) — `d3d9` as the first argument selects the second.

Forked from ../openrecet/tools/trace_studio_v3/proxy/gen_forwarders.py (census counters dropped). Parses the
mingw d3d8.h DECLARE_INTERFACE_ blocks; every method not in CUSTOM becomes `fwd_<Iface>_<Name>` (swap the
wrapper for ->real and tail-call); CUSTOM methods point at hand-written `my_<Iface>_<Name>`.

  gen_d3d8_fwd.py [d3d8.h|auto] > obj/d3d8_fwd.h
  gen_d3d8_fwd.py d3d9 [d3d9.h|auto] > obj/d3d9_fwd.h
"""
import re, subprocess, sys

CUSTOM9 = {
    "IDirect3D9": ("WrapD3D9", {"QueryInterface", "AddRef", "Release", "CreateDevice"}),
    "IDirect3DDevice9": ("WrapDev9", {"QueryInterface", "AddRef", "Release", "GetDirect3D", "Present", "Reset",
                                      "GetBackBuffer", "TestCooperativeLevel"}),
}
# d3d9 device methods the frame recorder (core/interp.c) captures: name -> {arg index: blob size expression}.
# Every other pointer arg of a recorded method must be a COM interface (AddRef'd while a frame holds it).
REC9 = {
    "UpdateSurface": {1: "sizeof(RECT)", 3: "sizeof(POINT)"}, "UpdateTexture": {},
    "StretchRect": {1: "sizeof(RECT)", 3: "sizeof(RECT)"}, "ColorFill": {1: "sizeof(RECT)"},
    "SetRenderTarget": {}, "SetDepthStencilSurface": {}, "BeginScene": {}, "EndScene": {},
    "Clear": {1: "a0 * sizeof(D3DRECT)"},
    "SetTransform": {1: "sizeof(D3DMATRIX)"}, "MultiplyTransform": {1: "sizeof(D3DMATRIX)"},
    "SetViewport": {0: "sizeof(D3DVIEWPORT9)"}, "SetMaterial": {0: "sizeof(D3DMATERIAL9)"},
    "SetLight": {1: "sizeof(D3DLIGHT9)"}, "LightEnable": {}, "SetClipPlane": {1: "4 * sizeof(float)"},
    "SetRenderState": {}, "SetClipStatus": {0: "sizeof(D3DCLIPSTATUS9)"}, "SetTexture": {},
    "SetTextureStageState": {}, "SetSamplerState": {}, "SetPaletteEntries": {1: "256 * sizeof(PALETTEENTRY)"},
    "SetCurrentTexturePalette": {}, "SetScissorRect": {0: "sizeof(RECT)"}, "SetSoftwareVertexProcessing": {},
    "SetNPatchMode": {}, "DrawPrimitive": {}, "DrawIndexedPrimitive": {},
    "DrawPrimitiveUP": {2: "irec_vcount(a0, a1) * a3"},
    "DrawIndexedPrimitiveUP": {4: "irec_vcount(a0, a3) * (a5 == D3DFMT_INDEX32 ? 4 : 2)", 6: "(a1 + a2) * a7"},
    "SetVertexDeclaration": {}, "SetFVF": {}, "SetVertexShader": {},
    "SetVertexShaderConstantF": {1: "a2 * 16"}, "SetVertexShaderConstantI": {1: "a2 * 16"},
    "SetVertexShaderConstantB": {1: "a2 * 4"}, "SetStreamSource": {}, "SetStreamSourceFreq": {}, "SetIndices": {},
    "SetPixelShader": {}, "SetPixelShaderConstantF": {1: "a2 * 16"}, "SetPixelShaderConstantI": {1: "a2 * 16"},
    "SetPixelShaderConstantB": {1: "a2 * 4"},
}
# d3d9 device methods the recorder only counts (a frame that uses them may not replay faithfully)
NOTE9 = {"GetRenderTargetData", "GetFrontBufferData", "ProcessVertices", "DrawRectPatch", "DrawTriPatch",
         "CreateStateBlock", "BeginStateBlock", "EndStateBlock", "SetGammaRamp", "EvictManagedResources"}

CUSTOM = {
    "IDirect3D8": ("WrapD3D", {"QueryInterface", "AddRef", "Release", "CreateDevice"}),
    "IDirect3DDevice8": ("WrapDev", {"QueryInterface", "AddRef", "Release", "GetDirect3D", "Present", "Reset",
                                      "SetVertexShader", "SetRenderTarget", "SetTexture", "DrawPrimitive",
                                      "DrawIndexedPrimitive", "DrawPrimitiveUP", "DrawIndexedPrimitiveUP",
                                      "CreateTexture", "BeginScene"}),
}

def split_top(s):
    out, depth, cur = [], 0, ""
    for c in s:
        if c in "([<": depth += 1
        elif c in ")]>": depth -= 1
        if c == "," and depth == 0:
            out.append(cur); cur = ""
        else:
            cur += c
    if cur.strip(): out.append(cur)
    return out

def parse_iface(text, iface):
    m = re.search(r"DECLARE_INTERFACE_IID_\(\s*" + re.escape(iface) + r"\s*,.*?\{(.*?)\n\s*\};", text, re.S)
    if not m: raise SystemExit(f"interface {iface} not found")
    region = re.sub(r"\s*\n\s*", " ", m.group(1))
    pat = re.compile(r"STDMETHOD_\(\s*([^,]+?)\s*,\s*(\w+)\s*\)\s*\(([^()]*)\)|STDMETHOD\(\s*(\w+)\s*\)\s*\(([^()]*)\)")
    methods = []
    for mm in pat.finditer(region):
        if mm.group(2) is not None: ret, name, args = mm.group(1).strip(), mm.group(2), mm.group(3)
        else: ret, name, args = "HRESULT", mm.group(4), mm.group(5)
        args = re.sub(r"^\s*THIS_?\s*", "", args.strip())
        types = []
        for p in split_top(args) if args else []:
            p = p.strip()
            if p in ("void", ""): continue
            types.append(re.sub(r"(\w+)\s*$", "", p).strip() or p)
        methods.append((ret, name, types))
    return methods

def find_header(name="d3d8.h"):
    r = subprocess.run(["i686-w64-mingw32-gcc", "-xc", "-E", "-M", "-"], input=f"#include <{name}>\n",
                       capture_output=True, text=True)
    for tok in r.stdout.replace("\\\n", " ").split():
        if tok.endswith(name): return tok
    raise SystemExit(f"{name} not found via i686-w64-mingw32-gcc")

def main():
    args = sys.argv[1:]
    table, name = CUSTOM, "d3d8.h"
    if args and args[0] == "d3d9": table, name = CUSTOM9, "d3d9.h"; args = args[1:]
    hdr = args[0] if args and args[0] != "auto" else find_header(name)
    text = open(hdr).read()
    out = ["/* GENERATED by tools/gen_d3d8_fwd.py — do not edit. */"]
    for iface, (wrap, custom) in table.items():
        methods = parse_iface(text, iface)
        rec = iface == "IDirect3DDevice9"
        if rec:
            out.append("enum {")
            out += [f"    IREC_{n} = {i}," for i, (_, n, _) in enumerate(methods)]
            out.append("    IREC_NMETHODS };")
            out.append("static const char *const g_irec_names[] = {" + ", ".join(f'"{n}"' for _, n, _ in methods) + "};")
        for idx, (ret, name, types) in enumerate(methods):
            if name in custom: continue
            pre = ""
            if rec and name in REC9:
                blobs, items = REC9[name], []
                for i, t in enumerate(types):
                    if i in blobs: items.append(f"IREC_B(a{i}, {blobs[i]})")
                    elif "*" in t:
                        if not re.match(r"^(const\s+)?IDirect3D\w+9\s*\*$", t.strip()):
                            raise SystemExit(f"REC9 {name}: pointer arg {i} ({t}) has no blob size")
                        items.append(f"IREC_C(a{i})")
                    elif t.strip() == "float": items.append(f"IREC_F(a{i})")
                    else: items.append(f"IREC_V(a{i})")
                arr = ", ".join(items) if items else "IREC_V(0)"
                pre = f"if (g_irec_on) {{ IrecArg A[] = {{ {arr} }}; irec_call({idx}, {len(types)}, A); }} "
            elif rec and name in NOTE9:
                pre = f"if (g_irec_on) irec_note({idx}); "
            params = ", ".join(f"{t} a{i}" for i, t in enumerate(types))
            call = ", ".join(f"a{i}" for i in range(len(types)))
            sig = f"{iface} *This" + (", " + params if params else "")
            body = f"w->real->lpVtbl->{name}(w->real" + (", " + call if call else "") + ")"
            rk = "" if ret.strip() == "void" else "return "
            out.append(f"static {ret} STDMETHODCALLTYPE fwd_{iface}_{name}({sig}) {{ {wrap} *w = ({wrap} *)This; {pre}{rk}{body}; }}")
        out.append(f"static const {iface}Vtbl g_{iface}_vt = {{")
        out += [f"    {'my' if n in custom else 'fwd'}_{iface}_{n}," for _, n, _ in methods]
        out.append("};")
    print("\n".join(out))

if __name__ == "__main__":
    main()
