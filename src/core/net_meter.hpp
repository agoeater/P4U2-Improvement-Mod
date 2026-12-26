// 回線の数値（ping・ロールバック）の記録と集計（読むだけ・自分の画面に出すだけ）。
// ゲームの動き・入力・相手の画面には一切触れません。
#pragma once
#include <deque>
#include <optional>
#include <vector>

namespace p4im {

struct NetSample {
    double t = 0;                        // 秒
    std::optional<double> pingMs;
    std::optional<double> rollback;      // この間の平均（フレーム数）
    std::optional<double> rollbackPeak;  // この間の最大
};

struct NetStats {
    size_t samples = 0;
    std::optional<double> pingAvg, pingMin, pingMax;
    std::optional<double> rollbackAvg, rollbackMax;
};

class NetMeter {
public:
    explicit NetMeter(double historySec);
    void add(const NetSample& s);
    void startMatch();  // 試合ごとの集計をリセット（履歴グラフは残す）
    NetStats matchStats() const;
    const std::deque<NetSample>& history() const { return history_; }
    double historySec() const { return historySec_; }

private:
    double historySec_;
    std::deque<NetSample> history_;
    std::vector<NetSample> match_;
};

}  // namespace p4im
