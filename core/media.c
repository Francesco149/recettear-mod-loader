// core/media.c — mod.media (API 1.20): compressed audio → a WAV file Recettear's DirectMusic can load, through the
// system's own Media Foundation (WMA, MP3, AAC, … whatever codecs Windows has).  mfplat / mfreadwrite are loaded on
// first use (never imported: a Windows without Media Foundation still boots the loader); under wine they exist but
// usually lack the WMA decoder — the call then fails cleanly and the mod keeps its fallback.  Any thread (setup.lua
// runs before the device).
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <d3d9.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <stdio.h>
#include <stdint.h>

#include "loader_internal.h"
#include "lua.h"
#include "lauxlib.h"

typedef HRESULT (WINAPI *startup_fn)(ULONG, DWORD);
typedef HRESULT (WINAPI *shutdown_fn)(void);
typedef HRESULT (WINAPI *mktype_fn)(IMFMediaType **);
typedef HRESULT (WINAPI *wfx_fn)(IMFMediaType *, WAVEFORMATEX **, UINT32 *, UINT32);
typedef HRESULT (WINAPI *reader_fn)(LPCWSTR, IMFAttributes *, IMFSourceReader **);

static struct { int tried, ok; startup_fn startup; shutdown_fn shutdown; mktype_fn mktype; wfx_fn wfx; reader_fn reader; } g;

static int mf_load(void) {
    if (g.tried) return g.ok;
    g.tried = 1;
    HMODULE plat = LoadLibraryA("mfplat.dll"), rw = LoadLibraryA("mfreadwrite.dll");
    if (!plat || !rw) return 0;
    g.startup = (startup_fn)GetProcAddress(plat, "MFStartup");
    g.shutdown = (shutdown_fn)GetProcAddress(plat, "MFShutdown");
    g.mktype = (mktype_fn)GetProcAddress(plat, "MFCreateMediaType");
    g.wfx = (wfx_fn)GetProcAddress(plat, "MFCreateWaveFormatExFromMFMediaType");
    g.reader = (reader_fn)GetProcAddress(rw, "MFCreateSourceReaderFromURL");
    g.ok = g.startup && g.shutdown && g.mktype && g.wfx && g.reader;
    return g.ok;
}

static void put32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); }
static void put16(FILE *f, uint16_t v) { fwrite(&v, 2, 1, f); }

// 0 = ok, else a reason in err
static int to_wav(const char *src, const char *dst, char *err, size_t n) {
    if (!mf_load()) { snprintf(err, n, "Media Foundation not available"); return -1; }
    HRESULT hr = g.startup(MF_VERSION, MFSTARTUP_LITE);
    if (FAILED(hr)) { snprintf(err, n, "MFStartup 0x%08lx", (unsigned long)hr); return -1; }
    WCHAR wsrc[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, src, -1, wsrc, MAX_PATH);
    IMFSourceReader *rd = NULL;
    IMFMediaType *want = NULL, *got = NULL;
    WAVEFORMATEX *wf = NULL;
    FILE *f = NULL;
    int rc = -1;
    uint32_t bytes = 0;
    hr = g.reader(wsrc, NULL, &rd);
    if (FAILED(hr)) { snprintf(err, n, "open 0x%08lx", (unsigned long)hr); goto out; }
    IMFSourceReader_SetStreamSelection(rd, (DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    IMFSourceReader_SetStreamSelection(rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
    if (FAILED(g.mktype(&want))) { snprintf(err, n, "media type"); goto out; }
    IMFMediaType_SetGUID(want, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(want, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
    IMFMediaType_SetUINT32(want, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    hr = IMFSourceReader_SetCurrentMediaType(rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, want);
    if (FAILED(hr)) { snprintf(err, n, "no decoder for this file (0x%08lx)", (unsigned long)hr); goto out; }
    if (FAILED(IMFSourceReader_GetCurrentMediaType(rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &got))) { snprintf(err, n, "output type"); goto out; }
    UINT32 wfn = 0;
    if (FAILED(g.wfx(got, &wf, &wfn, 0)) || !wf) { snprintf(err, n, "wave format"); goto out; }
    f = fopen(dst, "wb");
    if (!f) { snprintf(err, n, "cannot write %s", dst); goto out; }
    fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, f);           // sizes patched at the end
    put32(f, 16); put16(f, 1); put16(f, wf->nChannels); put32(f, wf->nSamplesPerSec); put32(f, wf->nAvgBytesPerSec);
    put16(f, wf->nBlockAlign); put16(f, wf->wBitsPerSample);
    fwrite("data\0\0\0\0", 1, 8, f);
    for (;;) {
        DWORD flags = 0;
        IMFSample *s = NULL;
        hr = IMFSourceReader_ReadSample(rd, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL, &s);
        if (FAILED(hr)) { snprintf(err, n, "decode 0x%08lx", (unsigned long)hr); goto out; }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { if (s) IMFSample_Release(s); break; }
        if (!s) continue;
        IMFMediaBuffer *b = NULL;
        if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(s, &b))) {
            BYTE *p = NULL; DWORD len = 0;
            if (SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, &len))) {
                fwrite(p, 1, len, f);
                bytes += len;
                IMFMediaBuffer_Unlock(b);
            }
            IMFMediaBuffer_Release(b);
        }
        IMFSample_Release(s);
    }
    if (!bytes) { snprintf(err, n, "no audio decoded"); goto out; }
    fseek(f, 4, SEEK_SET); put32(f, 36 + bytes);
    fseek(f, 40, SEEK_SET); put32(f, bytes);
    rc = 0;
out:
    if (f) { fclose(f); if (rc) remove(dst); }
    if (wf) CoTaskMemFree(wf);
    if (got) IMFMediaType_Release(got);
    if (want) IMFMediaType_Release(want);
    if (rd) IMFSourceReader_Release(rd);
    g.shutdown();
    return rc;
}

// mod.media.to_wav(src, dst) → true | nil, err: decode an audio file to 16-bit PCM WAV (Media Foundation)
static int l_to_wav(lua_State *L) {
    char err[200] = "";
    const char *src = luaL_checkstring(L, 1), *dst = luaL_checkstring(L, 2);
    HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    int rc = to_wav(src, dst, err, sizeof err);
    if (SUCCEEDED(co)) CoUninitialize();
    if (rc) { ml_log("[media] %s: %s", src, err); lua_pushnil(L); lua_pushstring(L, err); return 2; }
    lua_pushboolean(L, 1);
    return 1;
}
// mod.media.available() → Media Foundation's DLLs could be loaded (decoders may still be missing)
static int l_available(lua_State *L) { lua_pushboolean(L, mf_load()); return 1; }

void media_push_lua(lua_State *L) {
    lua_newtable(L);
    lua_pushcfunction(L, l_to_wav);    lua_setfield(L, -2, "to_wav");
    lua_pushcfunction(L, l_available); lua_setfield(L, -2, "available");
}
