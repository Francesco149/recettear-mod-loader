# d3d8to9 — vendored

Upstream: https://github.com/crosire/d3d8to9 at `3017d01f15d6f6918886fa2bcaea869cf8987341` (2026-11-21), BSD-2
(`LICENSE.md`). `source/*` copied flat. Built with `D3D8TO9NOLOG` (no `d3d8.log`).

Local patches (keep this list exact; re-apply on a sync):

| file | change |
|---|---|
| `d3d8to9.cpp` | `ValidatePixelShader` / `ValidateVertexShader` / `DebugSetMute` / `Direct3DCreate8` removed; new `extern "C" IDirect3D8 *d3d8to9_create(IDirect3D9 *)` — takes the loader's D3D9 shim, loads `d3dx9_43.dll` lazily with no MessageBox / browser launch ; `extern "C" int d3d8to9_have_d3dx(void)` (logged by the loader) |
