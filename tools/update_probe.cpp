// 新しい版の確認を、ゲームを起動せずに確かめる（GitHub の公開ページの一覧を 1 回読む）。
//   update_probe <今の版>
#include <windows.h>

#include <cstdio>
#include <string>

#include "../src/win/updater.hpp"

using namespace p4im;
using namespace p4im::win;

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    Updater u;
    u.check(argv[1]);
    for (;;) {
        if (const auto e = u.take()) {
            const char* names[] = {"Idle", "Checking", "Latest", "Found", "CheckFailed"};
            std::printf("%s v=%s page=%s log=%s\n", names[static_cast<int>(e->stage)], e->info.version.c_str(), updatePageUrl(e->info.version).c_str(), e->log.c_str());
            return 0;
        }
        Sleep(20);
    }
}
