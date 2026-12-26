// メニューの絵（p4u2im_preview.dat）が無いときに、ゲームのファイルから 1 回だけ作る。
// 読み込みはゲームの関数に任せ、絵に直す計算と保存は別のスレッドでする。
#pragma once
#include <atomic>
#include <string>

namespace p4im::win {

class PreviewBuilder {
public:
    void start(const std::wstring& file);   // file = 作るファイル。使えない版なら何もしない
    bool busy() const { return step_ != Step::Idle; }
    // 毎フレーム。終わったら true を 1 回だけ返す。できていれば out に中身が入る（失敗なら空）
    bool tick(std::string* out);

private:
    enum class Step { Idle, Dots, Stages, Convert };
    bool load(int i);
    Step step_ = Step::Idle;
    std::wstring file_;
    void* buf_[2] = {};
    int handle_ = -1, wait_ = 0;
    std::atomic<bool> converted_{false};
    std::string result_;  // converted_ が true になるまでは、計算しているスレッドだけが触る
};

}  // namespace p4im::win
