#include "crash_note.hpp"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <string>

#include "log.hpp"

namespace p4im::win {

namespace {
std::atomic<uint64_t> g_until{0};
std::atomic<int> g_left{0};

LONG CALLBACK onException(EXCEPTION_POINTERS* e) {
    if (GetTickCount64() >= g_until) return EXCEPTION_CONTINUE_SEARCH;
    const auto& r = *e->ExceptionRecord;
    if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION && r.ExceptionCode != EXCEPTION_ILLEGAL_INSTRUCTION &&
        r.ExceptionCode != EXCEPTION_INT_DIVIDE_BY_ZERO && r.ExceptionCode != 0xC0000374) return EXCEPTION_CONTINUE_SEARCH;
    HMODULE self = nullptr, at = nullptr;
    constexpr DWORD kFind = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    GetModuleHandleExW(kFind, reinterpret_cast<LPCWSTR>(&onException), &self);
    GetModuleHandleExW(kFind, static_cast<LPCWSTR>(r.ExceptionAddress), &at);
    if (at && at == self) return EXCEPTION_CONTINUE_SEARCH;  // mod が読めるか試しているだけ（自分で受け止めている）
    if (g_left.fetch_sub(1) <= 0) return EXCEPTION_CONTINUE_SEARCH;
    char path[MAX_PATH] = "?", text[MAX_PATH + 120];
    if (at) GetModuleFileNameA(at, path, MAX_PATH);
    const char* name = path;
    for (const char* p = path; *p; ++p) if (*p == '\\' || *p == '/') name = p + 1;  // フォルダの名前は書かない
    const bool av = r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r.NumberParameters >= 2;
    std::snprintf(text, sizeof text, "crash note: %08lX at %s+0x%llX, %s 0x%llX", r.ExceptionCode, name,
                  static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(r.ExceptionAddress) - reinterpret_cast<uintptr_t>(at)),
                  !av ? "-" : r.ExceptionInformation[0] == 1 ? "write" : r.ExceptionInformation[0] == 8 ? "run" : "read",
                  static_cast<unsigned long long>(av ? r.ExceptionInformation[1] : 0));
    Log::line(text);
    // どこから呼ばれたか（ゲームの exe の中の番地だけ）
    const auto exe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const auto end = reinterpret_cast<uintptr_t>(reinterpret_cast<NT_TIB*>(NtCurrentTeb())->StackBase);
    std::string from = "crash note: from";
    int found = 0;
    for (uintptr_t p = e->ContextRecord->Rsp & ~uintptr_t{7}; p + 8 <= end && found < 12 && p < e->ContextRecord->Rsp + 0x3000; p += 8) {
        const uintptr_t v = *reinterpret_cast<const uintptr_t*>(p);
        if (v < exe + 0x1000 || v >= exe + 0x460000) continue;
        std::snprintf(text, sizeof text, " +0x%llX", static_cast<unsigned long long>(v - exe));
        from += text;
        ++found;
    }
    Log::line(from);
    return EXCEPTION_CONTINUE_SEARCH;
}
}  // namespace

void watchCrash(int ms) {
    static void* const handler = AddVectoredExceptionHandler(1, onException);
    if (!handler) return;
    g_left = 4;
    g_until = GetTickCount64() + static_cast<uint64_t>(ms);
}

}  // namespace p4im::win
