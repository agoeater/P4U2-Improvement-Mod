#include "perf_log.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "i18n.hpp"
#include "version.hpp"

namespace p4im {

namespace {
constexpr double kSlow = 0.025;    // 1 フレーム（16.7ms）の 1.5 倍より長いコマは「遅れた」
constexpr double kBreak = 1.0;     // これより長いコマは、読み込みや窓の切り替えとみなして数えない
constexpr size_t kSlowRows = 200;  // 1 回の対戦で残す、遅れたコマの数
constexpr double kShortest = 10;   // これより短い対戦は残さない（秒）

std::string num(double v, int digits) {
    char b[32];
    std::snprintf(b, sizeof b, "%.*f", digits, v);
    return b;
}
}  // namespace

std::string perfCsvHeader() {
    return tr("日時,mod の版,場面,長さ（秒）,平均 FPS,遅れたコマ（25ms 超）,最長のコマ（ms）,mod の平均（ms）,mod の最大（ms）,平均 ping,最大 ping,平均ロールバック,最大ロールバック,入力遅延（F）");
}

std::string perfSlowHeader() {
    return tr("日時,mod の版,場面,対戦の何秒目,コマの長さ（ms）,ゲーム（ms）,画面への表示（ms）,mod（ms）,mod でいちばん長い処理,その時間（ms）");
}

void StageClock::mark(const char* name) {
    const auto t = Clock::now();
    const double sec = std::chrono::duration<double>(t - last_).count();
    last_ = t;
    for (int i = 0; i < count_; ++i)
        if (!std::strcmp(items_[i].name, name)) { items_[i].sec += sec; return; }
    if (count_ < static_cast<int>(std::size(items_))) items_[count_++] = {name, sec};
}

void StageClock::split(const char* from, const char* name, double sec) {
    if (sec <= 0 || count_ >= static_cast<int>(std::size(items_))) return;
    for (int i = 0; i < count_; ++i)
        if (!std::strcmp(items_[i].name, from)) {
            sec = std::min(sec, items_[i].sec);
            items_[i].sec -= sec;
            items_[count_++] = {name, sec};
            return;
        }
}

StageClock::Item StageClock::longest() const {
    Item best;
    for (int i = 0; i < count_; ++i)
        if (!best.name || items_[i].sec > best.sec) best = items_[i];
    return best;
}

void PerfLog::tick(bool fighting, double now, double modSec, const PerfInfo& info, const StageClock::Item& longest) {
    if (!fighting) {
        if (on_) finish();
        return;
    }
    if (!on_) {
        *this = PerfLog{};
        on_ = true;
        start_ = now;
    } else if (const double dt = now - last_; dt > 0 && dt <= kBreak) {
        ++frames_;
        time_ += dt;
        worst_ = std::max(worst_, dt);
        if (dt > kSlow) {
            ++slow_;
            // dt は前の tick の始めから今の tick の始めまで。中身は、前の tick の mod、そのあとの表示、ゲームの順
            if (slowRows_.size() < kSlowRows)
                slowRows_.push_back(info.clock + "," P4IM_VERSION "," + info.scene + "," + num(now - start_, 1) + "," + num(dt * 1000, 1) + "," +
                                    num(std::max(0.0, dt - prevMod_ - present_) * 1000, 1) + "," + num(present_ * 1000, 1) + "," + num(prevMod_ * 1000, 1) + "," +
                                    (prevLongest_.name ? tr(prevLongest_.name) : "-") + "," + num(prevLongest_.sec * 1000, 1));
        }
        mod_ += modSec;
        modWorst_ = std::max(modWorst_, modSec);
    }
    last_ = now;
    info_ = info;
    prevMod_ = modSec;
    prevLongest_ = longest;
    present_ = 0;
}

void PerfLog::finish() {
    on_ = false;
    if (time_ < kShortest || !frames_) return;
    auto opt = [](const std::optional<double>& v, int digits) { return v ? num(*v, digits) : std::string("-"); };
    line_ = info_.clock + "," P4IM_VERSION "," + info_.scene + "," + num(time_, 0) + "," + num(frames_ / time_, 1) + "," + num(slow_, 0) + "," +
            num(worst_ * 1000, 1) + "," + num(mod_ / frames_ * 1000, 2) + "," + num(modWorst_ * 1000, 2) + "," + opt(info_.net.pingAvg, 0) + "," +
            opt(info_.net.pingMax, 0) + "," + opt(info_.net.rollbackAvg, 1) + "," + opt(info_.net.rollbackMax, 0) + "," +
            (info_.delay < 0 ? "-" : num(info_.delay, 0));
    slowOut_ = std::move(slowRows_);
    slowRows_.clear();
}

}  // namespace p4im
