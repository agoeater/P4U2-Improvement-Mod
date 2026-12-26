#include "join_notice.hpp"

#include <algorithm>

namespace p4im {

namespace {
// 部屋の情報の中の位置
constexpr uint64_t kInRoom = 0x18430, kCards = 0x18478, kCardStride = 0xA0, kSelf = 0x18978, kHost = 0x18980;
// 参加者の札の中の位置
constexpr uint64_t kState = 2, kId = 8, kPing = 0x62;
constexpr uint64_t kUser = 0x01100001;  // Steam の番号の上の 32 ビット（ふつうの利用者）
constexpr int kHere = 2;
constexpr double kEvery = 0.1;          // 一覧を見る間隔（秒）
constexpr size_t kLines = 3, kNameMax = 20;
}  // namespace

int pingBars(int ms) { return ms < 60 ? 4 : ms < 100 ? 3 : ms < 200 ? 2 : ms < 300 ? 1 : 0; }

std::string cleanName(const std::string& s) {
    std::string out;
    size_t n = 0;
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<uint8_t>(s[i]);
        const size_t len = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 0;
        bool ok = len && i + len <= s.size();
        for (size_t k = 1; ok && k < len; ++k) ok = (static_cast<uint8_t>(s[i + k]) & 0xC0) == 0x80;
        if (!ok) { ++i; continue; }
        const std::string ch = s.substr(i, len);
        i += len;
        if (c < 0x20 || c == 0x7F || (c == 0xC2 && static_cast<uint8_t>(ch[1]) < 0xA0)) continue;
        // 文字の向きを変える記号や、幅のない記号（表示を崩せるもの）
        if (len == 3 && c == 0xE2 && ((ch[1] == '\x80' && static_cast<uint8_t>(ch[2]) >= 0x8B && static_cast<uint8_t>(ch[2]) <= 0xAE && (static_cast<uint8_t>(ch[2]) <= 0x8F || static_cast<uint8_t>(ch[2]) >= 0xA8)) || ch[1] == '\x81')) continue;
        if (n++ == kNameMax) { out += "…"; break; }
        out += ch;
    }
    const size_t a = out.find_first_not_of(' ');
    return a == std::string::npos ? "" : out.substr(a, out.find_last_not_of(' ') - a + 1);
}

void JoinNotice::reset() {
    started_ = false;
    joined_ = 0;
    next_ = 0;
    seen_.clear();
    entries_.clear();
    lines_.clear();
}

void JoinNotice::tick(const IMemory& mem, const AddrExpr& session, bool on, double now) {
    if (!on || now < last_) { reset(); last_ = now; return; }
    last_ = now;
    if (now < next_) return;
    next_ = now + kEvery;
    const auto room = resolve(session, mem);
    if (!room || !readAs<int32_t>(mem, *room + kInRoom).value_or(0)) return;  // 一瞬読めないだけなら、覚えたことは残す
    const uint64_t self = readAs<uint64_t>(mem, *room + kSelf).value_or(0), host = readAs<uint64_t>(mem, *room + kHost).value_or(0);
    if (!self) return;

    std::map<uint64_t, int> here;  // 今いる人と ping
    for (int i = 0; i < kRoomSlots; ++i) {
        const uint64_t card = *room + kCards + kCardStride * static_cast<uint64_t>(i);
        if (card == self || readAs<uint16_t>(mem, card + kState).value_or(0) != kHere) continue;
        const uint64_t id = readAs<uint64_t>(mem, card + kId).value_or(0);
        if (id >> 32 != kUser) continue;
        const int ms = readAs<int16_t>(mem, card + kPing).value_or(-1);
        here[id] = ms >= 0 && ms < 10000 ? ms : -1;
    }

    // 読めなかった間は「いなかった」と数えない（数えると、前からいる人を入り直しと間違える）
    if (started_ && now - read_ > kEvery * 3) for (auto& [id, at] : seen_) at += now - read_;
    read_ = now;

    for (auto& [id, ms] : here) {
        const auto old = seen_.find(id);
        const bool fresh = old == seen_.end() || now - old->second >= kJoinGap;
        seen_[id] = now;
        if (!started_ || !fresh) continue;
        ++joined_;
        entries_.erase(std::remove_if(entries_.begin(), entries_.end(), [&, who = id](const Entry& e) { return e.id == who; }), entries_.end());
        Entry e{id, {}, now + kJoinShow, now + kJoinWait};
        e.line.since = now;
        entries_.push_back(e);
        if (entries_.size() > kLines) entries_.erase(entries_.begin());
    }
    started_ = true;

    for (auto& e : entries_) {
        if (e.line.name.empty() && nameOf_) e.line.name = cleanName(nameOf_(e.id));
        e.line.toMe = self == host;
        const auto it = here.find(e.id);
        e.line.left = it == here.end();
        if (e.line.left) { e.limit = std::min(e.limit, std::max(e.until, now + kJoinPingShow)); continue; }
        if (it->second < 0) continue;
        if (e.line.ping < 0) e.until = std::max(e.until, now + kJoinPingShow);
        e.line.ping = it->second;
    }
    // ping が分かるまでは、上限まで待つ
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return now >= (e.line.ping < 0 ? e.limit : e.until); }), entries_.end());
    lines_.clear();
    for (auto& e : entries_) lines_.push_back(e.line);
}

}  // namespace p4im
