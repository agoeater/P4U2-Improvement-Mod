// 「曲を追加」: Windows の「ファイルを開く」画面で曲を選んでもらい、p4u2im_music に写す。
// 画面も写す作業も別のスレッドで動かし、ゲームは止めない。
#pragma once
#include <atomic>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace p4im::win {

struct PickedMusic {
    std::vector<std::string> names;  // 写した曲（p4u2im_music からの道すじ）。何も選ばなければ空
    bool failed = false;             // 画面を出せなかったか、写せない曲があった
};

class MusicPicker {
public:
    bool open() const { return state_ != nullptr; }
    void start(const std::filesystem::path& dir, const std::wstring& title, const std::wstring& filter);
    std::optional<PickedMusic> take();  // 終わったら 1 度だけ返す

private:
    struct State {
        std::atomic<bool> done{false};
        PickedMusic result;
    };
    static void run(State& s, const std::filesystem::path& dir, const std::wstring& title, const std::wstring& filter, void* game);
    std::shared_ptr<State> state_;
};

}  // namespace p4im::win
