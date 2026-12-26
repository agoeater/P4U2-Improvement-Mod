#include "net_meter.hpp"

#include <algorithm>

namespace p4im {

NetMeter::NetMeter(double historySec) : historySec_(historySec > 1 ? historySec : 1) {}

void NetMeter::add(const NetSample& s) {
    // 時刻が戻ったら（タイマーのリセットなど）履歴を捨てる
    if (!history_.empty() && s.t < history_.back().t) history_.clear();
    history_.push_back(s);
    while (!history_.empty() && s.t - history_.front().t > historySec_) history_.pop_front();
    match_.push_back(s);
}

void NetMeter::startMatch() { match_.clear(); }

NetStats NetMeter::matchStats() const {
    NetStats st;
    st.samples = match_.size();
    double pingSum = 0, rbSum = 0;
    size_t pings = 0, rbs = 0;
    for (const auto& s : match_) {
        if (s.pingMs) {
            pingSum += *s.pingMs;
            ++pings;
            st.pingMin = std::min(st.pingMin.value_or(*s.pingMs), *s.pingMs);
            st.pingMax = std::max(st.pingMax.value_or(*s.pingMs), *s.pingMs);
        }
        if (s.rollback) {
            const double peak = s.rollbackPeak.value_or(*s.rollback);
            rbSum += *s.rollback;
            ++rbs;
            st.rollbackMax = std::max(st.rollbackMax.value_or(peak), peak);
        }
    }
    if (pings) st.pingAvg = pingSum / static_cast<double>(pings);
    if (rbs) st.rollbackAvg = rbSum / static_cast<double>(rbs);
    return st;
}

}  // namespace p4im
