#include "train_hook.hpp"

#include <windows.h>

#include <atomic>

#include "game_files.hpp"

namespace p4im::win {

namespace {
// キャラの処理が、個別設定の値を尋ねる（キャラ、番号、入れ先）/ 値を入れ先に入れる（キャラ、入れ先、値）
constexpr GameFn kAsk = {0x1CFAC0, {0x4C, 0x8B, 0xDC, 0x49, 0x89, 0x5B, 0x18, 0x55}};
constexpr GameFn kPut = {0x1B97B0, {0x48, 0x83, 0xEC, 0x28, 0x4C, 0x8B, 0x91, 0x80}};
constexpr uint32_t kSlots[] = {0x5A0AE8, 0x5A3DD0};   // kAsk の番地が入っている所
constexpr uint32_t kMatch = 0x9153E0, kMatchOn = kMatch + 0x2D4, kMatchTraining = kMatch + 0x2DC;
constexpr uint32_t kCharaSetting = 0xF9F740;          // 個別設定: 0 通常、1 有効、2 1P だけ、3 2P だけ
constexpr uint32_t kSide = 0x34;                      // キャラの中の、1P・2P

using AskFn = uint64_t (*)(uint8_t*, int, uint64_t);
using PutFn = uint64_t (*)(uint8_t*, uint64_t, int);

std::atomic<bool> g_on{false};
std::atomic<int> g_asked{0};
std::atomic<uint8_t> g_value[2][kTrainItems];
bool g_in = false;
int g_match = -1;

int32_t at(uint32_t rva) { return *reinterpret_cast<const volatile int32_t*>(gameBase() + rva); }

uint64_t onAsk(uint8_t* chara, int item, uint64_t into) {
    const uint64_t r = gameFn<AskFn>(kAsk)(chara, item, into);
    if (!at(kMatchOn) || at(kMatchTraining) != 1) return r;   // オンラインのトレーニングだけ
    int none = 0;
    g_asked.compare_exchange_strong(none, g_on ? 2 : 1);      // 最初に尋ねられたときに、この試合で使うかが決まる
    if (!g_on || g_asked != 2) return r;
    const int side = *reinterpret_cast<const int32_t*>(chara + kSide), set = at(kCharaSetting);
    if (side < 0 || side > 1 || item < 0 || item >= static_cast<int>(kTrainItems)) return r;
    if (set != 1 && set != side + 2) return r;                // 「通常」の側は、ゲームのまま
    const uint8_t v = g_value[side][item];
    return v == kTrainGame ? r : gameFn<PutFn>(kPut)(chara, into, v);
}

bool swap(uint32_t rva, void* from, void* to) {
    auto** slot = reinterpret_cast<void**>(gameBase() + rva);
    __try {
        if (*slot != from) return false;
        DWORD old = 0, tmp = 0;
        if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) return false;
        const bool ok = InterlockedCompareExchangePointer(slot, to, from) == from;
        VirtualProtect(slot, sizeof *slot, old, &tmp);
        return ok;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* game() { return gameBase() + kAsk.rva; }
void* mine() { return reinterpret_cast<void*>(&onAsk); }

void put(bool in) {
    if (in == g_in) return;
    if (!in) {
        for (auto s : kSlots) swap(s, mine(), game());
        g_in = false;
        return;
    }
    static const bool ok = matches(kAsk) && matches(kPut);
    if (!ok) return;
    if (!swap(kSlots[0], game(), mine())) return;
    if (!swap(kSlots[1], game(), mine())) { swap(kSlots[0], mine(), game()); return; }  // 片方だけにはしない
    g_in = true;
}
}  // namespace

void TrainHook::apply(const TrainOut& out) {
    if (out.match != g_match) {
        g_match = out.match;
        g_on = false;
        g_asked = 0;
    }
    if (!out.on) g_on = false;
    if (out.on && !g_on) {
        for (size_t s = 0; s < 2; ++s) for (size_t i = 0; i < kTrainItems; ++i) g_value[s][i] = out.value[s][i];
        g_on = true;
    }
    put(out.hook);
}

bool TrainHook::hooked() const { return g_in; }
TrainAsked TrainHook::asked() const { return static_cast<TrainAsked>(g_asked.load()); }
TrainHook::~TrainHook() { g_on = false; put(false); }

}  // namespace p4im::win
