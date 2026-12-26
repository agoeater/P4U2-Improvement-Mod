#include "room_ready.hpp"

#include <windows.h>

#include "game_files.hpp"

namespace p4im::win {

namespace {
constexpr GameFn kPick = {0x0BB870, {0xE9, 0x8B, 0xA6, 0xF8, 0x16, 0xB4, 0, 0}};  // 部屋の操作を 1 つ受け付ける（対戦の状態、操作の番号）
constexpr uint32_t kMatch = 0x9153E0, kAccept = 0x1C;
constexpr int kReady = 0x1B;
}  // namespace

bool roomReadyUsable() {
    static const bool ok = matches(kPick);
    return ok;
}

bool pickRoomReady() {
    if (!roomReadyUsable()) return false;
    __try {
        uint8_t* match = gameBase() + kMatch;
        *reinterpret_cast<int32_t*>(match + kAccept) = 0;  // 受け付けた操作が済むまで、次の操作を待たせる（ゲームのメニューと同じ）
        gameFn<void (*)(void*, int)>(kPick)(match, kReady);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace p4im::win
