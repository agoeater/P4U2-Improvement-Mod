// d3d9.dll の代理（プロキシ）。ゲームフォルダに置くと、ゲームは Windows の d3d9.dll より先にこれを読み込みます。
// 本物の d3d9.dll（または DXVK・ReShade など、settings の chain_d3d9 で指定したもの）へそのまま中継し、
// Direct3DCreate9 / Direct3DCreate9Ex で作られたデバイスの Present・Reset に割り込んで描画します。
// ゲームの exe には触れません（Denuvo で守られた exe のコードは書き換えない）。
#include <windows.h>
#include <d3d9.h>

#include <iterator>
#include <string>

#include "hooks.hpp"
#include "log.hpp"
#include "mod.hpp"
#include "restart.hpp"
#include "../core/i18n.hpp"

namespace {

HMODULE g_self = nullptr;
bool g_restarted = false;  // メニューの再起動で始まった
HMODULE g_real = nullptr;
INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

std::wstring dirOf(HMODULE m) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(m, buf, static_cast<DWORD>(std::size(buf)));
    std::wstring s(buf, n);
    size_t p = s.find_last_of(L"\\/");
    return p == std::wstring::npos ? L"." : s.substr(0, p);
}

BOOL CALLBACK loadReal(PINIT_ONCE, PVOID, PVOID*) {
    const std::wstring dir = dirOf(g_self);
    p4im::win::Log::open(dir + L"\\p4u2im.log");
    p4im::win::Mod::instance().loadSettings(dir);
    if (g_restarted) p4im::win::Log::line(p4im::tr("メニューからの再起動で始まりました"));

    std::wstring chain = p4im::win::Mod::instance().chainD3d9();
    if (chain.empty() && GetFileAttributesW((dir + L"\\d3d9_chain.dll").c_str()) != INVALID_FILE_ATTRIBUTES) chain = L"d3d9_chain.dll";
    if (!chain.empty()) {
        std::wstring path = (chain.find(L':') == std::wstring::npos) ? dir + L"\\" + chain : chain;
        g_real = LoadLibraryW(path.c_str());
        if (g_real) p4im::win::Log::line(p4im::tr("d3d9_chain.dll を読み込みました"));
        else p4im::win::Log::line(p4im::tr("d3d9_chain.dll を読み込めませんでした。Windows の d3d9.dll を使います"));
    }
    if (!g_real) {
        wchar_t sys[MAX_PATH];
        UINT n = GetSystemDirectoryW(sys, MAX_PATH);
        std::wstring path = std::wstring(sys, n) + L"\\d3d9.dll";
        g_real = LoadLibraryW(path.c_str());
    }
    if (!g_real) p4im::win::Log::line(p4im::tr("本物の d3d9.dll を読み込めません。ゲームは起動できません"));
    return TRUE;
}

FARPROC real(const char* name) {
    InitOnceExecuteOnce(&g_once, loadReal, nullptr, nullptr);
    return g_real ? GetProcAddress(g_real, name) : nullptr;
}

template <typename F>
F realFn(const char* name) {
    return reinterpret_cast<F>(real(name));
}

}  // namespace

extern "C" {

IDirect3D9* WINAPI P4IM_Direct3DCreate9(UINT sdk) {
    auto fn = realFn<IDirect3D9*(WINAPI*)(UINT)>("Direct3DCreate9");
    if (!fn) return nullptr;
    IDirect3D9* d3d = fn(sdk);
    if (d3d) p4im::win::hookDirect3D9(d3d, false);
    return d3d;
}

HRESULT WINAPI P4IM_Direct3DCreate9Ex(UINT sdk, IDirect3D9Ex** out) {
    auto fn = realFn<HRESULT(WINAPI*)(UINT, IDirect3D9Ex**)>("Direct3DCreate9Ex");
    if (!fn) return D3DERR_NOTAVAILABLE;
    HRESULT hr = fn(sdk, out);
    if (SUCCEEDED(hr) && out && *out) p4im::win::hookDirect3D9(*out, true);
    return hr;
}

int WINAPI P4IM_D3DPERF_BeginEvent(D3DCOLOR c, LPCWSTR name) {
    auto fn = realFn<int(WINAPI*)(D3DCOLOR, LPCWSTR)>("D3DPERF_BeginEvent");
    return fn ? fn(c, name) : 0;
}
int WINAPI P4IM_D3DPERF_EndEvent() {
    auto fn = realFn<int(WINAPI*)()>("D3DPERF_EndEvent");
    return fn ? fn() : 0;
}
DWORD WINAPI P4IM_D3DPERF_GetStatus() {
    auto fn = realFn<DWORD(WINAPI*)()>("D3DPERF_GetStatus");
    return fn ? fn() : 0;
}
BOOL WINAPI P4IM_D3DPERF_QueryRepeatFrame() {
    auto fn = realFn<BOOL(WINAPI*)()>("D3DPERF_QueryRepeatFrame");
    return fn ? fn() : FALSE;
}
void WINAPI P4IM_D3DPERF_SetMarker(D3DCOLOR c, LPCWSTR name) {
    if (auto fn = realFn<void(WINAPI*)(D3DCOLOR, LPCWSTR)>("D3DPERF_SetMarker")) fn(c, name);
}
void WINAPI P4IM_D3DPERF_SetOptions(DWORD o) {
    if (auto fn = realFn<void(WINAPI*)(DWORD)>("D3DPERF_SetOptions")) fn(o);
}
void WINAPI P4IM_D3DPERF_SetRegion(D3DCOLOR c, LPCWSTR name) {
    if (auto fn = realFn<void(WINAPI*)(D3DCOLOR, LPCWSTR)>("D3DPERF_SetRegion")) fn(c, name);
}
void WINAPI P4IM_DebugSetMute() {
    if (auto fn = realFn<void(WINAPI*)()>("DebugSetMute")) fn();
}
int WINAPI P4IM_DebugSetLevel() {
    auto fn = realFn<int(WINAPI*)()>("DebugSetLevel");
    return fn ? fn() : 0;
}
void* WINAPI P4IM_Direct3DShaderValidatorCreate9() {
    auto fn = realFn<void*(WINAPI*)()>("Direct3DShaderValidatorCreate9");
    return fn ? fn() : nullptr;
}
void WINAPI P4IM_PSGPError(void* a, int b, unsigned c) {
    if (auto fn = realFn<void(WINAPI*)(void*, int, unsigned)>("PSGPError")) fn(a, b, c);
}
void WINAPI P4IM_PSGPSampleTexture(void* a, unsigned b, float (*c)[4], unsigned d, float (*e)[4]) {
    if (auto fn = realFn<void(WINAPI*)(void*, unsigned, float(*)[4], unsigned, float(*)[4])>("PSGPSampleTexture"))
        fn(a, b, c, d, e);
}
int WINAPI P4IM_Direct3D9EnableMaximizedWindowedModeShim(UINT v) {
    auto fn = realFn<int(WINAPI*)(UINT)>("Direct3D9EnableMaximizedWindowedModeShim");
    return fn ? fn(v) : 0;
}

}  // extern "C"

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
        g_restarted = p4im::win::waitForOldGame();
    } else if (reason == DLL_PROCESS_DETACH) {
        p4im::win::Log::close();
    }
    return TRUE;
}
