#include "hooks.hpp"

#include <windows.h>
#include <intrin.h>

#include <cstring>

#include "log.hpp"
#include "mod.hpp"
#include "../core/i18n.hpp"

namespace p4im::win {

namespace {

// 仮想関数表の番号（d3d9.h の宣言順）
constexpr int kD3D9_CreateDevice = 16;
constexpr int kD3D9Ex_CreateDeviceEx = 20;
constexpr int kDev_Reset = 16;
constexpr int kDev_Present = 17;
constexpr int kTex_UnlockRect = 20;
constexpr int kDevEx_PresentEx = 121;
constexpr int kDevEx_ResetEx = 132;
constexpr int kSwap_Present = 3;

using CreateDevice_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD,
                                                   D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
using CreateDeviceEx_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3D9Ex*, UINT, D3DDEVTYPE, HWND, DWORD,
                                                     D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*,
                                                     IDirect3DDevice9Ex**);
using Reset_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
using Present_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using UnlockRect_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DTexture9*, UINT);
using PresentEx_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9Ex*, const RECT*, const RECT*, HWND,
                                                const RGNDATA*, DWORD);
using ResetEx_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9Ex*, D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*);
using SwapPresent_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND,
                                                  const RGNDATA*, DWORD);

CreateDevice_t oCreateDevice = nullptr;
CreateDeviceEx_t oCreateDeviceEx = nullptr;
Reset_t oReset = nullptr;
Present_t oPresent = nullptr;
UnlockRect_t oUnlockRect = nullptr;
PresentEx_t oPresentEx = nullptr;
ResetEx_t oResetEx = nullptr;
SwapPresent_t oSwapPresent = nullptr;

thread_local int t_inPresent = 0;  // デバイスの Present の中からスワップチェーンの Present が呼ばれても二重に描かない

template <typename T>
bool patchVtable(void* obj, int index, T hook, T* orig) {
    void** vt = *reinterpret_cast<void***>(obj);
    if (vt[index] == reinterpret_cast<void*>(hook)) return false;  // もう書き換え済み
    if (*orig != nullptr) {
        // 別の実装の表（DXVK と Windows の両方など）。最初の元関数を保つため、書き換えない
        Log::line(tr("別の仮想関数表を見つけたため、割り込みを見送りました"));
        return false;
    }
    DWORD old = 0;
    if (!VirtualProtect(&vt[index], sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
    *orig = reinterpret_cast<T>(vt[index]);
    vt[index] = reinterpret_cast<void*>(hook);
    VirtualProtect(&vt[index], sizeof(void*), old, &old);
    FlushInstructionCache(GetCurrentProcess(), &vt[index], sizeof(void*));
    return true;
}

HRESULT STDMETHODCALLTYPE hkReset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp) {
    Mod::instance().onDeviceLost();
    Mod::instance().adjustPresent(pp);
    HRESULT hr = oReset(dev, pp);
    if (SUCCEEDED(hr)) Mod::instance().onDeviceReset(dev);
    return hr;
}

HRESULT STDMETHODCALLTYPE hkResetEx(IDirect3DDevice9Ex* dev, D3DPRESENT_PARAMETERS* pp, D3DDISPLAYMODEEX* fm) {
    Mod::instance().onDeviceLost();
    Mod::instance().adjustPresent(pp);
    HRESULT hr = oResetEx(dev, pp, fm);
    if (SUCCEEDED(hr)) Mod::instance().onDeviceReset(dev);
    return hr;
}

HRESULT STDMETHODCALLTYPE hkPresent(IDirect3DDevice9* dev, const RECT* s, const RECT* d, HWND w, const RGNDATA* r) {
    ++t_inPresent;
    Mod::instance().onPresent(dev);
    HRESULT hr = oPresent(dev, s, d, w, r);
    if (t_inPresent == 1) Mod::instance().onPresented();
    --t_inPresent;
    return hr;
}

// ゲームの、カットイン用の色の表を作る関数（カットインの準備だけが使う）の中で、色を書き終えて UnlockRect を呼んだ直後の場所。
// このあとゲームが UpdateTexture で画面用の絵に写すので、その前に直す。UpdateTexture そのものには割り込めない
// （デバイスの表の前のほうは、BeginStateBlock のたびに d3d9 が書き直すため。テクスチャの表は書き直されない）
constexpr uintptr_t kCutinReturn = 0x055E89;
constexpr unsigned char kCutinCall[] = {0xFF, 0x90, 0xA0, 0x00, 0x00, 0x00};

HRESULT STDMETHODCALLTYPE hkUnlockRect(IDirect3DTexture9* tex, UINT level) {
    const auto* from = static_cast<const unsigned char*>(_ReturnAddress());
    const HRESULT hr = oUnlockRect(tex, level);
    static const auto* const at = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr)) + kCutinReturn;
    if (from == at && SUCCEEDED(hr) && std::memcmp(from - sizeof kCutinCall, kCutinCall, sizeof kCutinCall) == 0) Mod::instance().onCutinPalette(tex);
    return hr;
}

HRESULT STDMETHODCALLTYPE hkPresentEx(IDirect3DDevice9Ex* dev, const RECT* s, const RECT* d, HWND w,
                                      const RGNDATA* r, DWORD f) {
    ++t_inPresent;
    Mod::instance().onPresent(dev);
    HRESULT hr = oPresentEx(dev, s, d, w, r, f);
    if (t_inPresent == 1) Mod::instance().onPresented();
    --t_inPresent;
    return hr;
}

HRESULT STDMETHODCALLTYPE hkSwapPresent(IDirect3DSwapChain9* sc, const RECT* s, const RECT* d, HWND w,
                                        const RGNDATA* r, DWORD f) {
    if (t_inPresent == 0) {
        IDirect3DDevice9* dev = nullptr;
        if (SUCCEEDED(sc->GetDevice(&dev)) && dev) {
            ++t_inPresent;
            Mod::instance().onPresent(dev);
            --t_inPresent;
            dev->Release();
        }
    }
    const HRESULT hr = oSwapPresent(sc, s, d, w, r, f);
    if (t_inPresent == 0) Mod::instance().onPresented();
    return hr;
}

void hookDevice(IDirect3DDevice9* dev, bool isEx) {
    patchVtable(dev, kDev_Reset, &hkReset, &oReset);
    patchVtable(dev, kDev_Present, &hkPresent, &oPresent);
    if (isEx) {
        patchVtable(dev, kDevEx_PresentEx, &hkPresentEx, &oPresentEx);
        patchVtable(dev, kDevEx_ResetEx, &hkResetEx, &oResetEx);
    }
    IDirect3DSwapChain9* sc = nullptr;
    if (SUCCEEDED(dev->GetSwapChain(0, &sc)) && sc) {
        patchVtable(sc, kSwap_Present, &hkSwapPresent, &oSwapPresent);
        sc->Release();
    }
    IDirect3DTexture9* tex = nullptr;  // 表はどのテクスチャでも同じなので、1 枚作って表だけ書きかえる
    if (SUCCEEDED(dev->CreateTexture(1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &tex, nullptr)) && tex) {
        patchVtable(tex, kTex_UnlockRect, &hkUnlockRect, &oUnlockRect);
        tex->Release();
    }
    Mod::instance().onDeviceCreated(dev);
    Log::line(isEx ? tr("Direct3D 9Ex のデバイスに割り込みました") : tr("Direct3D 9 のデバイスに割り込みました"));
}

HRESULT STDMETHODCALLTYPE hkCreateDevice(IDirect3D9* d3d, UINT a, D3DDEVTYPE t, HWND w, DWORD f,
                                         D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out) {
    Mod::instance().adjustPresent(pp);
    HRESULT hr = oCreateDevice(d3d, a, t, w, f, pp, out);
    if (SUCCEEDED(hr) && out && *out) {
        // Ex のオブジェクトから CreateDevice で作られたデバイスは Ex ではない
        hookDevice(*out, false);
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE hkCreateDeviceEx(IDirect3D9Ex* d3d, UINT a, D3DDEVTYPE t, HWND w, DWORD f,
                                           D3DPRESENT_PARAMETERS* pp, D3DDISPLAYMODEEX* fm,
                                           IDirect3DDevice9Ex** out) {
    Mod::instance().adjustPresent(pp);
    HRESULT hr = oCreateDeviceEx(d3d, a, t, w, f, pp, fm, out);
    if (SUCCEEDED(hr) && out && *out) hookDevice(*out, true);
    return hr;
}

}  // namespace

void hookDirect3D9(IDirect3D9* d3d, bool isEx) {
    patchVtable(d3d, kD3D9_CreateDevice, &hkCreateDevice, &oCreateDevice);
    if (isEx) patchVtable(d3d, kD3D9Ex_CreateDeviceEx, &hkCreateDeviceEx, &oCreateDeviceEx);
}

}  // namespace p4im::win
