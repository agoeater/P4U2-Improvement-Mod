// 新しい版の確認。GitHub の公開ページの一覧を読むだけで、ファイルのダウンロードや入れ替えはしない。
// 送るのは、ふつうの Web の要求だけ（使う人の情報は入れない）。別のスレッドで動かし、ゲームは止めない
#pragma once
#include <atomic>
#include <memory>
#include <optional>
#include <string>

#include "../core/update.hpp"

namespace p4im::win {

class Updater {
public:
    struct Event { UpdateStage stage; UpdateInfo info; std::string log; };
    bool busy() const { return state_ != nullptr; }
    void check(const std::string& current);
    std::optional<Event> take();  // 終わったら 1 度だけ返す

private:
    struct State {
        std::atomic<bool> done{false};
        Event event{};
    };
    std::shared_ptr<State> state_;
};

void openBrowser(const std::string& url);  // この mod の公開ページだけを開く

}  // namespace p4im::win
