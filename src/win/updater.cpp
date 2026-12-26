#include "updater.hpp"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <winhttp.h>

#include <fstream>
#include <functional>
#include <iterator>
#include <stdexcept>
#include <thread>

namespace p4im::win {

namespace fs = std::filesystem;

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
std::string getOnce(const std::string& url, bool plainHttp, size_t limit, const std::function<void(size_t)>& progress) {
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
    const bool secure = u.nScheme == INTERNET_SCHEME_HTTPS;
    if (!secure && !plainHttp) throw std::runtime_error("not https");
    Handle s{http, http.WinHttpOpen(L"P4U2-Improvement-Mod", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!s.h) fail("WinHttpOpen");
    http.WinHttpSetTimeouts(s.h, 10000, 10000, 10000, 20000);
    Handle c{http, http.WinHttpConnect(s.h, host, u.nPort, 0)};
    if (!c.h) fail("WinHttpConnect");
    Handle r{http, http.WinHttpOpenRequest(c.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0)};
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
        if (progress) progress(out.size());
    }
}

std::string get(const std::string& url, bool plainHttp, size_t limit, const std::function<void(size_t)>& progress) {
    for (int left = 2;; --left) {
        try { return getOnce(url, plainHttp, limit, progress); } catch (const Cut&) { if (left == 0) throw; }
        Sleep(1000);
    }
}

std::string readAll(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

void swapDll(const std::string& bytes, const UpdateInfo& info, const fs::path& self) {
    const fs::path tmp = self.parent_path() / L"p4u2im_update.tmp", old = self.parent_path() / L"p4u2im_old.dll";
    struct Clean { const fs::path& p; ~Clean() { DeleteFileW(p.c_str()); } } clean{tmp};
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        f.close();
        if (!f) fail("cannot write p4u2im_update.tmp");
    }
    if (sha256Hex(readAll(tmp)) != info.sha256) throw std::runtime_error("p4u2im_update.tmp was changed or removed (antivirus?)");
    if (!DeleteFileW(old.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) fail("cannot replace p4u2im_old.dll");
    if (!MoveFileExW(self.c_str(), old.c_str(), 0)) fail("cannot rename the current file");
    if (!MoveFileExW(tmp.c_str(), self.c_str(), MOVEFILE_WRITE_THROUGH)) {
        const DWORD e = GetLastError();
        MoveFileExW(old.c_str(), self.c_str(), 0);
        SetLastError(e);
        fail("cannot place the new file");
    }
    if (sha256Hex(readAll(self)) != info.sha256) {  // 置いた直後にウイルス対策ソフトが隔離した、など
        DeleteFileW(self.c_str());
        MoveFileExW(old.c_str(), self.c_str(), 0);
        throw std::runtime_error("the new file was changed or removed (antivirus?)");
    }
}
}  // namespace

template <class F>
void Updater::run(F f, UpdateStage onError) {
    if (state_) return;
    auto s = std::make_shared<State>();
    auto work = [s, f, onError] {
        try { f(*s); } catch (const std::exception& e) { s->event.stage = onError; s->event.log = e.what(); }
        s->done = true;
    };
    try { std::thread(work).detach(); } catch (const std::exception& e) { s->event = {onError, {}, e.what()}; s->done = true; }
    state_ = std::move(s);
}

void Updater::check(const std::string& current) {
    run([src = src_, current](State& s) {
        bool ok = false;
        const auto found = pickUpdate(get(src.api, src.plainHttp, 4 << 20, nullptr), current, &ok, src.files);
        if (!ok) throw std::runtime_error("unexpected answer");
        s.event.stage = found ? UpdateStage::Found : UpdateStage::Latest;
        if (found) s.event.info = *found;
    }, UpdateStage::CheckFailed);
}

void Updater::install(const UpdateInfo& info, const fs::path& self) {
    run([src = src_, info, self](State& s) {
        s.event.info = info;
        if (info.url.empty() || info.url.compare(0, src.files.size(), src.files) != 0) throw std::runtime_error("no file");
        const std::string b = get(info.url, src.plainHttp, static_cast<size_t>(info.size), [&](size_t n) { s.percent = static_cast<int>(n * 100 / static_cast<size_t>(info.size)); });
        if (static_cast<int64_t>(b.size()) != info.size || sha256Hex(b) != info.sha256) throw std::runtime_error("SHA-256 does not match");
        if (modDllVersion(b) != info.version) throw std::runtime_error("not the expected version");
        swapDll(b, info, self);
        s.event.stage = UpdateStage::Done;
    }, UpdateStage::InstallFailed);
}

std::optional<Updater::Event> Updater::take() {
    if (!state_ || !state_->done) return std::nullopt;
    auto e = std::move(state_->event);
    state_.reset();
    return e;
}

fs::path ownModulePath() {
    HMODULE m = nullptr;
    wchar_t p[32768];
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&ownModulePath), &m)) return {};
    const DWORD n = GetModuleFileNameW(m, p, static_cast<DWORD>(std::size(p)));
    return n && n < std::size(p) ? fs::path(p) : fs::path();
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
