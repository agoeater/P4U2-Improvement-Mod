// 新しい版の確認と入れ替えを、手元の偽の公開ページで確かめる。
//   update_probe <一覧の URL> <ファイルの場所の始まり> <今の版> [入れ替える DLL]
// DLL を渡すと、読み込んだまま（ゲームの中と同じ状態）で入れ替える
#include <windows.h>

#include <cstdio>
#include <string>

#include "../src/win/updater.hpp"

using namespace p4im;
using namespace p4im::win;

static Updater::Event wait(Updater& u) {
    for (;;) {
        if (auto e = u.take()) return *e;
        Sleep(20);
    }
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) return 2;
    auto a = [&](int i) { std::string s; for (const wchar_t* p = argv[i]; *p; ++p) s += static_cast<char>(*p); return s; };
    Updater u({a(1), a(2), true});
    u.check(a(3));
    auto e = wait(u);
    const char* names[] = {"Idle", "Checking", "Latest", "Found", "Loading", "Done", "CheckFailed", "InstallFailed"};
    std::printf("check: %s v=%s url=%d log=%s\n", names[static_cast<int>(e.stage)], e.info.version.c_str(), !e.info.url.empty(), e.log.c_str());
    if (argc < 5 || e.stage != UpdateStage::Found || e.info.url.empty()) return 0;
    const HMODULE m = LoadLibraryExW(argv[4], nullptr, DONT_RESOLVE_DLL_REFERENCES);
    std::printf("loaded: %d\n", m != nullptr);
    u.install(e.info, argv[4]);
    e = wait(u);
    std::printf("install: %s log=%s\n", names[static_cast<int>(e.stage)], e.log.c_str());
    return 0;
}
