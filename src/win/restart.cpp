#include "restart.hpp"

#include <windows.h>

#include <cstdint>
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
}  // namespace

bool isKnownGame() {
    auto* base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return nt->FileHeader.TimeDateStamp == kStamp && nt->OptionalHeader.SizeOfImage == kImageSize;
}

bool restartGame() {
    HWND game = nullptr;
    EnumWindows(&findWindow, reinterpret_cast<LPARAM>(&game));
    wchar_t exe[MAX_PATH], sys[MAX_PATH];
    if (!game || !GetModuleFileNameW(nullptr, exe, MAX_PATH) || !GetSystemDirectoryW(sys, MAX_PATH)) return false;
    std::wstring dir(exe);
    dir.erase(dir.find_last_of(L"\\/"));
    if (GetFileAttributesW((dir + L"\\P4U2_Reboot.bat").c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    std::wstring cmd = std::wstring(L"\"") + sys + L"\\cmd.exe\" /c P4U2_Reboot.bat";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return PostMessageW(game, WM_CLOSE, 0, 0) != 0;
}

}  // namespace p4im::win
