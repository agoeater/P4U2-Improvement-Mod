#include "frame_meter.hpp"

#include <algorithm>

namespace p4im {

FrameMeter::FrameMeter(size_t capacity) : cap_(capacity < 10 ? 10 : capacity) {}

void FrameMeter::clear() {
    frame_ = 0;
    for (int p = 0; p < 2; ++p) {
        rows_[p].clear(); inv_[p].clear(); seg_[p] = Seg{}; last_[p].reset(); freeAt_[p].reset();
    }
    advantage_.reset();
    interaction_ = false;
}

// frame_ はまだ今のフレームを足す前の値。行の i 番目はフレーム (frame_ - size + i)。
void FrameMeter::relabel(int p, uint64_t from, FrameKind kind) {
    auto& row = rows_[p];
    const uint64_t firstFrame = frame_ - row.size();
    for (uint64_t f = std::max(from, firstFrame); f < frame_; ++f) {
        auto& k = row[static_cast<size_t>(f - firstFrame)];
        if (k == FrameKind::Startup) k = kind;
    }
}

void FrameMeter::step(int p, const PlayerFrame& f) {
    Seg& s = seg_[p];
    FrameKind kind;
    if (f.hitstun || f.blockstun) {
        if (s.open && !s.stun && s.sawActive) {  // 技の途中で潰された
            last_[p] = MoveSummary{s.startup, s.active, 0};
        } else if (s.open && !s.stun) {
            relabel(p, s.start, FrameKind::Busy);
        }
        if (!s.open || !s.stun) { s = Seg{}; s.open = true; s.stun = true; s.start = frame_; }
        kind = f.hitstun ? FrameKind::Hitstun : FrameKind::Blockstun;
    } else if (!f.actionable || f.hitboxActive) {
        if (!s.open || s.stun) { s = Seg{}; s.open = true; s.start = frame_; }
        if (f.hitboxActive) {
            if (!s.sawActive) { s.startup = static_cast<int>(frame_ - s.start) + 1; s.sawActive = true; }
            ++s.active;
            s.recovery = 0;
            kind = FrameKind::Active;
        } else if (s.sawActive) {
            ++s.recovery;
            kind = FrameKind::Recovery;
        } else {
            kind = FrameKind::Startup;  // 攻撃判定が出ないまま終われば後で Busy に直す
        }
    } else {
        if (s.open && !s.stun) {
            if (s.sawActive) last_[p] = MoveSummary{s.startup, s.active, s.recovery};
            else relabel(p, s.start, FrameKind::Busy);
        }
        s = Seg{};
        kind = FrameKind::Idle;
    }
    rows_[p].push_back(kind);
    inv_[p].push_back(f.invulnerable);
    while (rows_[p].size() > cap_) rows_[p].pop_front();
    while (inv_[p].size() > cap_) inv_[p].pop_front();
}

void FrameMeter::push(const PlayerFrame& p1, const PlayerFrame& p2) {
    const PlayerFrame* f[2] = {&p1, &p2};
    const bool stunned[2] = {p1.hitstun || p1.blockstun, p2.hitstun || p2.blockstun};
    const bool free[2] = {!stunned[0] && p1.actionable && !p1.hitboxActive,
                          !stunned[1] && p2.actionable && !p2.hitboxActive};

    if ((stunned[0] || stunned[1]) && !interaction_) {
        interaction_ = true;
        for (int p = 0; p < 2; ++p) freeAt_[p] = free[p] ? std::optional<uint64_t>(frame_) : std::nullopt;
    }
    if (interaction_) {
        for (int p = 0; p < 2; ++p) {
            if (stunned[p]) freeAt_[p].reset();
            else if (free[p] && !freeAt_[p]) freeAt_[p] = frame_;
        }
    }
    for (int p = 0; p < 2; ++p) step(p, *f[p]);

    if (interaction_ && !stunned[0] && !stunned[1] && freeAt_[0] && freeAt_[1]) {
        advantage_ = static_cast<int>(static_cast<int64_t>(*freeAt_[1]) - static_cast<int64_t>(*freeAt_[0]));
        interaction_ = false;
        freeAt_[0].reset();
        freeAt_[1].reset();
    }
    ++frame_;
}

void DamageTracker::reset() {
    prevHp_.reset();
    combo_ = lastCombo_ = lastHit_ = best_ = 0;
    hits_ = 0;
    inCombo_ = false;
}

void DamageTracker::push(std::optional<int64_t> hp, bool actionable) {
    bool damagedNow = false;
    if (hp && prevHp_) {
        if (*hp < *prevHp_) {
            const int64_t dmg = *prevHp_ - *hp;
            if (!inCombo_) { inCombo_ = true; combo_ = 0; hits_ = 0; }
            combo_ += dmg;
            lastHit_ = dmg;
            ++hits_;
            damagedNow = true;
        } else if (*hp > *prevHp_ && inCombo_) {
            // トレーニングの体力回復など。コンボはそこで終わり。
            lastCombo_ = combo_;
            best_ = std::max(best_, combo_);
            inCombo_ = false;
        }
    }
    if (inCombo_ && actionable && !damagedNow) {
        lastCombo_ = combo_;
        best_ = std::max(best_, combo_);
        inCombo_ = false;
    }
    if (hp) prevHp_ = hp;
}

}  // namespace p4im
