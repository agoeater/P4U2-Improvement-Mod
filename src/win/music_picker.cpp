#include "music_picker.hpp"

#include <windows.h>
#include <shlobj.h>

#include <thread>

#include "../core/music_files.hpp"

namespace p4im::win {

namespace fs = std::filesystem;

namespace {
template <class T>
struct Com {
    T* p = nullptr;
    ~Com() { if (p) p->Release(); }
    T* operator->() const { return p; }
};

// 選ばれたファイルの場所。取り消したら空のまま true
bool choose(HWND owner, const std::wstring& title, const std::wstring& filter, std::vector<fs::path>& out) {
    Com<IFileOpenDialog> d;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d.p)))) return false;
    std::wstring types;
    for (auto& t : musicTypes()) types += (types.empty() ? L"*" : L";*") + std::wstring(t.begin(), t.end());
    const COMDLG_FILTERSPEC spec{filter.c_str(), types.c_str()};
    DWORD opt = 0;
    d->GetOptions(&opt);
    // NOCHANGEDIR: ゲームは今のフォルダを基準にファイルを読むので、変えさせない
    d->SetOptions(opt | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NOCHANGEDIR | FOS_DONTADDTORECENT);
    d->SetFileTypes(1, &spec);
    d->SetTitle(title.c_str());
    Com<IShellItem> music;
    if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_Music, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&music.p)))) d->SetDefaultFolder(music.p);
    const HRESULT hr = d->Show(owner);
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return true;
    Com<IShellItemArray> items;
    DWORD n = 0;
    if (FAILED(hr) || FAILED(d->GetResults(&items.p)) || FAILED(items->GetCount(&n))) return false;
    for (DWORD i = 0; i < n; ++i) {
        Com<IShellItem> it;
        wchar_t* path = nullptr;
        if (FAILED(items->GetItemAt(i, &it.p)) || FAILED(it->GetDisplayName(SIGDN_FILESYSPATH, &path))) return false;
        out.emplace_back(path);
        CoTaskMemFree(path);
    }
    return true;
}
}  // namespace

void MusicPicker::start(const fs::path& dir, const std::wstring& title, const std::wstring& filter) {
    if (state_) return;
    HWND game = GetForegroundWindow();
    DWORD pid = 0;
    if (game) GetWindowThreadProcessId(game, &pid);
    if (pid != GetCurrentProcessId()) game = nullptr;
    auto s = std::make_shared<State>();
    try {
        std::thread([s, dir, title, filter, game] {
            try { run(*s, dir, title, filter, game); } catch (const std::exception&) { s->result.failed = true; }
            s->done = true;
        }).detach();
    } catch (const std::exception&) {
        s->result.failed = true;
        s->done = true;
    }
    state_ = std::move(s);
}

void MusicPicker::run(State& s, const fs::path& dir, const std::wstring& title, const std::wstring& filter, void* game) {
    HWND back = static_cast<HWND>(game);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) { s.result.failed = true; return; }
    // ゲームの画面の裏に隠れないように、見えない「いつも手前」の窓を親にする。ゲームの窓は親にしない（親は操作を止められるため）
    RECT r{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (back && !IsIconic(back)) GetWindowRect(back, &r);
    HWND owner = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, (r.left + r.right) / 2, (r.top + r.bottom) / 2, 0, 0, nullptr, nullptr, nullptr, nullptr);
    std::vector<fs::path> picked;
    s.result.failed = !choose(owner, title, filter, picked);
    if (owner) DestroyWindow(owner);
    if (back && IsWindow(back)) {
        if (IsIconic(back)) ShowWindowAsync(back, SW_RESTORE);
        SetForegroundWindow(back);
    }
    for (auto& p : picked) {
        std::string name = importMusic(p, dir);
        if (name.empty()) s.result.failed = true;
        else s.result.names.push_back(std::move(name));
    }
    CoUninitialize();
}

std::optional<PickedMusic> MusicPicker::take() {
    if (!state_ || !state_->done) return std::nullopt;
    auto r = std::move(state_->result);
    state_.reset();
    return r;
}

}  // namespace p4im::win
