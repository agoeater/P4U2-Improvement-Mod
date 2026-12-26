#include "room_mods.hpp"

#include <algorithm>

#include "join_notice.hpp"

namespace p4im {

namespace {
// 部屋の情報の中の位置
constexpr uint64_t kInRoom = 0x18430, kKind = 0x18460, kCards = 0x18478, kCardStride = 0xA0, kSelf = 0x18978;
constexpr uint32_t kKindMask = 0xF, kKindPlayer = 1;  // 0 = ランクマッチ、1 = プレイヤーマッチ
// 参加者の札の中の位置
constexpr uint64_t kState = 2, kId = 8;
constexpr uint64_t kUser = 0x01100001;  // Steam の番号の上の 32 ビット（ふつうの利用者）
constexpr int kHere = 2, kStateRoom = 7;
constexpr double kEvery = 0.1, kGone = 2, kEarly = 10, kReplyGap = 1;
constexpr double kHelloGap[] = {3, 6, 12};            // 返事が無いとき、次に送るまでの秒数
constexpr int kTries = 4, kPerTick = 16;
constexpr size_t kMaxEarly = 16;
const std::string kHello("P4IM\x01\x01\x00\x00", 8), kWelcome("P4IM\x01\x02\x00\x00", 8);
}  // namespace

void RoomMods::reset() {
    started_ = false;
    found_ = 0;
    next_ = 0;
    away_ = -1;
    self_ = 0;
    people_.clear();
    early_.clear();
    names_.clear();
}

void RoomMods::read(const IMemory& mem, uint64_t room, double now) {
    // 読めなかった間は「いなかった」と数えない
    if (started_ && now - read_ > kEvery * 3) for (auto& [id, p] : people_) p.seen += now - read_;
    read_ = now;
    started_ = true;
    for (int i = 0; i < kRoomSlots; ++i) {
        const uint64_t card = room + kCards + kCardStride * static_cast<uint64_t>(i);
        if (readAs<uint16_t>(mem, card + kState).value_or(0) != kHere) continue;
        const uint64_t id = readAs<uint64_t>(mem, card + kId).value_or(0);
        if (id >> 32 != kUser || id == self_) continue;
        const auto [it, fresh] = people_.try_emplace(id);
        it->second.seen = now;
        if (fresh) it->second.nextHello = now;
        if (const auto e = early_.find(id); e != early_.end()) {
            if (!it->second.mod) { it->second.mod = true; ++found_; }
            it->second.reply = true;
            early_.erase(e);
        }
    }
    for (auto it = people_.begin(); it != people_.end();) it = now - it->second.seen >= kGone ? people_.erase(it) : std::next(it);
    for (auto it = early_.begin(); it != early_.end();) it = now - it->second >= kEarly ? early_.erase(it) : std::next(it);
}

void RoomMods::tick(const IMemory& mem, const AddrExpr& roomAt, const AddrExpr& matchAt, bool on, double now, ShareTransport* net, uint64_t known) {
    if (!on || !net || now < last_) { reset(); last_ = now; return; }
    last_ = now;
    if (now >= next_) {
        next_ = now + kEvery;
        const auto room = resolve(roomAt, mem), match = resolve(matchAt, mem);
        const uint64_t card = room ? readAs<uint64_t>(mem, *room + kSelf).value_or(0) : 0;
        const uint64_t self = card ? readAs<uint64_t>(mem, card + kId).value_or(0) : 0;
        // 札から読んだ自分の番号が Steam の言う番号と同じときだけ。違えば、読んでいる場所が正しくない
        const bool in = room && match && readAs<int32_t>(mem, *match).value_or(0) == kStateRoom && readAs<int32_t>(mem, *room + kInRoom).value_or(0) &&
                        (readAs<uint32_t>(mem, *room + kKind).value_or(0) & kKindMask) == kKindPlayer && self && self == net->selfId();
        if (in) {
            self_ = self;
            away_ = -1;
            read(mem, *room, now);
        } else if (started_) {
            if (away_ < 0) away_ = now;
            if (now - away_ >= kGone) reset();
        }
    }
    if (!started_ || away_ >= 0) return;

    uint64_t from = 0;
    std::string b;
    for (int i = 0; i < kPerTick && net->receive(&from, &b); ++i) {
        const bool hello = b == kHello;
        if (!hello && b != kWelcome) continue;
        const auto it = people_.find(from);
        if (it == people_.end()) {  // 一覧に出るまで待つ。知らない人には返事をしない
            if (hello && early_.size() < kMaxEarly) early_[from] = now;
            continue;
        }
        if (!it->second.mod) { it->second.mod = true; ++found_; }
        it->second.reply |= hello;
    }
    names_.clear();
    for (auto& [id, p] : people_) {
        if (id == known && !p.mod) { p.mod = true; ++found_; }
        if (p.reply && now >= p.nextReply) {
            p.nextReply = now + kReplyGap;
            p.reply = !net->send(id, kWelcome);
        }
        if (!p.mod && p.tries < kTries && now >= p.nextHello) {
            net->send(id, kHello);
            p.nextHello = now + kHelloGap[std::min(p.tries, 2)];
            ++p.tries;
        }
        if (!p.mod) continue;
        if (p.name.empty() && nameOf_) p.name = cleanName(nameOf_(id));
        names_.push_back(p.name);
    }
}

}  // namespace p4im
