#include "log.hpp"

#include <windows.h>

#include <cstdio>
#include <mutex>

namespace p4im::win {

namespace {
std::mutex g_mu;
FILE* g_file = nullptr;
}

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

void Log::open(const std::wstring& path) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_file) return;
    g_file = _wfopen(path.c_str(), L"wb");
}

void Log::line(const std::string& utf8) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (!g_file) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::fprintf(g_file, "%02u:%02u:%02u.%03u %s\r\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
                 utf8.c_str());
    std::fflush(g_file);
}

void Log::close() {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_file) { std::fclose(g_file); g_file = nullptr; }
}

}  // namespace p4im::win
