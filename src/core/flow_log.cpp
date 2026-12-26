#include "flow_log.hpp"

#include <cstdio>

namespace p4im {

namespace {
constexpr int kBattle = 0xC;
constexpr size_t kMaxLines = 20000;  // 1 回の起動で残す行の上限
constexpr double kMaxBetween = 600;  // これより長く空いたら、続きの試合とは見ない
// 対戦の状態の中の位置
constexpr uint64_t kStep = 4, kNotice = 0xBC, kStage = 0xDC, kOn = 0x2D4, kRole = 0x2DC;
// 部屋の情報の中の位置
constexpr uint64_t kRoomKind = 0x18460, kRoomRule = 0x18464, kMembers = 0x18468, kSelfSlot = 0x18978, kSlots = 0x189B0;
constexpr uint64_t kSlotFlags = 0x38, kSlotSync = 0x67;
constexpr uint32_t kReady = 8, kFlagMask = 0x1100F;  // 側・席・準備完了・試合に選ばれた など、流れに関わる印だけ

std::string sec(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.2f", v);
    return b;
}
std::string hex(int v) {
    if (v == -1) return "-";
    char b[16];
    std::snprintf(b, sizeof b, "%X", static_cast<unsigned>(v));
    return b;
}
}  // namespace

std::string sceneName(int s) {
    switch (s) {
        case 7: return "キャラ選択";
        case 0xB: return "対戦カード";
        case kBattle: return "試合";
        case 0xD: return "勝利画面";
        case 0x19: return "メニュー・部屋";
        case 0x1B: return "ロビー";
        case 0x1C: return "試合結果";
    }
    return "場面0x" + hex(s);
}

bool FlowLog::Sample::operator==(const Sample& o) const {
    return scene == o.scene && state == o.state && step == o.step && stage == o.stage && on == o.on && role == o.role && notice == o.notice &&
           members == o.members && room == o.room && rotation == o.rotation && mySync == o.mySync && myFlags == o.myFlags && oppSync == o.oppSync && oppFlags == o.oppFlags;
}

FlowLog::Sample FlowLog::read(const IMemory& mem) const {
    Sample s;
    if (const auto a = resolve(cfg_.scene, mem)) s.scene = readAs<int32_t>(mem, *a).value_or(-1);
    const auto m = resolve(cfg_.match, mem), r = resolve(cfg_.session, mem);
    if (!m || !r) return s;
    auto i32 = [&](uint64_t a) { return readAs<int32_t>(mem, a).value_or(-1); };
    s.state = i32(*m);
    s.step = i32(*m + kStep);
    s.stage = i32(*m + kStage);
    s.on = i32(*m + kOn);
    s.role = i32(*m + kRole);
    s.notice = i32(*m + kNotice);
    s.room = i32(*r + kRoomKind);
    s.rotation = i32(*r + kRoomRule);
    if (const auto n = readAs<uint8_t>(mem, *r + kMembers)) s.members = *n;
    const uint64_t self = readAs<uint64_t>(mem, *r + kSelfSlot).value_or(0);
    const auto flags = self ? readAs<uint32_t>(mem, self + kSlotFlags) : std::nullopt;
    if (!flags) return s;
    s.myFlags = static_cast<int>(*flags & kFlagMask);
    if (const auto v = readAs<uint8_t>(mem, self + kSlotSync)) s.mySync = *v;
    const uint64_t other = *flags & 2 ? readAs<uint64_t>(mem, *r + kSlots + (*flags & 1 ? 0 : 8)).value_or(0) : 0;
    const auto theirs = other ? readAs<uint32_t>(mem, other + kSlotFlags) : std::nullopt;
    if (!theirs) return s;
    s.oppFlags = static_cast<int>(*theirs & kFlagMask);
    if (const auto v = readAs<uint8_t>(mem, other + kSlotSync)) s.oppSync = *v;
    return s;
}

void FlowLog::add(double now, const std::string& clock, const std::string& what) {
    if (count_ >= kMaxLines) return;
    if (++count_ == kMaxLines) { lines_.push_back("（行が多いので、ここで記録を止めます）"); return; }
    lines_.push_back(clock + "\t" + sec(now - from_) + "\t" + what);
}

void FlowLog::finish(double now, const std::string& clock, const char* how) {
    between_ = false;
    if (!parts_.empty()) parts_.back().sec += now - sceneAt_;
    std::string s = std::string("まとめ\t") + how + "\t合計 " + sec(now - endAt_) + " 秒";
    for (auto& p : parts_) s += " / " + sceneName(p.scene) + " " + sec(p.sec) + " 秒（ボタン " + std::to_string(p.presses) + " 回）";
    auto ready = [&](const char* who, double at) { if (at >= 0) s += std::string(" / ") + who + "の準備完了 " + sec(at) + " 秒後"; };
    ready("自分", myReady_);
    ready("相手", oppReady_);
    add(now, clock, s);
}

void FlowLog::tick(const IMemory& mem, double now, const std::string& clock, bool pressed) {
    if (!cfg_.flow || !cfg_.configured() || !cfg_.scene.valid) return;
    const Sample s = read(mem);
    const bool active = s.state > 0;
    if (!active) {
        if (between_) finish(now, clock, "次の試合なし");
        if (active_) add(now, clock, "オンライン終了");
        active_ = false;
        last_ = {};
        return;
    }
    if (!active_) {
        active_ = true;
        from_ = now;
        lines_.push_back("# 日時\t経過秒\t出来事\t場面\t状態/小状態/段階\t対戦中\t役\t知らせ\t人数\t部屋の種類\t交代\t自分の札（番号/印）\t相手の札（番号/印）");
    }

    const bool sceneChanged = s.scene != last_.scene;
    // 自分が対戦した試合だけ（観戦は数えない）
    if (sceneChanged && last_.scene == kBattle && last_.on > 0 && last_.role != 2) {
        between_ = true;
        endAt_ = sceneAt_ = now;
        myReady_ = oppReady_ = -1;
        parts_.assign(1, {s.scene, 0, 0});
    } else if (between_ && s.scene == kBattle) {
        finish(now, clock, "次の試合へ");
    } else if (between_ && now - endAt_ > kMaxBetween) {
        finish(now, clock, "時間切れ");
    } else if (between_ && sceneChanged) {
        parts_.back().sec += now - sceneAt_;
        sceneAt_ = now;
        parts_.push_back({s.scene, 0, 0});
    }
    if (between_) {
        auto rose = [](int before, int after) { return after != -1 && (after & kReady) && (before == -1 || !(before & kReady)); };
        // 前の試合の印が残っている間（部屋に戻るまで）は数えない
        if (s.scene == 0x19 && myReady_ < 0 && rose(last_.myFlags, s.myFlags)) myReady_ = now - endAt_;
        if (s.scene == 0x19 && oppReady_ < 0 && rose(last_.oppFlags, s.oppFlags)) oppReady_ = now - endAt_;
    }
    if (!(s == last_))
        add(now, clock, "変化\t" + sceneName(s.scene) + "\t" + hex(s.state) + "/" + hex(s.step) + "/" + hex(s.stage) + "\t" + hex(s.on) + "\t" + hex(s.role) + "\t" + hex(s.notice) +
                            "\t" + (s.members < 0 ? "-" : std::to_string(s.members)) + "\t" + hex(s.room) + "\t" + hex(s.rotation) + "\t" + hex(s.mySync) + "/" + hex(s.myFlags) +
                            "\t" + hex(s.oppSync) + "/" + hex(s.oppFlags));
    if (pressed && s.scene != kBattle) {
        add(now, clock, "ボタン\t" + sceneName(s.scene));
        if (between_) ++parts_.back().presses;
    }
    last_ = s;
}

std::vector<std::string> FlowLog::takeLines() {
    if (active_ && last_.scene == kBattle) return {};
    return std::exchange(lines_, {});
}

}  // namespace p4im
