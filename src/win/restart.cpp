#include "restart.hpp"

#include <windows.h>

#include <cstdint>
#include <cwchar>
#include <string>

namespace p4im::win {

namespace {
constexpr DWORD kStamp = 0x6315C28D, kImageSize = 0x183CF000;

BOOL CALLBACK findWindow(HWND h, LPARAM out) {
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    *reinterpret_cast<HWND*>(out) = h;
    return FALSE;
}

constexpr wchar_t kWaitVar[] = L"P4IM_RESTART_PID";  // 次のゲームに、閉じるのを待つ相手の番号を渡す

std::wstring imagePath(HANDLE process) {
    wchar_t buf[1024];
    DWORD n = 1024;
    return QueryFullProcessImageNameW(process, 0, buf, &n) ? std::wstring(buf, n) : std::wstring();
}
}  // namespace

bool isKnownGame() {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return nt->FileHeader.TimeDateStamp == kStamp && nt->OptionalHeader.SizeOfImage == kImageSize;
}

bool restartGame() {
    HWND game = nullptr;
    EnumWindows(&findWindow, reinterpret_cast<LPARAM>(&game));
    const std::wstring exe = imagePath(GetCurrentProcess());
    if (!game || exe.empty()) return false;
    const std::wstring dir = exe.substr(0, exe.find_last_of(L"\\/"));
    std::wstring cmd = L"\"" + exe + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    SetEnvironmentVariableW(kWaitVar, std::to_wstring(GetCurrentProcessId()).c_str());
    const BOOL made = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &si, &pi);
    const DWORD err = GetLastError();
    SetEnvironmentVariableW(kWaitVar, nullptr);
    if (!made) { SetLastError(err); return false; }
    const bool closing = PostMessageW(game, WM_CLOSE, 0, 0) != 0;
    if (!closing) TerminateProcess(pi.hProcess, 0);  // 今のゲームを閉じられないので、いま作った方をやめる
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return closing;
}

bool waitForOldGame() {
    wchar_t v[16];
    const DWORD n = GetEnvironmentVariableW(kWaitVar, v, 16);
    if (!n) return false;
    SetEnvironmentVariableW(kWaitVar, nullptr);
    const DWORD pid = n < 16 ? wcstoul(v, nullptr, 10) : 0;
    HANDLE old = pid ? OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
    if (!old) return true;  // もう閉じている
    // 番号が別のプログラムに使い回されていたら待たない
    const bool same = _wcsicmp(imagePath(old).c_str(), imagePath(GetCurrentProcess()).c_str()) == 0;
    const DWORD r = same ? WaitForSingleObject(old, 60000) : WAIT_OBJECT_0;
    CloseHandle(old);
    if (r == WAIT_TIMEOUT) TerminateProcess(GetCurrentProcess(), 0);  // 前のゲームが閉じない。2 つ同時には動かさない
    return true;
}

}  // namespace p4im::win
