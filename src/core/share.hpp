// 同じ mod を入れている相手と、カラーと曲を送り合う（オンラインの対戦中だけ）。
//
// 進み方（BBCF Improvement Mod と同じ考え方）
//  1. 対戦が始まったら、相手に「この mod を入れています」（Hello）を 1 通送る。入れていない相手には、これ以外は何も送らない
//  2. Hello か、その返事（Welcome）が来たら、自分のカラーと曲を送る
//  3. 届いたものは、形・大きさ・範囲を確かめてから使う。使うのは自分の画面の色と、自分が持っている曲だけ
//
// 1 通の形（リトルエンディアン）: "P4IM"、u8 版、u8 種類、u16 中身の長さ、中身
//   1 Hello / 2 Welcome  なし
//   3 Look    u16 通し番号、u8 キャラ、u8 カラー、u16 これから送る表（ビット 0〜7）
//   4 Palette u16 通し番号、u8 表の番号、u8 0、256 色 x BGRA
//   5 Bgm     i16 曲の番号（-1 = 選んでいない）
//   6 Card    u8 対戦カードを 0 飛ばさない / 1 飛ばしたい / 2 飛ばしたくて、もう読み込みも終わった（v18 から。前の版は読み捨てる）
//   7 Delay   u8 試合の札、u8 選んだ入力遅延（0 = ゲームのまま、7 = 0 フレーム）、u8 u8 相手から届いている同じ 2 つ（v20 から。net_delay.hpp）
//   8 Round   u8 試合の札、u8 何ラウンド目か、u8 そのラウンドで使った入力遅延
//   9 Rematch u8 再戦を 0 使わない / 1 使う / 2 する / 3 しない（v20 から。rematch.hpp）
//  10 Train   u8 試合の札、u8 x 26 自分のキャラの個別設定の値（255 = ゲームのまま）、u8 u32 相手から届いている札と値のハッシュ（v22 から。train_set.hpp）
//  11 TrainState u8 試合の札、u32 2 人の値を合わせたハッシュ、u8 0 まだ / 1 決まった / 2 使っている / 3 使えなかった
//  12 Sums    u8 キャラ、u8 カラー、u32 x 8 今の色の表のハッシュ（0 = 無い。v22 から）
//  13 Want    u8 キャラ、u8 カラー、u16 届いたハッシュが自分のゲームの色と違う表。相手は、その表も Look と Palette で送る
//             （mod の外でファイルを差し替えて付けた色も、これで届く）
#pragma once
#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>

#include "palette_file.hpp"

namespace p4im {

constexpr int kMaxShareMessage = 2048;  // これより大きい 1 通は、送らないし読まない
constexpr bool shareSizeOk(int64_t n) { return n > 0 && n <= kMaxShareMessage; }

// 送り方（本物は win/steam_net.cpp）
struct ShareTransport {
    virtual ~ShareTransport() = default;
    virtual uint64_t selfId() = 0;                               // 自分の番号。使えなければ 0
    virtual bool send(uint64_t to, const std::string& bytes) = 0;
    virtual bool receive(uint64_t* from, std::string* bytes) = 0;  // 届いていなければ false
};

struct ShareLook {
    int chara = -1, color = -1;
    std::array<std::optional<PaletteColors>, kPaletteSlots> pal;   // 変えている表だけ
    bool operator==(const ShareLook& o) const { return chara == o.chara && color == o.color && pal == o.pal; }
};

// 色の表が同じかどうかを、表そのものを送らずに比べるためのもの
struct LookSums {
    int chara = -1, color = -1;
    std::array<uint32_t, kPaletteSlots> sum{};  // 0 = 分からない
    bool operator==(const LookSums& o) const { return chara == o.chara && color == o.color && sum == o.sum; }
};
struct LookWant {
    int chara = -1, color = -1;
    uint16_t mask = 0;
    bool operator==(const LookWant& o) const { return chara == o.chara && color == o.color && mask == o.mask; }
};
uint32_t paletteSum(const PaletteColors& c);

struct DelayNote {
    uint8_t nonce = 0, want = 0, seenNonce = 0, seenWant = 0;
    bool operator==(const DelayNote& o) const { return nonce == o.nonce && want == o.want && seenNonce == o.seenNonce && seenWant == o.seenWant; }
};
struct DelayRound { uint8_t nonce = 0, round = 0, value = 0; };

constexpr size_t kTrainItems = 26;
using TrainValues = std::array<uint8_t, kTrainItems>;
struct TrainNote {
    uint8_t nonce = 0;                 // 0 = オンにしていない
    TrainValues values{};
    uint8_t seenNonce = 0;
    uint32_t seenHash = 0;
    bool operator==(const TrainNote& o) const { return nonce == o.nonce && values == o.values && seenNonce == o.seenNonce && seenHash == o.seenHash; }
};
enum class TrainState : uint8_t { None, Agreed, Used, Unused };
struct TrainStateNote {
    uint8_t nonce = 0;
    uint32_t hash = 0;
    TrainState state = TrainState::None;
    bool operator==(const TrainStateNote& o) const { return nonce == o.nonce && hash == o.hash && state == o.state; }
};

class Share {
public:
    void reset();  // 対戦が終わった・相手が変わった
    // mine = 自分の今のカラー（まだ分からなければ nullptr）、bgm = 自分が選んだ曲（-1 = なし）
    void tick(double now, ShareTransport& net, uint64_t peer, const ShareLook* mine, int bgm, int card = 0, int rematch = 0);
    bool connected() const { return modded_; }                     // 相手も mod を入れている
    const ShareLook* peerLook() const { return look_ ? &*look_ : nullptr; }
    int peerBgm() const { return bgm_; }
    void setSums(const LookSums& s) { sums_ = s; }                 // 自分の今の色の表。変わったときだけ、次の tick で送る
    void setWant(const LookWant& w) { want_ = w; }                 // 相手の色のうち、自分のゲームには無い表
    const std::optional<LookSums>& peerSums() const { return peerSums_; }
    const std::optional<LookWant>& peerWant() const { return peerWant_; }
    int peerCard() const { return card_; }
    int cardSent() const { return cardSent_; }                     // 相手に送り終えた自分の Card
    int peerRematch() const { return rematch_; }
    int rematchSent() const { return rematchSent_; }
    // 入力遅延の約束。post は次の tick で送る（相手が mod を入れていると分かるまでは捨てる）
    void postDelay(const DelayNote& n);
    void postDelayRound(const DelayRound& r);
    std::optional<DelayNote> takeDelay();
    std::optional<DelayRound> takeDelayRound();
    // 個別設定の約束
    void postTrain(const TrainNote& n);
    void postTrainState(const TrainStateNote& s);
    std::optional<TrainNote> takeTrain();
    std::optional<TrainStateNote> takeTrainState();

private:
    void handle(const std::string& b, double now);
    uint64_t peer_ = 0;
    bool modded_ = false, helloSent_ = false, welcomeDue_ = false, lookDue_ = false, bgmDue_ = false;
    int helloTries_ = 0, looksSent_ = 0, received_ = 0, bgm_ = -1, bgmSent_ = -1, card_ = 0, cardSent_ = 0, cards_ = 0, rematch_ = 0, rematchSent_ = 0, rematches_ = 0;
    double nextHello_ = -1e9, nextWelcome_ = -1e9, nextLook_ = -1e9, nextPiece_ = -1e9, nextCard_ = -1e9, nextRematch_ = -1e9;
    uint16_t serial_ = 0;
    std::optional<ShareLook> sending_, look_, coming_;
    std::optional<LookSums> sums_, sumsSent_, peerSums_;
    std::optional<LookWant> want_, wantSent_, peerWant_;
    int extras_ = 0;
    int nextSlot_ = kPaletteSlots, delays_ = 0, trains_ = 0;
    std::deque<std::string> out_;
    std::deque<DelayNote> notes_;
    std::deque<DelayRound> rounds_;
    std::deque<TrainNote> trainNotes_;
    std::deque<TrainStateNote> trainStates_;
    uint16_t comingSerial_ = 0, comingMask_ = 0;
};

}  // namespace p4im
