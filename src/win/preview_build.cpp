#include "preview_build.hpp"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <string_view>
#include <thread>

#include "../core/i18n.hpp"
#include "../core/preview_make.hpp"
#include "game_files.hpp"
#include "log.hpp"

namespace p4im::win {

namespace {
constexpr int kTimeout = 1800;  // 30 秒たっても読み終わらなければあきらめる
constexpr const char* kFiles[2] = {kPreviewDots, kPreviewStages};

std::string convert(void* const (&buf)[2], const std::wstring& file) {
    auto view = [](void* p) { return std::string_view(static_cast<const char*>(p), kFileBuffer); };
    auto made = makePreview(view(buf[0]), view(buf[1]));
    if (!made) return {};
    // 途中で終わっても壊れたファイルが残らないように、別の名前で書いてから替える
    std::error_code ec;
    const std::filesystem::path to(file), tmp(file + L".tmp");
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    f << *made;
    f.close();
    if (f) std::filesystem::rename(tmp, to, ec);
    if (!f || ec) std::filesystem::remove(tmp, ec);
    return std::move(*made);
}
}  // namespace

bool PreviewBuilder::load(int i) {
    if (!buf_[i]) buf_[i] = VirtualAlloc(nullptr, kFileBuffer, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    handle_ = -1;
    return buf_[i] && beginLoad(buf_[i], kFiles[i], &handle_);
}

void PreviewBuilder::start(const std::wstring& file) {
    if (busy() || !fileLoaderReady()) return;
    file_ = file;
    step_ = Step::Dots;
    wait_ = 0;
    Log::line(tr("メニューの絵を、ゲームのファイルから作ります（最初の 1 回だけ）"));
}

bool PreviewBuilder::tick(std::string* out) {
    if (step_ == Step::Idle) return false;
    if (step_ == Step::Convert) {
        if (!converted_) return false;
        for (auto& b : buf_) { VirtualFree(b, 0, MEM_RELEASE); b = nullptr; }
        *out = std::move(result_);
        result_.clear();
        step_ = Step::Idle;
        return true;
    }
    const int i = step_ == Step::Dots ? 0 : 1;
    if (++wait_ > kTimeout) {  // 置き場がまだ使われているかもしれないので、返さない
        buf_[0] = buf_[1] = nullptr;
        out->clear();
        step_ = Step::Idle;
        return true;
    }
    if (handle_ < 0) { load(i); return false; }  // ゲームがほかの読み込みをしている間は待つ
    const int st = loadState(handle_, buf_[i]);
    if (st == 0) return false;
    int h = handle_;
    handle_ = -1;
    if (st != 1 || !endLoad(&h)) { wait_ = kTimeout; return false; }
    wait_ = 0;
    if (i == 0) { step_ = Step::Stages; return false; }
    step_ = Step::Convert;
    converted_ = false;
    std::thread([this] {
        try { result_ = convert(buf_, file_); } catch (...) { result_.clear(); }
        converted_ = true;
    }).detach();
    return false;
}

}  // namespace p4im::win
