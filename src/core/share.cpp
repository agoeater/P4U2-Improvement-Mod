#include "share.hpp"

#include <cstring>

#include "scene_control.hpp"

namespace p4im {

namespace {
constexpr char kMagic[4] = {'P', '4', 'I', 'M'};
constexpr uint8_t kVersion = 1;
enum : uint8_t { kHello = 1, kWelcome, kLook, kPalette, kBgm, kCard, kDelay, kDelayRound, kRematch, kTrain, kTrainState, kSums, kWant };
constexpr int kHelloTries = 5, kMaxLooks = 30, kMaxReceived = 2000, kPerTick = 16, kColorMax = 32, kMaxCards = 60, kMaxDelays = 1500, kMaxTrains = 500, kMaxExtras = 60;
constexpr size_t kMaxQueue = 16;
constexpr double kLookGap = 2, kPieceGap = 0.1;  // 対戦の通信をふさがないよう、1 KB ずつ間を空けて送る

template <typename T>
void put(std::string& s, T v) { s.append(reinterpret_cast<const char*>(&v), sizeof v); }
template <typename T>
T get(const std::string& s, size_t at) { T v; std::memcpy(&v, s.data() + at, sizeof v); return v; }

std::string message(uint8_t type, const std::string& body = "") {
    std::string s(kMagic, 4);
    put(s, kVersion);
    put(s, type);
    put(s, static_cast<uint16_t>(body.size()));
    return s + body;
}
}  // namespace

uint32_t paletteSum(const PaletteColors& c) {
    uint32_t h = 0x811C9DC5u;
    for (uint32_t v : c) h = (h ^ v) * 0x01000193u, h ^= h >> 15;
    return h ? h : 1;
}

void Share::reset() {
    const uint16_t serial = serial_;  // 通し番号だけは続ける（前の試合の残りと混ざらないように）
    *this = Share{};
    serial_ = serial;
}

void Share::handle(const std::string& b, double) {
    if (!shareSizeOk(static_cast<int64_t>(b.size())) || b.size() < 8 || std::memcmp(b.data(), kMagic, 4) != 0 || get<uint8_t>(b, 4) != kVersion || get<uint16_t>(b, 6) != b.size() - 8) return;
    const size_t n = b.size() - 8;
    switch (get<uint8_t>(b, 5)) {
        case kHello:  // 相手が始め直したときも来るので、もう一度全部送る
            if (n) return;
            modded_ = welcomeDue_ = lookDue_ = bgmDue_ = true;
            card_ = cardSent_ = rematch_ = rematchSent_ = 0;
            sumsSent_.reset();
            wantSent_.reset();
            break;
        case kWelcome:
            if (n || modded_) return;
            modded_ = lookDue_ = bgmDue_ = true;
            break;
        case kLook: {
            if (n != 6) return;
            const int ch = get<uint8_t>(b, 10), color = get<uint8_t>(b, 11), mask = get<uint16_t>(b, 12);
            if (ch >= kCharaCount || color >= kColorMax || mask >= 1 << kPaletteSlots) return;
            coming_.emplace();
            coming_->chara = ch;
            coming_->color = color;
            comingSerial_ = get<uint16_t>(b, 8);
            comingMask_ = static_cast<uint16_t>(mask);
            break;
        }
        case kPalette: {
            if (n != 4 + sizeof(PaletteColors) || !coming_ || get<uint16_t>(b, 8) != comingSerial_) return;
            const int slot = get<uint8_t>(b, 10);
            if (slot >= kPaletteSlots || !(comingMask_ >> slot & 1)) return;
            std::memcpy(coming_->pal[static_cast<size_t>(slot)].emplace().data(), b.data() + 12, sizeof(PaletteColors));
            comingMask_ = static_cast<uint16_t>(comingMask_ & ~(1 << slot));
            break;
        }
        case kBgm: {
            if (n != 2) return;
            const int id = get<int16_t>(b, 8);
            bgm_ = id >= 0 && id < 0x1000 ? id : -1;
            break;
        }
        case kCard: {
            if (n != 1) return;
            const int v = get<uint8_t>(b, 8);
            card_ = v <= 2 ? v : 0;
            break;
        }
        case kRematch: {
            if (n != 1) return;
            const int v = get<uint8_t>(b, 8);
            rematch_ = v <= 3 ? v : 0;
            break;
        }
        case kDelay:
            if (n != 4 || notes_.size() >= kMaxQueue) return;
            notes_.push_back({get<uint8_t>(b, 8), get<uint8_t>(b, 9), get<uint8_t>(b, 10), get<uint8_t>(b, 11)});
            break;
        case kDelayRound:
            if (n != 3 || rounds_.size() >= kMaxQueue) return;
            rounds_.push_back({get<uint8_t>(b, 8), get<uint8_t>(b, 9), get<uint8_t>(b, 10)});
            break;
        case kTrain: {
            if (n != 6 + kTrainItems || trainNotes_.size() >= kMaxQueue) return;
            TrainNote t;
            t.nonce = get<uint8_t>(b, 8);
            std::memcpy(t.values.data(), b.data() + 9, kTrainItems);
            t.seenNonce = get<uint8_t>(b, 9 + kTrainItems);
            t.seenHash = get<uint32_t>(b, 10 + kTrainItems);
            trainNotes_.push_back(t);
            break;
        }
        case kTrainState: {
            if (n != 6 || trainStates_.size() >= kMaxQueue) return;
            const int s = get<uint8_t>(b, 13);
            trainStates_.push_back({get<uint8_t>(b, 8), get<uint32_t>(b, 9), s <= 3 ? static_cast<TrainState>(s) : TrainState::None});
            break;
        }
        case kSums: {
            if (n != 2 + 4 * kPaletteSlots) return;
            LookSums s;
            s.chara = get<uint8_t>(b, 8);
            s.color = get<uint8_t>(b, 9);
            if (s.chara >= kCharaCount || s.color >= kColorMax) return;
            for (size_t i = 0; i < s.sum.size(); ++i) s.sum[i] = get<uint32_t>(b, 10 + 4 * i);
            peerSums_ = s;
            break;
        }
        case kWant: {
            if (n != 4) return;
            const LookWant w{get<uint8_t>(b, 8), get<uint8_t>(b, 9), get<uint16_t>(b, 10)};
            if (w.chara >= kCharaCount || w.color >= kColorMax || w.mask >= 1 << kPaletteSlots) return;
            peerWant_ = w;
            break;
        }
        default: return;
    }
    if (coming_ && comingMask_ == 0) { look_ = std::move(coming_); coming_.reset(); }  // 全部そろってから使う
}

void Share::postDelay(const DelayNote& n) {
    if (!modded_ || out_.size() >= kMaxQueue) return;
    std::string s;
    for (uint8_t v : {n.nonce, n.want, n.seenNonce, n.seenWant}) put(s, v);
    out_.push_back(message(kDelay, s));
}

void Share::postDelayRound(const DelayRound& r) {
    if (!modded_ || out_.size() >= kMaxQueue) return;
    std::string s;
    for (uint8_t v : {r.nonce, r.round, r.value}) put(s, v);
    out_.push_back(message(kDelayRound, s));
}

void Share::postTrain(const TrainNote& t) {
    if (!modded_ || out_.size() >= kMaxQueue || trains_ >= kMaxTrains) return;
    ++trains_;
    std::string s;
    put(s, t.nonce);
    s.append(reinterpret_cast<const char*>(t.values.data()), t.values.size());
    put(s, t.seenNonce);
    put(s, t.seenHash);
    out_.push_back(message(kTrain, s));
}

void Share::postTrainState(const TrainStateNote& t) {
    if (!modded_ || out_.size() >= kMaxQueue || trains_ >= kMaxTrains) return;
    ++trains_;
    std::string s;
    put(s, t.nonce);
    put(s, t.hash);
    put(s, static_cast<uint8_t>(t.state));
    out_.push_back(message(kTrainState, s));
}

std::optional<TrainNote> Share::takeTrain() {
    if (trainNotes_.empty()) return std::nullopt;
    const auto n = trainNotes_.front();
    trainNotes_.pop_front();
    return n;
}

std::optional<TrainStateNote> Share::takeTrainState() {
    if (trainStates_.empty()) return std::nullopt;
    const auto n = trainStates_.front();
    trainStates_.pop_front();
    return n;
}

std::optional<DelayNote> Share::takeDelay() {
    if (notes_.empty()) return std::nullopt;
    const auto n = notes_.front();
    notes_.pop_front();
    return n;
}

std::optional<DelayRound> Share::takeDelayRound() {
    if (rounds_.empty()) return std::nullopt;
    const auto r = rounds_.front();
    rounds_.pop_front();
    return r;
}

void Share::tick(double now, ShareTransport& net, uint64_t peer, const ShareLook* mine, int bgm, int card, int rematch) {
    if (peer != peer_) { reset(); peer_ = peer; }
    if (!peer) return;
    uint64_t from = 0;
    std::string b;
    for (int i = 0; i < kPerTick && net.receive(&from, &b); ++i)
        if (from == peer_ && ++received_ <= kMaxReceived) handle(b, now);

    if (!helloSent_ && helloTries_ < kHelloTries && now >= nextHello_) {
        ++helloTries_;
        nextHello_ = now + 1;
        helloSent_ = net.send(peer_, message(kHello));
    }
    if (!modded_) return;
    if (welcomeDue_ && now >= nextWelcome_) {
        nextWelcome_ = now + 1;
        welcomeDue_ = !net.send(peer_, message(kWelcome));
    }
    while (!out_.empty() && delays_ < kMaxDelays && net.send(peer_, out_.front())) { out_.pop_front(); ++delays_; }  // 順番を変えずに送る
    if (card != cardSent_ && cards_ < kMaxCards && now >= nextCard_) {  // 待たせないよう、ほかのものより先に送る
        nextCard_ = now + kPieceGap;
        if (net.send(peer_, message(kCard, std::string(1, static_cast<char>(card))))) { cardSent_ = card; ++cards_; nextCard_ = now; }
    }
    if (rematch != rematchSent_ && rematches_ < kMaxCards && now >= nextRematch_) {
        nextRematch_ = now + kPieceGap;
        if (net.send(peer_, message(kRematch, std::string(1, static_cast<char>(rematch))))) { rematchSent_ = rematch; ++rematches_; nextRematch_ = now; }
    }
    if (bgm != bgmSent_) bgmDue_ = true;
    if (bgmDue_ && now >= nextPiece_) {
        std::string body;
        put(body, static_cast<int16_t>(bgm));
        nextPiece_ = now + kPieceGap;
        if (net.send(peer_, message(kBgm, body))) { bgmDue_ = false; bgmSent_ = bgm; }
        return;
    }
    if (mine && extras_ < kMaxExtras && now >= nextPiece_) {  // カラーを共有しているときだけ
        std::string body;
        if (sums_ && sums_->chara >= 0 && !(sumsSent_ == sums_)) {
            put(body, static_cast<uint8_t>(sums_->chara));
            put(body, static_cast<uint8_t>(sums_->color));
            for (uint32_t v : sums_->sum) put(body, v);
            nextPiece_ = now + kPieceGap;
            if (net.send(peer_, message(kSums, body))) { sumsSent_ = sums_; ++extras_; }
            return;
        }
        if (want_ && want_->chara >= 0 && !(wantSent_ == want_) && (want_->mask || wantSent_)) {
            put(body, static_cast<uint8_t>(want_->chara));
            put(body, static_cast<uint8_t>(want_->color));
            put(body, want_->mask);
            nextPiece_ = now + kPieceGap;
            if (net.send(peer_, message(kWant, body))) { wantSent_ = want_; ++extras_; }
            return;
        }
    }
    if (nextSlot_ >= kPaletteSlots && mine && (lookDue_ || !sending_ || !(*sending_ == *mine)) && looksSent_ < kMaxLooks && now >= nextLook_) {
        uint16_t mask = 0;
        for (int i = 0; i < kPaletteSlots; ++i) if (mine->pal[static_cast<size_t>(i)]) mask = static_cast<uint16_t>(mask | 1 << i);
        std::string body;
        put(body, static_cast<uint16_t>(serial_ + 1));
        put(body, static_cast<uint8_t>(mine->chara));
        put(body, static_cast<uint8_t>(mine->color));
        put(body, mask);
        nextLook_ = now + kLookGap;
        if (!net.send(peer_, message(kLook, body))) return;
        ++serial_;
        ++looksSent_;
        sending_ = *mine;
        lookDue_ = false;
        nextSlot_ = 0;
        nextPiece_ = now + kPieceGap;
    }
    if (nextSlot_ < kPaletteSlots && now >= nextPiece_) {
        while (nextSlot_ < kPaletteSlots && !sending_->pal[static_cast<size_t>(nextSlot_)]) ++nextSlot_;
        if (nextSlot_ >= kPaletteSlots) return;
        std::string body;
        put(body, serial_);
        put(body, static_cast<uint8_t>(nextSlot_));
        put(body, uint8_t{0});
        body.append(reinterpret_cast<const char*>(sending_->pal[static_cast<size_t>(nextSlot_)]->data()), sizeof(PaletteColors));
        nextPiece_ = now + kPieceGap;
        if (net.send(peer_, message(kPalette, body))) ++nextSlot_;
    }
}

}  // namespace p4im
