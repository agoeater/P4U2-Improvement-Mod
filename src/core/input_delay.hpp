// トレーニングで、オンラインの入力遅延を練習するためのもの。
// ゲームが機器（パッド・アケコン・キーボード）を 1 台読むたびに、ボタンごとに「何回か前に押されていたか」を返す。
// ゲームの機器の読み取りは、1 フレームに 1 回、ボタンの番号の順に進み、最後の番号（kLast）で 1 台ぶんがそろう。
#pragma once
#include <array>
#include <cstdint>

namespace p4im {

constexpr int kPracticeDelayMax = 6;

class DelayLine {
public:
    static constexpr uint32_t kLast = 25;
    // now = 今押されているか、want = 遅らせるフレーム数。返り値 = ゲームに伝える値
    bool read(uint32_t idx, bool now, int want) {
        if (idx > kLast) return now;
        const uint32_t bit = 1u << idx;
        cur_ = now ? cur_ | bit : cur_ & ~bit;
        const bool r = n_ ? (hist_[static_cast<size_t>(n_ - 1)] & bit) != 0 : now;
        if (idx == kLast) {
            want = want < 0 ? 0 : want > kPracticeDelayMax ? kPracticeDelayMax : want;
            // 変わり目は、今の状態がずっと続いていたことにする（押しっぱなしのボタンが、もう一度押されたことにならない）
            if (want != n_) { hist_.fill(cur_); n_ = want; }
            else { for (size_t i = hist_.size() - 1; i > 0; --i) hist_[i] = hist_[i - 1]; hist_[0] = cur_; }
        }
        return r;
    }

private:
    std::array<uint32_t, kPracticeDelayMax> hist_{};  // 0 番が 1 つ前
    uint32_t cur_ = 0;
    int n_ = 0;
};

}  // namespace p4im
