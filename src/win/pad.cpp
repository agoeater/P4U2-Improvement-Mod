#include "pad.hpp"

#include "../core/input_delay.hpp"
#include "../core/input_log.hpp"
#include "../core/recording.hpp"

#include <windows.h>
#include <xinput.h>

#include <atomic>
#include <iterator>

namespace p4im::win {

namespace {
using GetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
GetStateFn g_orig = nullptr;
std::atomic<bool> g_blocked{false};
std::atomic<bool> g_drain{false};  // メニューを閉じた後、ボタンが離されるまで渡さない
std::atomic<uint32_t> g_buttons[4];

// ゲーム自身のパッドの関数表（Steam 版。先頭からのずれ）
constexpr uintptr_t kPadTable = 0x4BA818, kPadReadSlot = 4, kPadReadFn = 0x8DCF0, kPadUpdateFn = 0xA3FB0;
using PadReadFn = uint32_t (*)(void*, uint32_t);
PadReadFn g_padOrig = nullptr;
std::atomic<bool> g_gameDrain{false};
std::atomic<void*> g_padSelf[4];
std::atomic<uint32_t> g_padThread{0};
std::atomic<uint32_t> g_gameBits[4];

// 残りの入力の表（キーボードなど）。メニュー中に止めるだけで、読み取りはしない。
// 技の入力に使う A〜D キーが、後ろのゲームを動かさないようにする
constexpr struct { uintptr_t table, fn; } kOther[] = {{0x4BA868, 0x8DCF0}, {0x4BA8A8, 0x8DD50}, {0x4BA8F8, 0x8DCF0}};
PadReadFn g_otherOrig[std::size(kOther)] = {};
std::atomic<bool> g_otherDrain{false}, g_otherHeld{false};
std::atomic<void*> g_otherSelf[std::size(kOther)][2];
std::atomic<uint32_t> g_otherBits[std::size(kOther)][2];
std::atomic<uint16_t*> g_sink{nullptr};
std::atomic<uint32_t> g_autoBit{0};
std::atomic<uint64_t> g_autoUntil{0};   // この時刻まで g_autoBit を押していることにする
bool autoPressed(uint32_t idx) {
    const uint64_t t = idx < 32 && (g_autoBit.load() >> idx & 1) ? g_autoUntil.load() : 0;
    return t && GetTickCount64() < t;
}
std::atomic<bool> g_hold{false};
std::atomic<int> g_delay{0};
struct { void* self; DelayLine line; } g_lines[12];  // 機器ごと。ゲームが機器を読むスレッドだけが触る
bool delayed(void* self, uint32_t idx, bool now) {
    for (auto& d : g_lines) {
        if (!d.self) d.self = self;
        if (d.self == self) return d.line.read(idx, now, g_delay);
    }
    return now;
}
constexpr uint32_t kLastButton = 25;  // SELECT。ここまで読んだら 1 台ぶんがそろう
void writeSink(uint32_t idx);

constexpr size_t kKeyboard = 1;            // kOther のうち、キーボードそのもの
constexpr uintptr_t kKeyTable = 0x8B4330;  // Windows のキー → ゲームのキーの番号（256 件）
std::atomic<uint64_t> g_reservedLo{0}, g_reservedHi{0};

// このボタンに割り当てられているキーを mod が使っているか
bool reserved(void* self, uint32_t idx) {
    const KeySet k{g_reservedLo, g_reservedHi};
    if ((!k.lo && !k.hi) || idx > kLastButton) return false;
    const int32_t* map = *reinterpret_cast<int32_t**>(static_cast<uint8_t*>(self) + 0x58);
    return map && k.has(map[idx]);
}

template <int N>
uint32_t hookOther(void* self, uint32_t idx) {
    const uint32_t r = N == kKeyboard && reserved(self, idx) ? 0 : g_otherOrig[N](self, idx);
    for (int i = 0; idx < 32 && i < 2; ++i) {
        void* p = g_otherSelf[N][i];
        if (!p) { g_otherSelf[N][i] = self; p = self; }
        if (p != self) continue;
        if (r) g_otherBits[N][i] |= 1u << idx;
        else g_otherBits[N][i] &= ~(1u << idx);
        break;
    }
    writeSink(idx);
    const uint32_t out = delayed(self, idx, r != 0) ? (r ? r : 1) : 0;
    if (g_blocked) return 0;
    if (g_hold) return N == kKeyboard && autoPressed(idx) ? 1 : 0;
    if (g_otherDrain) {  // 閉じた後、全部離されるまで渡さない
        if (r) g_otherHeld = true;
        return 0;
    }
    if constexpr (N == kKeyboard) { if (autoPressed(idx)) return 1; }
    return out;
}

uint32_t held() {
    uint32_t b = 0;
    for (auto& x : g_buttons) b |= x.load();
    return b;
}

DWORD WINAPI hookGetState(DWORD idx, XINPUT_STATE* st) {
    const DWORD r = g_orig(idx, st);
    if (idx >= 4) return r;
    if (r != ERROR_SUCCESS || !st) { g_buttons[idx] = 0; return r; }
    uint32_t b = st->Gamepad.wButtons;
    constexpr SHORT kStick = 16000;
    if (st->Gamepad.sThumbLX < -kStick) b |= XINPUT_GAMEPAD_DPAD_LEFT;
    if (st->Gamepad.sThumbLX > kStick) b |= XINPUT_GAMEPAD_DPAD_RIGHT;
    if (st->Gamepad.sThumbLY < -kStick) b |= XINPUT_GAMEPAD_DPAD_DOWN;
    if (st->Gamepad.sThumbLY > kStick) b |= XINPUT_GAMEPAD_DPAD_UP;
    if (st->Gamepad.bLeftTrigger > 100) b |= 0x10000;
    if (st->Gamepad.bRightTrigger > 100) b |= 0x20000;
    g_buttons[idx] = b;
    if (g_blocked) { st->Gamepad = {}; return r; }
    if (g_drain) {
        if (held() == 0) g_drain = false;
        else st->Gamepad = {};
    }
    return r;
}

uint32_t gameHeld() {
    uint32_t b = 0;
    for (auto& x : g_gameBits) b |= x.load();
    return b;
}

uint32_t hookPadRead(void* self, uint32_t idx) {
    const uint32_t r = g_padOrig(self, idx);
    if (!g_padThread) g_padThread = GetCurrentThreadId();
    if (idx < 32) {
        for (int i = 0; i < 4; ++i) {
            void* p = g_padSelf[i];
            if (!p) { g_padSelf[i] = self; p = self; }
            if (p != self) continue;
            if (r) g_gameBits[i] |= 1u << idx;
            else g_gameBits[i] &= ~(1u << idx);
            break;
        }
    }
    writeSink(idx);
    const uint32_t out = delayed(self, idx, r != 0) ? (r ? r : 1) : 0;
    if (g_blocked) return 0;
    if (g_hold) return autoPressed(idx) ? 1 : 0;
    if (g_gameDrain) {
        if (gameHeld() == 0) g_gameDrain = false;
        else return 0;
    }
    if (autoPressed(idx)) return 1;
    return out;
}
}  // namespace

bool installGamePadHook() {
    if (g_padOrig) return true;
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    if (nt->OptionalHeader.SizeOfImage < kPadTable + 0x40) return false;
    auto* t = reinterpret_cast<void**>(base + kPadTable);
    if (t[kPadReadSlot] != base + kPadReadFn || t[kPadReadSlot - 1] != base + kPadUpdateFn) return false;
    DWORD old = 0;
    if (!VirtualProtect(t + kPadReadSlot, sizeof *t, PAGE_READWRITE, &old)) return false;
    g_padOrig = reinterpret_cast<PadReadFn>(base + kPadReadFn);
    InterlockedExchangePointer(t + kPadReadSlot, reinterpret_cast<void*>(&hookPadRead));
    VirtualProtect(t + kPadReadSlot, sizeof *t, old, &old);
    const PadReadFn hooks[] = {&hookOther<0>, &hookOther<1>, &hookOther<2>};
    for (size_t i = 0; i < std::size(kOther); ++i) {
        t = reinterpret_cast<void**>(base + kOther[i].table);
        if (t[kPadReadSlot] != base + kOther[i].fn || t[kPadReadSlot - 1] != base + kPadUpdateFn) continue;
        if (!VirtualProtect(t + kPadReadSlot, sizeof *t, PAGE_READWRITE, &old)) continue;
        g_otherOrig[i] = reinterpret_cast<PadReadFn>(base + kOther[i].fn);
        InterlockedExchangePointer(t + kPadReadSlot, reinterpret_cast<void*>(hooks[i]));
        VirtualProtect(t + kPadReadSlot, sizeof *t, old, &old);
    }
    return true;
}

uint32_t xinputToGameBits(uint32_t b) {
    uint32_t r = (b & XINPUT_GAMEPAD_DPAD_UP ? 1u : 0) | (b & XINPUT_GAMEPAD_DPAD_RIGHT ? 2u : 0) |
                 (b & XINPUT_GAMEPAD_DPAD_DOWN ? 4u : 0) | (b & XINPUT_GAMEPAD_DPAD_LEFT ? 8u : 0);
    // ゲームの中でのボタンの番号の順
    static constexpr uint32_t kDev[12] = {XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
                                          XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, 0x10000, 0x20000,
                                          XINPUT_GAMEPAD_START, XINPUT_GAMEPAD_BACK, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB};
    static constexpr int32_t kDefault[14] = {2, 0, 3, 1, 5, 4, -1, -1, 11, 10, 6, 7, 8, 9};
    const int32_t* cfg = kDefault;
    if (auto* self = static_cast<uint8_t*>(g_padSelf[0].load())) {  // 1 台目の割り当て表（番号 12 から 14 個）
        if (auto* tbl = *reinterpret_cast<int32_t**>(self + 0x58)) cfg = tbl + 12;
    }
    for (int i = 0; i < 14; ++i)
        if (cfg[i] >= 0 && cfg[i] < 12 && (b & kDev[cfg[i]])) r |= 0x1000u << i;
    return r;
}

uint32_t gamePadBits() { return gameHeld(); }

uint32_t keyboardGameBits() {
    uint32_t b = 0;
    for (auto& t : g_otherBits) for (auto& x : t) b |= x.load();
    return b;
}

void setInputSink(uint16_t* p) { g_sink = p; }

void setAutoPress(uint32_t bit) {
    g_autoBit = bit;
    g_autoUntil = bit ? GetTickCount64() + 100 : 0;
}

void setReservedKeys(const std::vector<int>& vks) {
    KeySet k;
    if (!vks.empty() && g_otherOrig[kKeyboard]) {
        const auto* t = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr)) + kKeyTable;
        if (t['A'] == 0 && t['Z'] == 25 && t[VK_F1] == 38 && t[VK_TAB] == 57) k = keySet(t, vks);  // 想定した表のときだけ
    }
    g_reservedLo = k.lo;
    g_reservedHi = k.hi;
}

namespace {
void writeSink(uint32_t idx) {
    if (idx != kLastButton) return;
    if (uint16_t* p = g_sink) *p = gameBitsToInput(gameHeld() | keyboardGameBits() | xinputToGameBits(held()));
}
}  // namespace

uint32_t gamePadThread() { return g_padThread; }

bool installPadHook() {
    if (g_orig) return true;
    HMODULE xi = GetModuleHandleW(L"xinput1_3.dll");
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    if (!xi || !base) return false;
    void* target = reinterpret_cast<void*>(GetProcAddress(xi, "XInputGetState"));
    if (!target) return false;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
        if (_stricmp(reinterpret_cast<const char*>(base + d->Name), "xinput1_3.dll") != 0) continue;
        for (auto* t = reinterpret_cast<void**>(base + d->FirstThunk); *t; ++t) {
            if (*t != target) continue;
            DWORD old = 0;
            if (!VirtualProtect(t, sizeof *t, PAGE_READWRITE, &old)) return false;
            g_orig = reinterpret_cast<GetStateFn>(target);
            InterlockedExchangePointer(t, reinterpret_cast<void*>(&hookGetState));
            VirtualProtect(t, sizeof *t, old, &old);
            return true;
        }
    }
    return false;
}

void setPadBlocked(bool blocked) {
    if (g_blocked && !blocked) g_drain = g_gameDrain = g_otherDrain = g_otherHeld = true;
    else if (!blocked && g_otherDrain && !g_otherHeld.exchange(false)) g_otherDrain = false;  // 1 フレームの間、何も押されていない
    g_blocked = blocked;
}

void setPadHold(bool hold) {
    if (g_hold && !hold) g_gameDrain = g_otherDrain = g_otherHeld = true;
    g_hold = hold;
}

void setInputDelay(int frames) { g_delay = frames; }

uint32_t padButtons() { return held(); }

}  // namespace p4im::win
