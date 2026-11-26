/**
 * Copyright (C) 2015 Patrick Mours. All rights reserved.
 * License: https://github.com/crosire/d3d8to9#license
 */

#include "d3dx9.hpp"
#include "d3d8to9.hpp"

PFN_D3DXAssembleShader D3DXAssembleShader = nullptr;
PFN_D3DXDisassembleShader D3DXDisassembleShader = nullptr;
PFN_D3DXLoadSurfaceFromSurface D3DXLoadSurfaceFromSurface = nullptr;

#ifndef D3D8TO9NOLOG
 // Very simple logging for the purpose of debugging only.
std::ofstream LOG;
#endif

// RML PATCH (see PATCHES.md): the Validate*/DebugSetMute exports and the Direct3DCreate8 export are gone (the
// loader owns d3d8.dll's exports).  The entry takes a ready IDirect3D9 (the loader's shim) and loads D3DX lazily
// and silently: Recettear is fixed-function, D3DX9 only backs shader assembly and CopyRects into sysmem.
extern "C" int d3d8to9_have_d3dx(void) { return D3DXAssembleShader != nullptr && D3DXLoadSurfaceFromSurface != nullptr; }
extern "C" IDirect3D8 *d3d8to9_create(IDirect3D9 *d3d)
{
	if (d3d == nullptr)
		return nullptr;
	if (!D3DXAssembleShader || !D3DXDisassembleShader || !D3DXLoadSurfaceFromSurface)
	{
		const HMODULE module = LoadLibrary(TEXT("d3dx9_43.dll"));
		if (module != nullptr)
		{
			D3DXAssembleShader = reinterpret_cast<PFN_D3DXAssembleShader>(GetProcAddress(module, "D3DXAssembleShader"));
			D3DXDisassembleShader = reinterpret_cast<PFN_D3DXDisassembleShader>(GetProcAddress(module, "D3DXDisassembleShader"));
			D3DXLoadSurfaceFromSurface = reinterpret_cast<PFN_D3DXLoadSurfaceFromSurface>(GetProcAddress(module, "D3DXLoadSurfaceFromSurface"));
		}
	}
	return new Direct3D8(d3d);
}
