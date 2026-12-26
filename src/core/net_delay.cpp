#include "net_delay.hpp"

#include <algorithm>

namespace p4im {

namespace {
// 部屋の情報の中の位置
constexpr uint64_t kCounts = 0x18384;   // 届いている入力の数。u16、ラウンドの表 2 つ x 2 人
constexpr uint64_t kTable = 0x18394;    // 使っているラウンドの表（u8、0 か 1）。準備のたびに入れ替わる
constexpr uint64_t kFrame = 0x1839C;    // 今のフレーム（u16）
constexpr uint64_t kDirect = 0x183C4;   // 1・2 のビット = 両者と直接つながっている
constexpr uint64_t kStarted = 0x183CC;  // 最初の入力がそろって、動き出した
constexpr int kSceneSelect = 7, kSceneCard = 0xB, kSceneBattle = 0xC;
constexpr double kRepeat = 0.5;

constexpr uint32_t both(int v) { return static_cast<uint32_t>(v) | static_cast<uint32_t>(v) << 16; }

struct Round { int table = -1; uint32_t counts = 0; int frame = -1; bool started = false; };
std::optional<Round> readRound(const IMemory& m, uint64_t room) {
    const auto t = readAs<uint8_t>(m, room + kTable);
    if (!t || *t > 1) return std::nullopt;
    const auto c = readAs<uint32_t>(m, room + kCounts + *t * 4ull);
    const auto f = readAs<uint16_t>(m, room + kFrame);
    const auto s = readAs<int32_t>(m, room + kStarted);
    if (!c || !f || !s) return std::nullopt;
    return Round{*t, *c, *f, *s != 0};
}
// ラウンドの始まりの状態。0 フレームのときだけ、1 フレーム目から始める（わけは net_delay.hpp）
struct Start { uint32_t counts; uint16_t frame; int32_t started; };
Start startOf(int code) { return code == kDelayZero ? Start{both(1), 1, 1} : Start{both(code), 0, 0}; }
// 準備が終わったばかりで、まだどちらの入力も書かれていない
bool untouched(const Round& r, int code) {
    const Start s = startOf(code);
    return r.counts == s.counts && r.frame == s.frame && r.started == (s.started != 0);
}
bool writeStart(IMemoryWriter& w, uint64_t room, int table, int from, int to) {
    const auto put = [&](const Start& s) {
        return w.write(room + kCounts + static_cast<uint64_t>(table) * 4, &s.counts, 4) && w.write(room + kFrame, &s.frame, 2) && w.write(room + kStarted, &s.started, 4);
    };
    if (put(startOf(to))) return true;
    put(startOf(from));  // 途中で書けなくなったら、元に戻す
    return false;
}
}  // namespace

void NetDelay::newMatch() {
    const uint8_t n = nonce_ == 255 ? 1 : static_cast<uint8_t>(nonce_ + 1);  // 前の試合の返事と混ざらないように、試合ごとに変える
    *this = NetDelay{};
    nonce_ = n;
}

void NetDelay::tick(const IMemory& m, IMemoryWriter* w, const AddrExpr& roomExpr, const In& in, Share& share) {
    const bool battle = in.online && in.scene == kSceneBattle;
    if (!nonce_ || !in.online || (locked_ && !battle)) newMatch();
    const auto room = resolve(roomExpr, m);
    if (!in.online || !room) return;

    while (const auto n = share.takeDelay()) {
        peer_ = *n;
        if (peer_.want > kDelayZero) peer_.want = 0;
    }
    while (const auto d = share.takeDelayRound()) { peerDone_ = *d; compared_ = false; }

    if (!battle) {
        // 直接つながっていない部屋では、ゲームが準備の直後に数を送ってしまい、間に合わない
        const bool direct = (readAs<int32_t>(m, *room + kDirect).value_or(0) & 3) == 3;
        const bool open = in.usable && w && direct;
        if (!open && agreed_ && in.scene != kSceneSelect) return;  // 対戦カードに入ってからは、合図が切れても約束は変えない（相手は守るつもりでいる）
        // 選ぶのはキャラ選択まで。対戦カードに入ったら変えない（約束の途中で値が動かないように）
        if (!open || !mine_.nonce) mine_.want = 0;
        if (open && (in.scene == kSceneSelect || !mine_.nonce)) mine_.want = static_cast<uint8_t>(in.want > 0 && in.want <= kDelayZero ? in.want : 0);
        mine_.nonce = open ? nonce_ : 0;
        mine_.seenNonce = peer_.nonce;
        mine_.seenWant = peer_.want;
        if (in.usable && (in.scene == kSceneSelect || in.scene == kSceneCard) && (mine_.want || peer_.nonce) && (!(mine_ == sent_) || in.now >= next_)) {
            share.postDelay(mine_);
            sent_ = mine_;
            next_ = in.now + kRepeat;
        }
        const bool ok = mine_.nonce && mine_.want && peer_.nonce && peer_.want && peer_.seenNonce == mine_.nonce && peer_.seenWant == mine_.want;
        agreed_ = ok ? delayCode(std::max(delayFrames(mine_.want), delayFrames(peer_.want))) : 0;
        if (const auto r = readRound(m, *room)) table_ = r->counts ? r->table : -1;  // 前の試合の残りを、始まったラウンドと間違えない
        return;
    }
    locked_ = true;
    startRound(m, w, *room, share);
    compare(m, w, *room);
}

void NetDelay::startRound(const IMemory& m, IMemoryWriter* w, uint64_t room, Share& share) {
    const auto r = readRound(m, room);
    if (r && !r->counts) table_ = -1;  // 部屋の情報が空に戻された。次に準備されたものは、必ず新しいラウンド
    if (!r || r->table == table_) return;
    const bool fresh = untouched(*r, kDelayGame), late = r->frame > 0 && r->started;
    if (!fresh && !late) return;  // まだ準備の途中
    table_ = r->table;
    ++round_;
    current_ = kDelayGame;
    if (agreed_ && !failed_) {
        // もう動き出していたら変えない（途中で変えると、相手と食い違う）
        if (agreed_ == kDelayGame) {
        } else if (fresh && w && writeStart(*w, room, r->table, kDelayGame, agreed_)) current_ = agreed_;
        else failed_ = true;
    }
    if (!agreed_ && !(mine_.want && peer_.want)) return;
    done_ = {mine_.nonce, static_cast<uint8_t>(round_ & 0xFF), static_cast<uint8_t>(current_)};
    share.postDelayRound(done_);
}

// 相手が同じ値にできたか。できていなければ、まだ動き出していないうちなら自分も戻し、次のラウンドからはゲームのままにする
void NetDelay::compare(const IMemory& m, IMemoryWriter* w, uint64_t room) {
    if (compared_ || !current_) return;
    if (peerDone_.nonce != peer_.nonce) { compared_ = true; return; }
    if (peerDone_.round != static_cast<uint8_t>(round_ & 0xFF)) return;  // 相手が先に次のラウンドへ進んだ。自分も進んでから比べる
    compared_ = true;
    if (peerDone_.value == current_) return;
    failed_ = true;
    const auto r = readRound(m, room);
    if (peerDone_.value == kDelayGame && r && r->table == table_ && untouched(*r, current_) && w && writeStart(*w, room, r->table, current_, kDelayGame)) current_ = kDelayGame;
}

}  // namespace p4im
