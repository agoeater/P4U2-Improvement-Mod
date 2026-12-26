#include "frame_meter.hpp"

#include <algorithm>

namespace p4im {

FrameMeter::FrameMeter(size_t capacity) : cap_(capacity < 10 ? 10 : capacity) {}

void FrameMeter::clear() {
    frame_ = 0;
    for (int p = 0; p < 2; ++p) {
        rows_[p].clear(); inv_[p].clear(); bar_[p].clear(); barInv_[p].clear(); seg_[p] = Seg{}; late_[p] = Late{}; last_[p].reset(); freeAt_[p].reset(); guardEnd_[p].reset(); hp_[p].reset();
        stunned_[p] = guarding_[p] = hitting_[p] = dashing_[p] = false;
    }
    advantage_.reset();
    interaction_ = false;
    barFrom_ = barDropped_ = barGap_ = 0;
}

// frame_ はまだ今のフレームを足す前の値。行の i 番目はフレーム (frame_ - size + i)。[from, to) の was を kind に直す
void FrameMeter::relabel(int p, uint64_t from, uint64_t to, FrameKind was, FrameKind kind) {
    auto& row = rows_[p];
    const uint64_t firstFrame = frame_ - row.size();
    for (uint64_t f = std::max(from, firstFrame); f < std::min(to, frame_); ++f) {
        auto& k = row[static_cast<size_t>(f - firstFrame)];
        if (k == was) k = kind;
    }
    const uint64_t firstBar = barFrom_ + barDropped_;
    for (uint64_t f = std::max(from, firstBar); f < std::min(to, firstBar + bar_[p].size()); ++f) {
        auto& k = bar_[p][static_cast<size_t>(f - firstBar)];
        if (k == was) k = kind;
    }
}

// このフレームを、止めて見せるほうに足す（step のあと、frame_ を進める前に呼ぶ）
void FrameMeter::pushBar() {
    constexpr uint64_t kJoin = 20;  // 2 人とも動ける時間がこれより短ければ、続きの動きとして同じ棒に並べる
    if (rows_[0].back() == FrameKind::Idle && rows_[1].back() == FrameKind::Idle) { ++barGap_; return; }
    if (bar_[0].empty() || (barGap_ > kJoin && !lateHit_)) {
        for (int p = 0; p < 2; ++p) { bar_[p].clear(); barInv_[p].clear(); }
        barFrom_ = frame_;
        barDropped_ = barGap_ = 0;
    }
    for (uint64_t back = barGap_ + 1; back-- > 0;) {
        for (int p = 0; p < 2; ++p) {
            const bool have = back < rows_[p].size();
            bar_[p].push_back(have ? rows_[p][rows_[p].size() - 1 - static_cast<size_t>(back)] : FrameKind::Idle);
            barInv_[p].push_back(have ? inv_[p][inv_[p].size() - 1 - static_cast<size_t>(back)] : uint8_t{0});
        }
    }
    barGap_ = 0;
    while (bar_[0].size() > cap_) {
        for (int p = 0; p < 2; ++p) { bar_[p].pop_front(); barInv_[p].pop_front(); }
        ++barDropped_;
    }
}

MeterView FrameMeter::view(bool stop) const {
    constexpr uint64_t N = MeterView::kCells;
    MeterView v;
    v.ready = !rows_[0].empty();
    v.fixed = stop;
    for (int p = 0; p < 2; ++p) {
        const auto& row = stop ? bar_[p] : rows_[p];
        const auto& inv = stop ? barInv_[p] : inv_[p];
        const uint64_t dropped = stop ? barDropped_ : frame_ - row.size();
        const uint64_t total = dropped + row.size();
        if (row.empty()) continue;
        const uint64_t page = (total - 1) / N * N;  // 今の周の左端
        size_t run = 0;                             // 同じ色が続く所の始まり
        for (size_t i = 0; i < row.size(); ++i) {
            if (i && row[i] != row[i - 1]) run = i;
            const uint64_t at = dropped + i;
            if (total - at > N) continue;
            auto& c = v.cells[p][stop ? at % N : N - (total - at)];
            c.used = true;
            c.old = stop && at < page;
            c.kind = row[i];
            c.inv = inv[i];
            const bool end = i + 1 == row.size() || row[i + 1] != row[i];
            if (!end || row[i] == FrameKind::Idle || (run == 0 && dropped)) continue;  // 始まりを捨てた所は数えられない
            c.count = static_cast<int>(i - run) + 1;
            if (row[i] == FrameKind::Startup && i + 1 < row.size() && row[i + 1] == FrameKind::Active) ++c.count;
        }
    }
    return v;
}

// 本人の技が終わったあと（動ける・移動中など）に出ている、ペルソナや飛び道具の攻撃。扱ったら true
bool FrameMeter::pushLate(int p, const PlayerFrame& f) {
    constexpr uint64_t kMaxGap = 300;  // これより前の技の続きとは考えない（置いておく飛び道具など）
    Late& l = late_[p];
    if (!f.hitboxActive || f.bodyActive) return false;
    if (!l.on || frame_ - l.end > kMaxGap) return true;  // どの技のものか分からない。発生などは出さない
    if (!l.seg.sawActive) {
        l.seg.sawActive = true;
        l.seg.startup = static_cast<int>(frame_ - l.seg.start) + 1;
        l.seg.recovery = 0;
        relabel(p, l.seg.start, l.end, FrameKind::Busy, FrameKind::Startup);
    }
    lateHit_ = true;
    ++l.seg.active;
    last_[p] = MoveSummary{l.seg.startup, l.seg.active, l.seg.recovery};
    return true;
}

void FrameMeter::step(int p, const PlayerFrame& f) {
    Seg& s = seg_[p];
    FrameKind kind;
    if (f.hitstun || f.blockstun) {
        if (s.open && !s.stun && s.sawActive) {  // 技の途中で潰された
            last_[p] = MoveSummary{s.startup, s.active, 0};
        } else if (s.open && !s.stun) {
            relabel(p, s.start, frame_, FrameKind::Startup, FrameKind::Busy);
        }
        if (!s.open || !s.stun) { s = Seg{}; s.open = true; s.stun = true; s.start = frame_; }
        late_[p].on = false;
        kind = f.hitstun ? FrameKind::Hitstun : FrameKind::Blockstun;
    } else if (!f.actionable || (f.hitboxActive && (f.bodyActive || (s.open && !s.stun && !s.common)))) {
        // 移動などの途中で技を出したら、そこから数え直す
        if (!s.open || s.stun || (s.common && !f.common)) {
            if (s.open && !s.stun) relabel(p, s.start, frame_, FrameKind::Startup, FrameKind::Busy);
            s = Seg{}; s.open = true; s.start = frame_; s.common = f.common;
        }
        if (!s.common) late_[p].on = false;
        if (s.common && pushLate(p, f)) {
            kind = FrameKind::Active;
        } else if (f.hitboxActive) {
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
            else relabel(p, s.start, frame_, FrameKind::Startup, FrameKind::Busy);
            if (!s.common) late_[p] = Late{true, s, frame_};
        }
        s = Seg{};
        kind = pushLate(p, f) ? FrameKind::Active : FrameKind::Idle;
    }
    rows_[p].push_back(kind);
    inv_[p].push_back(f.invulnerable);
    while (rows_[p].size() > cap_) rows_[p].pop_front();
    while (inv_[p].size() > cap_) inv_[p].pop_front();
}

void FrameMeter::push(const PlayerFrame& p1, const PlayerFrame& p2) {
    const PlayerFrame* f[2] = {&p1, &p2};
    bool stunned[2], free[2];
    for (int p = 0; p < 2; ++p) {
        stunned[p] = f[p]->hitstun || f[p]->blockstun;
        // ダッシュ（ダッシュキャンセルも）: 止まるのを待たなくても、技を出せるようになったら動ける。
        // その印が付くフレームで技を出すと印は見えないので、ダッシュからほかの動きに変わったことでも分かる
        const bool dash = f[p]->dashing ? f[p]->dashReady : dashing_[p];
        free[p] = !stunned[p] && (f[p]->actionable || dash);  // ペルソナや飛び道具の判定が残っていても、本人が動けるなら動ける
    }
    for (int p = 0; p < 2; ++p) {
        const int foe = 1 - p;
        // 当たった・ガードした: 新しくのけぞった、体力が減った、のけぞり中に次の攻撃判定が出た
        const bool hurt = f[p]->hp && hp_[p] && *f[p]->hp < *hp_[p];
        const bool contact = stunned[p] && (!stunned_[p] || hurt || (f[foe]->hitboxActive && !hitting_[foe]));
        if (contact) { interaction_ = true; freeAt_[0].reset(); freeAt_[1].reset(); guardEnd_[foe].reset(); }
        if (stunned[p]) guardEnd_[p].reset();
        else if (stunned_[p] && guarding_[p]) guardEnd_[p] = frame_;
    }
    if (interaction_) {
        for (int p = 0; p < 2; ++p) {
            if (stunned[p]) freeAt_[p].reset();
            else if (free[p] && !freeAt_[p]) freeAt_[p] = frame_;
            // ガードのあと、動ける状態をはさまずに反撃した: 反撃を出せた＝ガード硬直が終わったときに動けた
            else if (!freeAt_[p] && guardEnd_[p] && f[p]->hitboxActive) freeAt_[p] = guardEnd_[p];
        }
    }
    for (int p = 0; p < 2; ++p) {
        if (free[p]) guardEnd_[p].reset();
        stunned_[p] = stunned[p];
        guarding_[p] = f[p]->blockstun && !f[p]->hitstun;
        hitting_[p] = f[p]->hitboxActive;
        dashing_[p] = f[p]->dashing;
        hp_[p] = f[p]->hp;
    }
    lateHit_ = false;
    for (int p = 0; p < 2; ++p) step(p, *f[p]);
    pushBar();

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
