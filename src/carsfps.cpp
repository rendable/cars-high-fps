// d3d9.dll for Disney Pixar Cars (2006, Steam): high frame rate with real
// in-between pictures. Drop-in: no game file is edited.
//   * lets the game redraw more often while it still updates at 29.97 Hz
//   * moves camera, objects and car shapes between those updates
//   * F8 smoothing on/off, F9 frame counter (white = shown, green = different)
// Settings are read from CarsFPS.ini next to this file.
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include "interp.h"
#include "vbuf.h"
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "user32.lib")

static HMODULE g_self;
static char g_folder[MAX_PATH];
static float g_interval = 1.0f / 60;
static int g_requestedFps;  // 0 = the monitor's refresh rate
static bool g_counter;

static void Note(const char* text) {
    char path[MAX_PATH];
    sprintf_s(path, "%sCarsFPS.log", g_folder);
    FILE* f = nullptr;
    if (!fopen_s(&f, path, "a")) { fprintf(f, "%s\n", text); fclose(f); }
}

// ---- frame rate ------------------------------------------------------------
// The main loop asks a scheduler what to do: above zero means run an update,
// below zero means show a picture, zero means wait. This adds "show a picture"
// often enough to reach the wanted rate, and leaves the updates alone.
typedef float(__fastcall* SchedulerFn)(BYTE* self);
static SchedulerFn o_Scheduler = (SchedulerFn)0x58A6C0;

static float __fastcall Scheduler(BYTE* self) {
    static bool started;
    static float last;
    float result = o_Scheduler(self);
    if (result != result) return result;
    if (result > 0) { started = true; return result; }
    if (*(DWORD*)(self + 0x28) || !started) return 0;
    float now = *(float*)(self + 0x40);
    float since = now - last;
    if (since < 0) since += 1.0f;
    if (since < g_interval) return 0;
    last = now;
    return -1;
}

static void PatchGame() {
    BYTE* call = (BYTE*)0x58C225;
    MEMORY_BASIC_INFORMATION info;
    bool known = VirtualQuery(call, &info, sizeof info) && info.State == MEM_COMMIT && call[0] == 0xE8 &&
                 call + 5 + *(INT32*)(call + 1) == (BYTE*)0x58A6C0;
    if (!known) { Note("This game version is not recognised; the frame rate was left alone."); return; }
    DWORD old;
    VirtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &old);
    *(INT32*)(call + 1) = (INT32)((BYTE*)&Scheduler - (call + 5));
    VirtualProtect(call, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), call, 5);
}

static void ReadSettings() {
    char ini[MAX_PATH];
    sprintf_s(ini, "%sCarsFPS.ini", g_folder);
    g_requestedFps = GetPrivateProfileIntA("CarsFPS", "FPS", 0, ini);
    g_counter = GetPrivateProfileIntA("CarsFPS", "Counter", 0, ini) != 0;
    int fps = g_requestedFps;
    if (fps <= 0) {
        DEVMODEA mode = {};
        mode.dmSize = sizeof mode;
        fps = EnumDisplaySettingsA(nullptr, ENUM_CURRENT_SETTINGS, &mode) ? (int)mode.dmDisplayFrequency : 60;
    }
    if (fps < 30) fps = 30;
    if (fps > 1000) fps = 1000;
    g_interval = 1.0f / fps;
}

// ---- drawing ---------------------------------------------------------------
typedef IDirect3D9*(WINAPI* Create9Fn)(UINT);
typedef HRESULT(WINAPI* CreateDeviceFn)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
typedef HRESULT(WINAPI* PresentFn)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
typedef HRESULT(WINAPI* CreateVBFn)(IDirect3DDevice9*, UINT, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9**, HANDLE*);
typedef HRESULT(WINAPI* SetRTFn)(IDirect3DDevice9*, DWORD, IDirect3DSurface9*);
typedef HRESULT(WINAPI* SetTransformFn)(IDirect3DDevice9*, D3DTRANSFORMSTATETYPE, const D3DMATRIX*);
typedef HRESULT(WINAPI* SetTextureFn)(IDirect3DDevice9*, DWORD, IDirect3DBaseTexture9*);
typedef HRESULT(WINAPI* DPFn)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT(WINAPI* DIPFn)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
typedef HRESULT(WINAPI* DPUPFn)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, const void*, UINT);
typedef HRESULT(WINAPI* DIPUPFn)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT);
typedef HRESULT(WINAPI* SetStreamFn)(IDirect3DDevice9*, UINT, IDirect3DVertexBuffer9*, UINT, UINT);
typedef HRESULT(WINAPI* SetIndicesFn)(IDirect3DDevice9*, IDirect3DIndexBuffer9*);

static CreateDeviceFn o_CreateDevice;
static PresentFn o_Present;
static CreateVBFn o_CreateVB;
static SetRTFn o_SetRT;
static HRESULT(WINAPI* o_Clear)(IDirect3DDevice9*, DWORD, const D3DRECT*, DWORD, D3DCOLOR, float, DWORD);
static SetTransformFn o_SetTransform;
static SetTextureFn o_SetTexture;
static DPFn o_DP;
static DIPFn o_DIP;
static DPUPFn o_DPUP;
static DIPUPFn o_DIPUP;
static SetStreamFn o_SetStream;
static SetIndicesFn o_SetIndices;

// State that identifies what is being drawn, and the matrices as the game set them.
static struct { const void *vb, *ib, *tex, *target; UINT stride, offset; } g_bound;
static D3DMATRIX g_world, g_view, g_proj;
static unsigned g_drawsSincePresent, g_hash, g_lastHash;
static unsigned g_fpsShown, g_fpsNew, g_accShown, g_accNew;
static DWORD g_fpsStart;
static UINT g_width = 640, g_height = 480;

static void Mix(const void* data, size_t n) {
    if (!g_counter) return;
    for (const unsigned char* p = (const unsigned char*)data; n--; p++) g_hash = (g_hash ^ *p) * 16777619u;
}
static UINT Verts(D3DPRIMITIVETYPE t, UINT n) {
    switch (t) { case D3DPT_POINTLIST: return n; case D3DPT_LINELIST: return n * 2; case D3DPT_LINESTRIP: return n + 1;
                 case D3DPT_TRIANGLELIST: return n * 3; default: return n + 2; }
}
static unsigned long long Key(const UINT* what, size_t count) {
    unsigned long long h = 1469598103934665603ull;
    for (size_t i = 0; i < count; i++) h = (h ^ what[i]) * 1099511628211ull;
    return h;
}

// Just before a draw: give the card this moment's camera, object and shape.
static void Place(IDirect3DDevice9* d, UINT a, UINT b, UINT c, UINT first = 0, UINT count = 0) {
    g_drawsSincePresent++;
    UINT camera[] = {(UINT)(size_t)g_bound.target, *(UINT*)&g_proj._11, *(UINT*)&g_proj._44};
    D3DMATRIX view = interp::Invert(interp::Resolve(Key(camera, 3), interp::Invert(g_view), true));
    UINT object[] = {(UINT)(size_t)g_bound.vb, (UINT)(size_t)g_bound.ib, (UINT)(size_t)g_bound.tex,
                     (UINT)(size_t)g_bound.target, g_bound.offset, g_bound.stride, a, b, c};
    D3DMATRIX world = interp::Resolve(Key(object, 9), g_world, false);
    UINT shape[] = {(UINT)(size_t)g_bound.tex, (UINT)(size_t)g_bound.target, g_bound.stride, b, c, count};
    vbuf::Prepare(g_bound.vb, g_bound.stride, g_bound.offset, first, count, Key(shape, 6));
    o_SetTransform(d, D3DTS_VIEW, &view);
    o_SetTransform(d, D3DTS_WORLD, &world);
    Mix(&view, sizeof view);
    Mix(&world, sizeof world);
}

// Frame counter drawn with rectangle Clears, so no game render state is touched.
static void Number(D3DRECT* r, int& n, unsigned value, int x, int y, int u) {
    static const unsigned char seg[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
    static const int box[7][4] = {{0,0,4,1}, {3,0,4,4}, {3,3,4,7}, {0,6,4,7}, {0,3,1,7}, {0,0,1,4}, {0,3,4,4}};
    if (value > 999) value = 999;
    int digits = value >= 100 ? 3 : value >= 10 ? 2 : 1;
    for (int i = digits - 1; i >= 0; i--, value /= 10)
        for (int s = 0; s < 7; s++)
            if (seg[value % 10] & (1 << s))
                r[n++] = {x + i * 6 * u + box[s][0] * u, y + box[s][1] * u, x + i * 6 * u + box[s][2] * u, y + box[s][3] * u};
}
static void DrawCounter(IDirect3DDevice9* d) {
    int u = g_height / 240 > 1 ? g_height / 240 : 1;
    D3DVIEWPORT9 old, full = {0, 0, g_width, g_height, 0.0f, 1.0f};
    d->GetViewport(&old);
    d->SetViewport(&full);
    D3DRECT back = {2 * u, 2 * u, 44 * u, 13 * u}, r[21];
    o_Clear(d, 1, &back, D3DCLEAR_TARGET, D3DCOLOR_XRGB(0, 0, 0), 1.0f, 0);
    int n = 0;
    Number(r, n, g_fpsShown, 4 * u, 4 * u, u);
    o_Clear(d, n, r, D3DCLEAR_TARGET, D3DCOLOR_XRGB(255, 255, 255), 1.0f, 0);
    n = 0;
    Number(r, n, g_fpsNew, 25 * u, 4 * u, u);
    o_Clear(d, n, r, D3DCLEAR_TARGET, D3DCOLOR_XRGB(0, 255, 0), 1.0f, 0);
    d->SetViewport(&old);
}

static bool Pressed(int key, bool& held) {
    bool down = (GetAsyncKeyState(key) & 0x8000) != 0, pressed = down && !held;
    held = down;
    return pressed;
}

static HRESULT WINAPI h_Present(IDirect3DDevice9* d, const RECT* a, const RECT* b, HWND w, const RGNDATA* r) {
    HRESULT hr = D3D_OK;
    // Nothing drawn since the last picture: showing the empty buffer would flicker
    // (loading screens), so it is skipped.
    if (g_drawsSincePresent) {
        g_accShown++;
        if (g_hash != g_lastHash) g_accNew++;
        g_lastHash = g_hash;
        g_hash = 2166136261u;
        g_drawsSincePresent = 0;
        if (g_counter) DrawCounter(d);
        hr = o_Present(d, a, b, w, r);
    }
    interp::EndFrame();
    vbuf::EndFrame();
    static bool smoothing, counter;
    if (Pressed(VK_F8, smoothing)) interp::enabled = !interp::enabled;
    if (Pressed(VK_F9, counter)) g_counter = !g_counter;
    DWORD now = GetTickCount();
    if (now - g_fpsStart >= 1000) {
        g_fpsShown = g_accShown; g_fpsNew = g_accNew; g_accShown = g_accNew = 0; g_fpsStart = now;
    }
    return hr;
}
static HRESULT WINAPI h_SetRT(IDirect3DDevice9* d, DWORD i, IDirect3DSurface9* s) { if (i == 0) g_bound.target = s; return o_SetRT(d, i, s); }
static HRESULT WINAPI h_SetTransform(IDirect3DDevice9* d, D3DTRANSFORMSTATETYPE t, const D3DMATRIX* m) {
    if (t == D3DTS_VIEW) g_view = *m;
    else if (t == D3DTS_PROJECTION) g_proj = *m;
    else if (t == D3DTS_WORLD) g_world = *m;
    return o_SetTransform(d, t, m);
}
static HRESULT WINAPI h_SetTexture(IDirect3DDevice9* d, DWORD stage, IDirect3DBaseTexture9* t) { if (stage == 0) g_bound.tex = t; return o_SetTexture(d, stage, t); }
static HRESULT WINAPI h_SetStream(IDirect3DDevice9* d, UINT n, IDirect3DVertexBuffer9* v, UINT off, UINT stride) {
    if (n == 0) { g_bound.vb = v; g_bound.offset = off; g_bound.stride = stride; }
    return o_SetStream(d, n, v, off, stride);
}
static HRESULT WINAPI h_SetIndices(IDirect3DDevice9* d, IDirect3DIndexBuffer9* i) { g_bound.ib = i; return o_SetIndices(d, i); }
static HRESULT WINAPI h_DP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT s, UINT n) { Place(d, t, s, n, s, Verts(t, n)); return o_DP(d, t, s, n); }
static HRESULT WINAPI h_DIP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, INT b, UINT mi, UINT nv, UINT si, UINT n) {
    Place(d, b, si, n, (UINT)(b + (INT)mi), nv);
    return o_DIP(d, t, b, mi, nv, si, n);
}
static HRESULT WINAPI h_DPUP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT n, const void* v, UINT st) {
    Mix(v, (size_t)Verts(t, n) * st);
    Place(d, t, n, st);
    return o_DPUP(d, t, n, v, st);
}
static HRESULT WINAPI h_DIPUP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT mi, UINT nv, UINT n, const void* i, D3DFORMAT f, const void* v, UINT st) {
    Place(d, t, n, nv);
    return o_DIPUP(d, t, mi, nv, n, i, f, v, st);
}

template <class F> static void Hook(void* obj, int index, void* mine, F& original) {
    void** slot = &(*(void***)obj)[index];
    if (*slot == mine) return;
    DWORD old;
    VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &old);
    original = (F)*slot;
    *slot = mine;
    VirtualProtect(slot, sizeof(void*), old, &old);
}

static HRESULT WINAPI h_CreateVB(IDirect3DDevice9* d, UINT len, DWORD usage, DWORD fvf, D3DPOOL pool, IDirect3DVertexBuffer9** out, HANDLE* shared) {
    HRESULT hr = o_CreateVB(d, len, usage, fvf, pool, out, shared);
    if (SUCCEEDED(hr)) {
        vbuf::Created(*out, len, usage, fvf);
        Hook(*out, 11, (void*)vbuf::h_Lock, vbuf::o_Lock);
        Hook(*out, 12, (void*)vbuf::h_Unlock, vbuf::o_Unlock);
    }
    return hr;
}

static HRESULT WINAPI h_CreateDevice(IDirect3D9* self, UINT a, D3DDEVTYPE t, HWND w, DWORD f, D3DPRESENT_PARAMETERS* p, IDirect3DDevice9** out) {
    HRESULT hr = o_CreateDevice(self, a, t, w, f, p, out);
    if (FAILED(hr)) return hr;
    IDirect3DDevice9* d = *out;
    D3DMATRIX identity = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    g_world = g_view = g_proj = identity;
    g_width = p->BackBufferWidth;
    g_height = p->BackBufferHeight;
    IDirect3DSurface9* back = nullptr;
    if (SUCCEEDED(d->GetRenderTarget(0, &back))) { g_bound.target = back; back->Release(); }
    Hook(d, 17, (void*)h_Present, o_Present);
    Hook(d, 26, (void*)h_CreateVB, o_CreateVB);
    Hook(d, 37, (void*)h_SetRT, o_SetRT);
    o_Clear = (decltype(o_Clear))(*(void***)d)[43];
    Hook(d, 44, (void*)h_SetTransform, o_SetTransform);
    Hook(d, 65, (void*)h_SetTexture, o_SetTexture);
    Hook(d, 81, (void*)h_DP, o_DP);
    Hook(d, 82, (void*)h_DIP, o_DIP);
    Hook(d, 83, (void*)h_DPUP, o_DPUP);
    Hook(d, 84, (void*)h_DIPUP, o_DIPUP);
    Hook(d, 100, (void*)h_SetStream, o_SetStream);
    Hook(d, 104, (void*)h_SetIndices, o_SetIndices);
    return hr;
}

// The next d3d9 in line: a wrapper the player renamed to d3d9_next.dll
// (dgVoodoo and the like), otherwise Windows' own.
static HMODULE Next() {
    char path[MAX_PATH];
    sprintf_s(path, "%sd3d9_next.dll", g_folder);
    HMODULE m = LoadLibraryA(path);
    if (m) return m;
    GetSystemDirectoryA(path, MAX_PATH);
    strcat_s(path, "\\d3d9.dll");
    return LoadLibraryA(path);
}

extern "C" IDirect3D9* WINAPI Proxy_Direct3DCreate9(UINT version) {
    static HMODULE next;
    if (!next) {
        GetModuleFileNameA(g_self, g_folder, MAX_PATH);
        char* slash = strrchr(g_folder, '\\');
        if (slash) slash[1] = 0;
        next = Next();
        ReadSettings();
        PatchGame();
        // The game waits with Sleep; Windows' default 15.6 ms step would cap it near 64 FPS.
        timeBeginPeriod(1);
        PROCESS_POWER_THROTTLING_STATE timer = {PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION, 0};
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &timer, sizeof timer);
    }
    Create9Fn create = next ? (Create9Fn)GetProcAddress(next, "Direct3DCreate9") : nullptr;
    if (!create) return nullptr;
    // A wrapper may call back into whatever is named d3d9.dll, which is this file.
    static bool inside;
    if (inside) {
        Note("The next d3d9 called back here; answering with Windows' own.");
        char path[MAX_PATH];
        GetSystemDirectoryA(path, MAX_PATH);
        strcat_s(path, "\\d3d9.dll");
        HMODULE windows = LoadLibraryA(path);
        create = windows ? (Create9Fn)GetProcAddress(windows, "Direct3DCreate9") : nullptr;
        return create ? create(version) : nullptr;
    }
    inside = true;
    IDirect3D9* d3d = create(version);
    inside = false;
    if (d3d) Hook(d3d, 16, (void*)h_CreateDevice, o_CreateDevice);
    return d3d;
}
#pragma comment(linker, "/export:Direct3DCreate9=_Proxy_Direct3DCreate9@4")

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) g_self = module;
    return TRUE;
}
