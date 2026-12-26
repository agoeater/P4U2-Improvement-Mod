// 新しい版の確認と入れ替え。通信もファイルの作業も別のスレッドで動かし、ゲームは止めない。
//  * 確認   … GitHub の公開ページの一覧を読む（送るのは、ふつうの Web の要求だけ。使う人の情報は入れない）
//  * 入れ替え … 使う人が「アップデートする」を選んだときだけ。d3d9.dll を取り、SHA-256・種類・版が合ったときだけ置く。
//               動いている DLL は消せないので p4u2im_old.dll に名前を変えて残す。途中で失敗したら元に戻す
#pragma once
#include <atomic>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "../core/update.hpp"

namespace p4im::win {

struct UpdateSource {  // 確かめる道具だけが変える
    std::string api = kUpdateApi, files = kUpdateFiles;
    bool plainHttp = false;
};

class Updater {
public:
    explicit Updater(UpdateSource src = {}) : src_(std::move(src)) {}
    struct Event { UpdateStage stage; UpdateInfo info; std::string log; };
    bool busy() const { return state_ != nullptr; }
    void check(const std::string& current);
    void install(const UpdateInfo& info, const std::filesystem::path& self);  // self = 今動いている mod の DLL
    int percent() const { return state_ ? state_->percent.load() : 0; }
    std::optional<Event> take();  // 終わったら 1 度だけ返す

private:
    struct State {
        std::atomic<bool> done{false};
        std::atomic<int> percent{0};
        Event event{};
    };
    template <class F> void run(F f, UpdateStage onError);
    UpdateSource src_;
    std::shared_ptr<State> state_;
};

std::filesystem::path ownModulePath();
void openBrowser(const std::string& url);

}  // namespace p4im::win
