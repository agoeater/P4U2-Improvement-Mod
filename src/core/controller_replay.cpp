// リプレイ: 巻き戻しと、途中からの操作。
// リプレイの再生は「1 フレームに 1 つずつ入力の表を読む」だけなので、今のフレームから先を自分の入力に書き換えると、
// そこから自分で動かせる。巻き戻しは 1 秒ごとに取っておいた状態を戻す（入力の表と再生位置も状態に含まれる）。
#include <algorithm>
#include <cstdio>

#include "controller.hpp"
#include "i18n.hpp"

namespace p4im {

ReplayConfig ReplayConfig::fromIni(const Ini& ini, std::vector<std::string>* w) {
    ReplayConfig c;
    const std::string s = ini.get("replay", "manager");
    if (!s.empty()) {
        c.manager = AddrExpr::parse(s);
        if (!c.manager.valid && w) w->push_back(tr("[replay] manager のアドレス式が読めません"));
    }
    c.frame = ini.getInt("replay", "frame", 0);
    c.round = ini.getInt("replay", "round", 0);
    c.control = ini.getInt("replay", "control", 0);
    c.inputs = ini.getInt("replay", "inputs", 0);
    c.inputFrames = static_cast<int>(ini.getInt("replay", "input_frames", 9000));
    c.length = ini.getInt("replay", "length", 0);
    c.lengthStride = ini.getInt("replay", "length_stride", 0);
    c.side = ini.getInt("replay", "side", 1) == 2 ? 1 : 0;
    c.archive = ini.getBool("replay", "archive", true);
    if (c.inputFrames < 1 || c.inputFrames > 100000) c.inputFrames = 9000;
    return c;
}

bool Controller::replayAllowed() const {
    return s_.tools.enabled && perm_.replayWrites && s_.replay.configured() && s_.tools.stateManager.valid && statesUsable_;
}

std::optional<Controller::ReplayPos> Controller::replayPos(const IMemory& mem) const {
    const auto& c = s_.replay;
    auto m = resolve(c.manager, mem);
    if (!m) return std::nullopt;
    auto f = readAs<int32_t>(mem, *m + static_cast<uint64_t>(c.frame)), r = readAs<int32_t>(mem, *m + static_cast<uint64_t>(c.round));
    if (!f || !r || *f < 0 || *r < 0 || *r > 10) return std::nullopt;
    return ReplayPos{*m, *f, *r};
}

void Controller::clearReplay() {
    marks_.clear();
    replayPoint_.reset();
    replayTaking_ = replayFailed_ = false;
    replayRound_ = -1;
    replaySink_.reset();
}

bool Controller::captureMark(const IMemory& mem, const ReplayPos& at, ReplayMark& out) {
    auto mgr = resolve(s_.tools.stateManager, mem);
    if (!mgr) return false;
    out.frame = at.frame;
    out.round = at.round;
    return captureState(mem, *mgr, matchIdentity(mem), out.state, marks_.empty() ? nullptr : &marks_.back().state, &out.added, stateModels(mem)) == StateResult::Ok;
}

void Controller::tickReplay(const IMemory& mem, bool advanced, IMemoryWriter* writer) {
    replaySink_.reset();
    if (!replayAllowed() || !writer) { clearReplay(); return; }
    const auto at = replayPos(mem);
    if (!at) return;
    if (!replayTaking_) {
        if (!marks_.empty() && (marks_.back().round != at->round || at->frame < marks_.front().frame)) marks_.clear();
        if (!advanced || replayFailed_ || at->frame <= 0 || (!marks_.empty() && at->frame < marks_.back().frame + 60)) return;
        ReplayMark m;
        if (!captureMark(mem, *at, m)) { replayFailed_ = true; return; }
        marks_.push_back(std::move(m));
        size_t total = 0;
        for (auto& k : marks_) total += k.added;
        while (marks_.size() > 1 && (marks_.size() > 100 || total > 384u * 1024 * 1024)) {
            total -= std::min(total, marks_.front().added);
            marks_.pop_front();
        }
        return;
    }
    // 操作中: 今のフレームから先に自分の入力を書く
    const auto& c = s_.replay;
    auto table = [&](int side) { return at->base + static_cast<uint64_t>(c.inputs) + static_cast<uint64_t>(at->round * 2 + side) * static_cast<uint64_t>(c.inputFrames) * 2; };
    if (replayRound_ != at->round) {  // 記録の終わりから先は、両方とも「入力なし」で伸ばしておく
        replayRound_ = at->round;
        const uint64_t lenAddr = at->base + static_cast<uint64_t>(c.length) + static_cast<uint64_t>(at->round) * static_cast<uint64_t>(c.lengthStride);
        const int32_t len = std::clamp(readAs<int32_t>(mem, lenAddr).value_or(0), 0, c.inputFrames), full = c.inputFrames;
        const std::vector<uint16_t> rest(static_cast<size_t>(full - len), 5);
        bool ok = true;
        for (int side : {0, 1})
            if (!rest.empty()) ok = ok && writer->writeBulk(table(side) + 2 * static_cast<uint64_t>(len), rest.data(), rest.size() * 2);
        if (!ok || !writer->write(lenAddr, &full, 4)) { replayTaking_ = false; toolMessage(tr("リプレイに書き込めませんでした")); return; }
    }
    if (c.control > 0) {  // 停止や早送りになっていたら、ふつうの速さに戻す
        const int32_t zero = 0;
        writer->write(at->base + static_cast<uint64_t>(c.control), &zero, 4);
    }
    const uint16_t v = anyMenuOpen() ? 5 : gameBitsToInput((padBits_ == ~0u ? 0 : padBits_) | keyBits_);
    for (int k = 0; k < 3 && at->frame + k < c.inputFrames; ++k)
        writer->write(table(c.side) + 2 * static_cast<uint64_t>(at->frame + k), &v, 2);
    if (at->frame < c.inputFrames && !anyMenuOpen()) replaySink_ = table(c.side) + 2 * static_cast<uint64_t>(at->frame);
}

bool Controller::restoreMark(const IMemory& mem, IMemoryWriter* writer, const ReplayMark& m) {
    auto mgr = resolve(s_.tools.stateManager, mem);
    if (!mgr || !writer) return false;
    const auto from = replayPos(mem);
    const auto r = restoreState(mem, *writer, *mgr, matchIdentity(mem), m.state, stateModels(mem));
    if (r != StateResult::Ok) { toolMessage(r == StateResult::ModelGone ? tr("3D の演出が出ている場面には戻せません") : tr("戻せませんでした")); return false; }
    const auto now = replayPos(mem);
    char note[160];
    std::snprintf(note, sizeof note, "replay restore: round %d frame %d -> round %d frame %d (now %d/%d), %zu ranges, %zu pages, %zu models", from ? from->round : -1, from ? from->frame : -1,
                  m.round, m.frame, now ? now->round : -1, now ? now->frame : -1, m.state.regions.size(), m.state.pages.size(), m.state.models.size());
    replayNote_ = note;
    afterStateLoaded();
    replayRound_ = -1;
    return true;
}

void Controller::replaySeek(const IMemory& mem, IMemoryWriter* writer, int steps) {
    const auto at = replayAllowed() ? replayPos(mem) : std::nullopt;
    if (!at) { toolMessage(tr("リプレイを再生しているときに使えます")); return; }
    if (marks_.empty()) { toolMessage(replayFailed_ ? tr("この場面では巻き戻せません") : tr("まだ戻せるところがありません")); return; }
    int i = -1;
    if (steps < 0) {
        for (size_t k = 0; k < marks_.size(); ++k) if (marks_[k].frame <= at->frame - 30) i = static_cast<int>(k);
        i = std::max(0, i + 1 + steps);
    } else {
        for (size_t k = 0; k < marks_.size() && i < 0; ++k) if (marks_[k].frame > at->frame + 10) i = static_cast<int>(k);
        if (i < 0) { toolMessage(tr("ここから先は、まだ再生していません")); return; }
        i = std::min(static_cast<int>(marks_.size()) - 1, i + steps - 1);
    }
    // 3D の演出の途中だった場面には戻せないので、いちばん近い、戻せる場面にする（まず同じ向き、無ければ反対側）
    const auto models = stateModels(mem);
    const int n = static_cast<int>(marks_.size()), dir = steps < 0 ? -1 : 1;
    auto fits = [&](int k) {
        const auto& m = marks_[static_cast<size_t>(k)];
        return (steps < 0 ? m.frame <= at->frame - 30 || k == 0 : m.frame > at->frame + 10) && stateModelsAlive(mem, m.state, models);
    };
    int pick = i;
    while (pick >= 0 && pick < n && !fits(pick)) pick += dir;
    if (pick < 0 || pick >= n) for (pick = i - dir; pick >= 0 && pick < n && !fits(pick);) pick -= dir;
    if (pick < 0 || pick >= n) { toolMessage(tr("3D の演出が出ている場面には戻せません")); return; }
    i = pick;
    replayTaking_ = false;
    const int from = at->frame, to = marks_[static_cast<size_t>(i)].frame;
    if (!restoreMark(mem, writer, marks_[static_cast<size_t>(i)])) return;
    char sec[32];
    std::snprintf(sec, sizeof sec, "%.1f", std::abs(from - to) / 60.0);
    toolMessage(to <= from ? trf("{0} 秒戻しました", sec) : trf("{0} 秒進めました", sec));
}

void Controller::replayStart(const IMemory& mem, IMemoryWriter* writer) {
    if (replayTaking_) {  // やめる: 始めたところから、元のリプレイの続きにする
        replayTaking_ = false;
        if (replayPoint_ && restoreMark(mem, writer, *replayPoint_)) toolMessage(tr("元のリプレイに戻しました"));
        return;
    }
    const auto at = replayAllowed() ? replayPos(mem) : std::nullopt;
    ReplayMark m;
    if (!at || !captureMark(mem, *at, m)) { toolMessage(tr("ここからは操作できません")); return; }
    replayPoint_ = std::move(m);
    replayTaking_ = true;
    replayRound_ = -1;
    holdTicks_ = kReplayHold;
    paused_ = false;
    closeTools();
    toolMessage(trf("{0} を操作します", s_.replay.side ? "2P" : "1P"));
}

void Controller::replayRetry(const IMemory& mem, IMemoryWriter* writer) {
    if (!replayAllowed() || !replayPoint_) { toolMessage(tr("まだ操作を始めていません")); return; }
    if (!restoreMark(mem, writer, *replayPoint_)) return;
    replayTaking_ = true;
    holdTicks_ = kReplayHold;
    paused_ = false;
    closeTools();
    toolMessage(tr("始めたところに戻しました"));
}

}  // namespace p4im
