#include "room_ready.hpp"

#include <windows.h>

#include "game_files.hpp"

namespace p4im::win {

namespace {
constexpr GameFn kPick = {0x0BB870, {0xE9, 0x8B, 0xA6, 0xF8, 0x16, 0xB4, 0, 0}};  // 部屋の操作を 1 つ受け付ける（対戦の状態、操作の番号）
// ランクマッチのメニューの右側の欄。取り出す関数と、今の登録と条件で文字を書き直す関数
constexpr GameFn kRankInfo = {0x2B5480, {0x48, 0x8D, 0x05, 0x89, 0x56, 0xD2, 0x00, 0xC3}};
constexpr GameFn kRankInfoText = {0x2B56F0, {0xE9, 0x3B, 0x35, 0x9E, 0x17, 0x1E, 0x61, 0x0F}};
constexpr uint32_t kMatch = 0x9153E0, kAccept = 0x1C, kWindow = 0xDC;
constexpr int kReady = 0x1B, kLogin = 5, kRankMenu = 6, kRankEntry = 0x12;

// state・step: 対戦の状態がこの値のときだけ頼む（-1 = 見ない）
bool pick(int what, int state, int step = -1) {
    if (!roomReadyUsable()) return false;
    __try {
        uint8_t* match = gameBase() + kMatch;
        const auto* now = reinterpret_cast<const int32_t*>(match);
        if ((state >= 0 && now[0] != state) || (step >= 0 && now[1] != step)) return false;
        *reinterpret_cast<int32_t*>(match + kAccept) = 0;  // 受け付けた操作が済むまで、次の操作を待たせる（ゲームのメニューと同じ）
        gameFn<void (*)(void*, int)>(kPick)(match, what);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
}  // namespace

bool roomReadyUsable() {
    static const bool ok = matches(kPick);
    return ok;
}

bool pickRoomReady() { return pick(kReady, -1); }
bool pickLogin() { return pick(kLogin, 0); }
bool pickRank(int what) {
    if (what == kRankMenu) return pick(what, 1, 1);       // ログインしたメインメニュー
    if (what == kRankEntry) return pick(what, 4, 0x1C);   // ランクマッチのメニュー
    return false;
}

static bool rankInfoUsable() {
    static const bool ok = matches(kRankInfo) && matches(kRankInfoText);
    return ok;
}

bool redrawRankInfo() {
    if (!rankInfoUsable()) return false;
    __try {
        const auto* now = reinterpret_cast<const int32_t*>(gameBase() + kMatch);
        if (now[0] != 4 || now[1] != 0x1C || now[kWindow / 4] != 7) return false;
        void* info = gameFn<void* (*)()>(kRankInfo)();
        if (!info) return false;
        gameFn<void (*)(void*)>(kRankInfoText)(info);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace p4im::win
