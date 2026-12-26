// カクつきの原因を切り分けるための記録。対戦 1 回ごとに、フレームレート・mod の処理時間・回線・入力遅延を 1 行にまとめる。
// 自分の PC の p4u2im_perf.csv に残すだけで、どこにも送らない。名前などは入れない。
#pragma once
#include <chrono>
#include <string>
#include <vector>

#include "net_meter.hpp"

namespace p4im {

struct PerfInfo {
    std::string clock;   // "2026-12-27 12:34:56"
    std::string scene;   // 場面の名前（訳したもの）
    int delay = -1;      // 入力遅延（フレーム）。-1 = 無し
    NetStats net;
};

// mod の 1 フレームの処理を区切って、どこに時間がかかったかを見る
class StageClock {
public:
    struct Item { const char* name = nullptr; double sec = 0; };
    void start() { count_ = 0; last_ = Clock::now(); }
    void mark(const char* name);  // 前の区切りからここまでが name（訳す前の文。同じ名前は足し合わせる）
    void split(const char* from, const char* name, double sec);  // from のうち sec 秒を name に分ける
    Item longest() const;

private:
    using Clock = std::chrono::steady_clock;
    Item items_[16];
    int count_ = 0;
    Clock::time_point last_{};
};

class PerfLog {
public:
    // 1 フレームに 1 回。fighting: 対戦の画面にいる, now と modSec は秒
    void tick(bool fighting, double now, double modSec, const PerfInfo& info, const StageClock::Item& longest = {});
    void presented(double sec) { present_ = sec; }  // 直前の tick のあと、画面への表示にかかった時間
    std::vector<std::string> takeSlow() { auto s = std::move(slowOut_); slowOut_.clear(); return s; }  // 遅れたコマ。1 行と同時に入る
    std::string take() { std::string s = std::move(line_); line_.clear(); return s; }  // 対戦が終わったら 1 行入る

private:
    void finish();
    bool on_ = false;
    double start_ = 0, prevMod_ = 0, present_ = 0;  // prevMod_ などは、1 つ前の tick の値（今のコマの長さに入っている分）
    StageClock::Item prevLongest_;
    std::vector<std::string> slowRows_, slowOut_;
    double last_ = 0, time_ = 0, worst_ = 0, mod_ = 0, modWorst_ = 0;
    int frames_ = 0, slow_ = 0;
    PerfInfo info_;
    std::string line_;
};

std::string perfCsvHeader();
std::string perfSlowHeader();

}  // namespace p4im
