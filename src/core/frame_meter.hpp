// フレームメーターと有利不利（フレーム差）の計算。BBCF Improvement Mod の FrameHistory を参考にした考え方です。
// 毎フレーム、両キャラについて「動けるか」「攻撃判定が出ているか」「のけぞり・ガード硬直中か」を渡すと、
// 1 フレームずつの種類（発生・持続・硬直・のけぞり・ガード硬直）と、直前の技の発生・有利不利を出します。
#pragma once
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace p4im {

enum class FrameKind : uint8_t { Idle, Startup, Active, Recovery, Busy, Hitstun, Blockstun };

struct PlayerFrame {
    bool actionable = true;    // 自由に動ける（ガード・技が出せる）
    bool hitboxActive = false; // 攻撃判定が出ている（このキャラ本人または飛び道具）
    bool hitstun = false;
    bool blockstun = false;
    uint8_t invulnerable = 0;  // 無敵の種類（hitbox.hpp の kInvAll など）
    bool dashing = false;      // 前ダッシュ中（止まる動きも含む）
    bool dashReady = false;    // ダッシュ中で、もう技を出せる
    std::optional<int64_t> hp; // 体力（減ったら、当たったとみなす）
    bool bodyActive = false;   // 攻撃判定のうち、キャラ本人のものが出ている（ペルソナ・飛び道具だけなら false）
    bool common = false;       // 移動やジャンプなど、技ではない共通の動作
};

struct MoveSummary {
    int startup = 0;   // 最初の攻撃判定のフレーム（そのフレームを含む）
    int active = 0;
    int recovery = 0;
};

// 画面に出すフレームメーター 1 枚ぶん
struct MeterView {
    static constexpr int kCells = 120;
    struct Cell {
        bool used = false;
        bool old = false;       // 右端まで行って左端から描き直しているときの、前の周のマス
        FrameKind kind = FrameKind::Idle;
        uint8_t inv = 0;
        int count = 0;          // 同じ色が続く所の最後のマスなら、そのフレーム数（発生は、攻撃が出るフレームを含む）。ほかは 0
    };
    Cell cells[2][kCells];
    bool ready = false;         // 試合のフレームを読めている
    bool fixed = false;         // 左端が動きの始まり（10F ごとの目盛りを引ける）
};

class FrameMeter {
public:
    explicit FrameMeter(size_t capacity = 480);
    void push(const PlayerFrame& p1, const PlayerFrame& p2);
    void clear();

    const std::deque<FrameKind>& row(int player) const { return rows_[player & 1]; }
    const std::deque<uint8_t>& invulnRow(int player) const { return inv_[player & 1]; }
    // stop = true: 動きの始まりから左詰めで並べ、2 人とも動ける状態に戻ったら止める。false: 右端が今のフレームで、流れ続ける
    MeterView view(bool stop) const;
    std::optional<int> advantage() const { return advantage_; }   // P1 から見た有利フレーム（＋で有利）
    std::optional<MoveSummary> lastMove(int player) const { return last_[player & 1]; }
    uint64_t frameCount() const { return frame_; }

private:
    struct Seg {
        bool open = false;
        bool stun = false;
        uint64_t start = 0;
        int startup = 0, active = 0, recovery = 0;
        bool sawActive = false;
        bool common = false;   // 技ではない動作で始まった
    };
    void step(int p, const PlayerFrame& f);
    void relabel(int p, uint64_t from, uint64_t to, FrameKind was, FrameKind kind);
    bool pushLate(int p, const PlayerFrame& f);
    void pushBar();

    size_t cap_;
    uint64_t frame_ = 0;
    std::deque<FrameKind> rows_[2];
    std::deque<uint8_t> inv_[2];
    // 止めて見せるほうの中身。2 人とも何もしていないフレームは、次の動きが続きだったときにだけ足す
    std::deque<FrameKind> bar_[2];
    std::deque<uint8_t> barInv_[2];
    uint64_t barFrom_ = 0;     // 動きの始まりのフレーム
    uint64_t barDropped_ = 0;  // 長すぎて捨てたフレーム数
    uint64_t barGap_ = 0;      // 最後の動きのあと、2 人とも何もしていないフレーム数
    bool lateHit_ = false;     // このフレームの攻撃は、前の技の続き（あとから出るペルソナ）
    Seg seg_[2];
    // 本人が先に動けるようになった技。あとからペルソナや飛び道具の攻撃が出たら、この技の続きとして数える
    struct Late { bool on = false; Seg seg; uint64_t end = 0; };
    Late late_[2];
    std::optional<MoveSummary> last_[2];
    std::optional<int> advantage_;
    bool interaction_ = false;            // どちらかがのけぞり／ガード硬直になった
    std::optional<uint64_t> freeAt_[2];   // 最後に当たったあと、初めて動けるようになったフレーム
    std::optional<uint64_t> guardEnd_[2]; // ガード硬直が終わったフレーム（まだ動ける状態を見ていないあいだだけ）
    bool stunned_[2] = {}, guarding_[2] = {}, hitting_[2] = {}, dashing_[2] = {};  // 1 つ前のフレーム
    std::optional<int64_t> hp_[2];
};

// ダメージ表示（コンボダメージ・最後の一撃・最大コンボ）
class DamageTracker {
public:
    // defenderHp: 受ける側の体力, defenderActionable: 受ける側が動けるか
    void push(std::optional<int64_t> defenderHp, bool defenderActionable);
    int64_t comboDamage() const { return combo_; }
    int64_t lastComboDamage() const { return lastCombo_; }
    int64_t lastHitDamage() const { return lastHit_; }
    int hitsInCombo() const { return hits_; }
    int64_t bestComboDamage() const { return best_; }
    void reset();

private:
    std::optional<int64_t> prevHp_;
    int64_t combo_ = 0, lastCombo_ = 0, lastHit_ = 0, best_ = 0;
    int hits_ = 0;
    bool inCombo_ = false;
};

}  // namespace p4im
