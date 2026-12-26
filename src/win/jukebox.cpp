#include "jukebox.hpp"

#include <windows.h>

#include <atomic>
#include <cstring>

#include "game_files.hpp"
#include "log.hpp"
#include "music_decode.hpp"
#include "../core/bgm_pack.hpp"
#include "../core/i18n.hpp"

namespace p4im::win {

namespace {

constexpr int kBgmBank = 4;
constexpr size_t kReserve = 0x10000000;  // 置き場として予約する大きさ（256MB。使った分だけメモリを取る）
constexpr size_t kMusicMax = 20 * 60 * 44100 * 4;  // 取り込む曲は 20 分まで
constexpr int kTimeout = 1200;          // 20 秒たっても読み終わらなければあきらめる
constexpr GameFn kStop = {0x0DAE50, {0xE9, 0x6B, 0x67, 0xFD, 0x16, 0xF6, 0, 0}};
constexpr GameFn kRegister = {0x0DA9F0, {0xE9, 0xBB, 0x12, 0xFD, 0x16, 0xF4, 0, 0}};
constexpr GameFn kPlay = {0x0D9660, {0xE9, 0x8B, 0x4F, 0xFC, 0x16, 0x68, 0, 0}};
constexpr GameFn kSound = {0x0DB110, {0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x8B, 0x0D}};
constexpr GameFn kSelect = {0x0DB040, {0xE9, 0x5B, 0x9F, 0xFD, 0x16, 0xC9, 0, 0}};
constexpr GameFn kName = {0x1050C0, {0xE9, 0x1B, 0x84, 0x0E, 0x17, 0x80, 0, 0}};

// 選ばれた番号 → 曲のファイル名（対戦の読み込みと同じ）
bool fileName(int id, char (&out)[64]) {
    __try {
        void* sound = gameFn<void* (*)()>(kSound)();
        const int real = gameFn<int (*)(void*, int)>(kSelect)(sound, id);
        const char* s = gameFn<const char* (*)(int)>(kName)(real);
        int n = 0;
        for (; s && n < 56 && s[n]; ++n) {
            const char c = s[n];
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '-' || c == '.')) return false;
            out[n] = c;
        }
        out[n] = 0;
        if (n > 0 && !std::strchr(out, '.')) strcat_s(out, ".pac");
        return n > 0 && n < 56;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool playPack(void* pack) {
    __try {
        void* list[1] = {pack};
        int zero = 0;
        gameFn<void (*)()>(kStop)();
        gameFn<void (*)(int, void**, int, int, int)>(kRegister)(kBgmBank, list, 1, 0, 0);
        gameFn<void (*)(int*, int, int, int)>(kPlay)(&zero, 0, 0, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

struct Jukebox::Work {
    std::filesystem::path file;
    uint8_t* buf = nullptr;
    std::string name;
    std::atomic<bool> cancel{false}, done{false};
    MusicError error = MusicError::Unsupported;
    bool ok = false;
};

uint8_t* Jukebox::buffer(int i) {
    if (!buf_[i]) buf_[i] = VirtualAlloc(nullptr, kReserve, MEM_RESERVE, PAGE_READWRITE);
    return static_cast<uint8_t*>(buf_[i]);
}

bool Jukebox::ready() {
    if (!checked_) {
        checked_ = true;
        ok_ = fileLoaderReady();
        for (const GameFn* f : {&kStop, &kRegister, &kPlay, &kSound, &kSelect, &kName}) ok_ = ok_ && matches(*f);
        if (!ok_) Log::line(tr("曲を鳴らす関数が想定と違うので、曲の即変更は使いません"));
    }
    return ok_;
}

bool Jukebox::start(int id, std::string* error) {
    if (!ready()) { *error = tr("この環境では使えません"); return false; }
    if (busy()) { *error = tr("前の曲を読み込んでいます"); return false; }
    char name[64] = {};
    if (!fileName(id, name)) { *error = tr("曲のファイル名が分かりません"); return false; }
    const int to = use_ ^ 1;
    if (!buffer(to) || !VirtualAlloc(buf_[to], kFileBuffer, MEM_COMMIT, PAGE_READWRITE)) { *error = tr("メモリが足りません"); return false; }
    const std::string path = std::string("data/sound/bgm/") + name;
    int h = -1;
    if (!beginLoad(buf_[to], path.c_str(), &h)) { *error = tr("今は読み込めません。少し待ってからもう一度押してください"); return false; }
    Log::line(trf("曲を読み込みます: {0}", path));
    handle_ = h;
    id_ = id;
    wait_ = 0;
    return true;
}

bool Jukebox::startFile(int id, const std::filesystem::path& file, std::string* error) {
    if (!ready()) { *error = tr("この環境では使えません"); return false; }
    if (busy()) { *error = tr("前の曲を読み込んでいます"); return false; }
    const int to = use_ ^ 1;
    auto w = std::make_shared<Work>();
    w->file = file;
    w->buf = buffer(to);
    w->name = "p4u2im_music_" + std::to_string(to);  // 今鳴っている曲と違う名前にする（XACT は名前で音の本体を探す）
    if (!w->buf || !VirtualAlloc(w->buf, kFileBuffer, MEM_COMMIT, PAGE_READWRITE)) { *error = tr("メモリが足りません"); return false; }
    auto* arg = new std::shared_ptr<Work>(w);
    const HANDLE h = CreateThread(nullptr, 0, [](void* p) -> DWORD {
        const std::shared_ptr<Work> k = *static_cast<std::shared_ptr<Work>*>(p);
        delete static_cast<std::shared_ptr<Work>*>(p);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);  // 対戦の邪魔をしない
        // 音の本体は kBgmPcmAt から。確保はページ単位なので、置き場の先頭から数えて渡す
        Music m;
        k->error = decodeMusic(k->file.c_str(), k->buf + kBgmPcmAt, kMusicMax, &m, k->cancel);
        if (k->error == MusicError::None && VirtualAlloc(k->buf, kBgmPackExtra + m.bytes, MEM_COMMIT, PAGE_READWRITE)) {
            applyGain(k->buf + kBgmPcmAt, m.bytes, bgmGain(m.rms, m.peak));
            k->ok = finishBgmPack(k->buf, k->name, m.bytes, m.rate, m.channels) > 0;
        }
        k->done = true;
        return 0;
    }, arg, 0, nullptr);
    if (!h) { delete arg; *error = tr("メモリが足りません"); return false; }
    CloseHandle(h);
    Log::line(trf("曲を読み込みます: {0}", file.filename().u8string()));
    work_ = w;
    id_ = id;
    return true;
}

Jukebox::Result Jukebox::tick(bool allowed) {
    problem_.clear();
    if (!busy()) return Result::None;
    const int to = use_ ^ 1;
    if (work_) {
        if (!allowed) work_->cancel = true;
        if (!work_->done) return Result::None;
        const auto w = std::move(work_);
        work_.reset();
        if (!w->ok || !allowed) {
            if (w->error == MusicError::TooLong) problem_ = tr("曲が長すぎます（20 分まで）");
            else if (w->error == MusicError::NoMemory) problem_ = tr("メモリが足りません");
            else if (!w->ok) problem_ = tr("この曲のファイルは読めません");
            if (allowed) Log::line(problem_);
            return Result::Failed;
        }
        if (!playPack(w->buf)) {
            ok_ = false;
            Log::line(tr("曲を切り替えられなかったので、曲の即変更をやめます"));
            return Result::Failed;
        }
        use_ = to;
        return Result::Done;
    }
    const int st = loadState(handle_, buf_[to]);
    if (st == 0 && ++wait_ < kTimeout) return Result::None;
    int h = handle_;
    handle_ = -1;
    if (st != 1) {  // 置き場がまだ使われているかもしれないので、もう使わない
        ok_ = false;
        Log::line(tr("曲の読み込みが終わらないので、曲の即変更をやめます"));
        return Result::Failed;
    }
    const bool played = !allowed || playPack(buf_[to]);
    if (!endLoad(&h) || !played) {
        ok_ = false;
        Log::line(tr("曲を切り替えられなかったので、曲の即変更をやめます"));
        return Result::Failed;
    }
    if (!allowed) return Result::Failed;
    use_ = to;
    return Result::Done;
}

}  // namespace p4im::win
