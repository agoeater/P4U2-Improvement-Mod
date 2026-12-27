#include "auto_login.hpp"

namespace p4im {

namespace {
constexpr uint64_t kStep = 0x4, kQueue = 0x24, kQueueAt = 0xA4;
constexpr double kSettle = 0.5, kLimit = 90;  // メニューが落ち着くのを待つ時間、あきらめるまでの時間（秒）

// 状態 0・C・D・E は、つながっていない（ゲームの 0x1400BABF0 と同じ）
bool lost(int32_t s) { return s == 0 || (s >= 0xC && s <= 0xE); }
}  // namespace

void AutoLogin::tick(const IMemory& m, const AddrExpr& match, bool on, bool menu, double now) {
    if (on && !was_ && state_ == State::Failed) state_ = State::Waiting;  // 切って入れ直したら、もう一度試す
    was_ = on;
    const auto net = match.valid ? resolve(match, m) : std::nullopt;
    const auto s = net ? readAs<int32_t>(m, *net) : std::nullopt;
    if (!s) { since_ = -1; ask_ = false; return; }
    if (state_ == State::Asked) {
        const auto step = readAs<int32_t>(m, *net + kStep);
        if (*s == 1 && step && *step == 1) { state_ = State::Done; took_ = now - asked_; }
        else if ((lost(*s) && now - asked_ > 2) || now - asked_ > kLimit) state_ = State::Failed;
        return;
    }
    if (state_ != State::Waiting) return;
    if (!lost(*s) && *s != 2 && *s != 3) { state_ = State::Done; took_ = 0; return; }  // もう本人がつないだ。あとで切れても、つなぎ直さない
    const auto at = readAs<int32_t>(m, *net + kQueueAt);
    const auto next = at && *at >= 0 && *at < 32 ? readAs<int32_t>(m, *net + kQueue + 4 * static_cast<uint64_t>(*at)) : std::nullopt;
    if (!on || !menu || *s != 0 || !next || *next != 0) { since_ = -1; return; }
    if (since_ < 0) since_ = now;
    if (now - since_ < kSettle) return;
    state_ = State::Asked;
    asked_ = now;
    ask_ = true;
}

}  // namespace p4im
