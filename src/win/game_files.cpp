#include "game_files.hpp"

#include <windows.h>

#include <cstring>

namespace p4im::win {

namespace {
constexpr uint64_t kSlotStride = 0x130, kSlotState = 0x120;
constexpr int kLoaded = 3;
constexpr GameFn kLoader = {0x031C40, {0x48, 0x83, 0xEC, 0x28, 0x65, 0x48, 0x8B, 0x04}};
constexpr GameFn kLoad = {0x032090, {0x48, 0x83, 0xEC, 0x48, 0x48, 0x8B, 0x84, 0x24}};
constexpr GameFn kRelease = {0x031E70, {0xE9, 0x7B, 0xB9, 0x59, 0x01, 0x63, 0, 0}};
}  // namespace

uint8_t* gameBase() { return reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr)); }

bool matches(const GameFn& f) {
    __try {
        return std::memcmp(gameBase() + f.rva, f.head, f.head[0] == 0xE9 ? 6 : 8) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool fileLoaderReady() {
    static const bool ok = matches(kLoader) && matches(kLoad) && matches(kRelease);
    return ok;
}

bool beginLoad(void* dst, const char* path, int* handle) {
    __try {
        auto* l = gameFn<uint8_t* (*)()>(kLoader)();
        if (*reinterpret_cast<int*>(l + 0x14) != 0) return false;  // ほかの読み込みの途中
        gameFn<uint64_t (*)(void*, void*, const char*, int, int, int, int*)>(kLoad)(l, dst, path, 0, 0, kFileBuffer, handle);
        return *handle >= 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int loadState(int handle, void* dst) {
    __try {
        auto* l = gameFn<uint8_t* (*)()>(kLoader)();
        auto* slot = *reinterpret_cast<uint8_t**>(l) + static_cast<uint64_t>(handle) * kSlotStride;
        if (*reinterpret_cast<void**>(slot) != dst) return -1;
        return *reinterpret_cast<int*>(slot + kSlotState) == kLoaded ? 1 : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool endLoad(int* handle) {
    __try {
        gameFn<void (*)(void*, int*)>(kRelease)(gameFn<void* (*)()>(kLoader)(), handle);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace p4im::win
