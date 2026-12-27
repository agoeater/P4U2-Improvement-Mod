#include "updater.hpp"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <winhttp.h>

#include <iterator>
#include <stdexcept>
#include <thread>

namespace p4im::win {

namespace {
std::string withCode(const std::string& what) { return what + " (" + std::to_string(GetLastError()) + ")"; }
[[noreturn]] void fail(const std::string& what) { throw std::runtime_error(withCode(what)); }
struct Cut : std::runtime_error { using runtime_error::runtime_error; };  // 通信が途中で切れた。やり直すと通ることが多い

// winhttp.dll は Windows のフォルダのものだけを、使うときに読み込む
struct Http {
    HMODULE m = LoadLibraryExW(L"winhttp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
#define P4IM_FN(name) decltype(&::name) name = m ? reinterpret_cast<decltype(&::name)>(GetProcAddress(m, #name)) : nullptr
    P4IM_FN(WinHttpOpen);
    P4IM_FN(WinHttpSetTimeouts);
    P4IM_FN(WinHttpCrackUrl);
    P4IM_FN(WinHttpConnect);
    P4IM_FN(WinHttpOpenRequest);
    P4IM_FN(WinHttpSendRequest);
    P4IM_FN(WinHttpReceiveResponse);
    P4IM_FN(WinHttpQueryHeaders);
    P4IM_FN(WinHttpReadData);
    P4IM_FN(WinHttpCloseHandle);
#undef P4IM_FN
    ~Http() { if (m) FreeLibrary(m); }
    bool ok() const {
        return WinHttpOpen && WinHttpSetTimeouts && WinHttpCrackUrl && WinHttpConnect && WinHttpOpenRequest && WinHttpSendRequest && WinHttpReceiveResponse &&
               WinHttpQueryHeaders && WinHttpReadData && WinHttpCloseHandle;
    }
};

struct Handle {
    const Http& http;
    HINTERNET h;
    ~Handle() { if (h) http.WinHttpCloseHandle(h); }
};

// limit を超えたら失敗にする。https から http への転送は WinHTTP が断る（既定の動き）
std::string getOnce(const std::string& url, size_t limit) {
    Http http;
    if (!http.ok()) fail("winhttp.dll");
    const std::wstring w(url.begin(), url.end());
    wchar_t host[256] = {}, path[2048] = {};
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof u;
    u.lpszHostName = host;
    u.dwHostNameLength = static_cast<DWORD>(std::size(host));
    u.lpszUrlPath = path;
    u.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!http.WinHttpCrackUrl(w.c_str(), 0, 0, &u)) fail("url");
    if (u.nScheme != INTERNET_SCHEME_HTTPS) throw std::runtime_error("not https");
    Handle s{http, http.WinHttpOpen(L"P4U2-Improvement-Mod", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!s.h) fail("WinHttpOpen");
    http.WinHttpSetTimeouts(s.h, 10000, 10000, 10000, 20000);
    Handle c{http, http.WinHttpConnect(s.h, host, u.nPort, 0)};
    if (!c.h) fail("WinHttpConnect");
    Handle r{http, http.WinHttpOpenRequest(c.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)};
    if (!r.h) fail("WinHttpOpenRequest");
    if (!http.WinHttpSendRequest(r.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !http.WinHttpReceiveResponse(r.h, nullptr)) throw Cut(withCode("request"));
    DWORD status = 0, size = sizeof status;
    if (!http.WinHttpQueryHeaders(r.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX)) fail("status");
    if (status != 200) throw std::runtime_error("HTTP " + std::to_string(status));
    std::string out, buf(64 * 1024, '\0');
    for (;;) {
        DWORD n = 0;
        if (!http.WinHttpReadData(r.h, buf.data(), static_cast<DWORD>(buf.size()), &n)) throw Cut(withCode("read"));
        if (n == 0) return out;
        out.append(buf.data(), n);
        if (out.size() > limit) throw std::runtime_error("too large");
    }
}

std::string get(const std::string& url, size_t limit) {
    for (int left = 2;; --left) {
        try { return getOnce(url, limit); } catch (const Cut&) { if (left == 0) throw; }
        Sleep(1000);
    }
}

}  // namespace

void Updater::check(const std::string& current) {
    if (state_) return;
    auto s = std::make_shared<State>();
    auto work = [s, current] {
        try {
            bool ok = false;
            const auto found = pickUpdate(get(kUpdateApi, 4 << 20), current, &ok);
            if (!ok) throw std::runtime_error("unexpected answer");
            s->event.stage = found ? UpdateStage::Found : UpdateStage::Latest;
            if (found) s->event.info = *found;
        } catch (const std::exception& e) { s->event.stage = UpdateStage::CheckFailed; s->event.log = e.what(); }
        s->done = true;
    };
    try { std::thread(work).detach(); } catch (const std::exception& e) { s->event = {UpdateStage::CheckFailed, {}, e.what()}; s->done = true; }
    state_ = std::move(s);
}

std::optional<Updater::Event> Updater::take() {
    if (!state_ || !state_->done) return std::nullopt;
    auto e = std::move(state_->event);
    state_.reset();
    return e;
}

void openBrowser(const std::string& url) {
    if (url.compare(0, std::char_traits<char>::length(kUpdatePage), kUpdatePage) != 0) return;
    try {
        std::thread([w = std::wstring(url.begin(), url.end())] {
            const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
            ShellExecuteW(nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            if (com) CoUninitialize();
        }).detach();
    } catch (const std::exception&) {}
}

}  // namespace p4im::win
