// ダミーの行動（最近の格ゲーのトレーニングにある「起き上がり時の行動」「ガード後の行動」「くらい後の行動」）。
// ダミーが「動けない」状態から「動ける」に戻った瞬間を見張り、その直前に何があったか
// （ダウン・受け身 / のけぞり / ガード硬直）で場面を決め、ゲームの「記録と再生」のスロットを再生させます。
// コマンド（"623C" など）を指定した場合は、mod がその入力を作ってゲームの録画スロットに書き込み、
// 硬直の間ずっと流し続けます（動けるようになった 1F 目にゲームの先行入力で技が出る）。元の録画は終わったら戻します。
// トレーニングと確かめられたときにしか書き込みません。
#pragma once
#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "config.hpp"
#include "game_layout.hpp"

namespace p4im {

enum class DummyEvent { None, Wakeup, Guard, Hit };
const char* dummyEventName(DummyEvent e);

struct DummyChoice {
    int slot = 0;          // 1〜5: ゲームのスロットを再生
    std::string command;   // 空でなければ mod が流すコマンド（例 "623C"）
};

struct DummyTrigger {
    std::vector<std::pair<int, int>> slots;            // (スロット 1〜5, 重み)
    std::vector<std::pair<std::string, int>> commands; // (コマンド, 重み)
    int chance = 100;                        // 出す確率（%）
    int delay = 0;                           // 動けるようになってから何フレーム後に始めるか
    int delayRandom = 0;                     // さらに 0〜この数のフレームを毎回ランダムに足す
    bool commandsFirst = false;              // メニューでの並び（コマンドを行動1 に表示する）
    bool enabled() const { return (!slots.empty() || !commands.empty()) && chance > 0; }
    std::string describe(bool shadow = false) const;  // 例 "1:50 623C:50（100%）"
};

// "623C" "236236D" "5A" "2B" "AB" を読む。右向きのときの 1 周ぶんの入力（方向はテンキー、A=0x10 B=0x20 C=0x40 D=0x80）。
// 方向は 1 フレームずつ、最後の方向にボタンを重ね、最後にニュートラル 1 フレームで離す
std::optional<std::vector<uint16_t>> parseDummyCommand(const std::string& s, std::string* err);
// 全キャラ共通の行動の名前（ゲームの中の呼び名。"2AB" → 「足払い」）。名前の無いコマンドは空
// shadow = ダミーがシャドウタイプ（"ACD" がマックスバーストではなくシャドウ暴走になる）
std::string dummyMoveName(const std::string& command, bool shadow = false);
// バーストは入れるタイミングで別の技になるので、ほかのコマンドのように硬直の間ずっと流すことはしない。
// リバーサルバースト（青）= 起き上がりの動作中・ガード硬直の間・食らっている間に入れる
inline constexpr char kReversalBurst[] = "BURST";
// マックスバースト（金）・シャドウ暴走 = 動けるようになってから入れる（"ACD"）
bool dummyIsMaxBurst(const std::string& command);
// 1 周ぶんを total フレームまで繰り返し、左向きなら左右を入れ替える
std::vector<uint16_t> buildCommandFrames(const std::vector<uint16_t>& cycle, bool facingRight, size_t total);

// "1:50, 2:50" や "1, 3" を読む。おかしな値は err に書いて飛ばす
std::vector<std::pair<int, int>> parseDummySlots(const std::string& s, std::string* err);

struct DummyConfig {
    bool startOn = false;    // 起動直後にオンにするか（初期値はオフ。キーで切り替え）
    int player = 2;          // ダミーは 1P / 2P のどちらか
    AddrExpr playState;      // 再生の状態（0 = 止まっている、3 = 再生中 など）
    AddrExpr playSlot;       // 再生するスロット（0 始まり）
    int64_t playValue = 3;   // 再生を始めるときに playState に書く値
    std::vector<int64_t> startFrom{0, 3};  // この値のときだけ再生を始めてよい（録画中などは触らない）
    int64_t stateNameOffset = -1;          // キャラのデータの中のステート名（文字列）
    std::vector<std::string> wakeupPrefixes{"CmnActDown", "CmnActUkemi"};
    DummyTrigger wakeup, guard, hit;
    // コマンドを流すのに使う録画データ（スロット 1 の先頭、スロットの間隔、フレーム数の上限）と、使うスロット
    AddrExpr recordData;
    int64_t recordStride = 0x12D4;
    int recordFrames = 2400;
    int commandSlot = 5;
    bool configured() const { return playState.valid && playSlot.valid; }
    bool commandsUsable() const { return configured() && recordData.valid; }
    bool oldBurst = false;     // 前の版の「即バースト」（burst_chance）を、くらい後の行動に移した。保存するときに消す
    int burstWindow = 45;      // のけぞり中のバーストが出なかったときに、あきらめるまでのフレーム数
    AddrExpr burstGauge;       // バーストゲージ（1P・2P の順の i32）。空なら見ない
    int64_t burstNeed = 1000000;  // バーストに要るゲージの量
    struct Lock {
        int64_t via = -1;      // 0 以上なら、キャラのデータのここにあるポインタの先を見る
        FieldSpec field;
    };
    std::vector<Lock> burstLocks;  // どれかが当てはまる間はバーストできない（ゲームの判定と同じ条件）。空なら見ない
    std::vector<FieldSpec> burstReversal;  // どれかが当てはまる間は、A+C+D がリバーサルバーストになる（ゲームの判定と同じ条件）
    std::vector<Lock> burstLocksHit;  // のけぞり中だけ見るもの（バーストできない攻撃を受けているなど）
    bool shadow = false;  // 今のダミーがシャドウタイプか（Controller が毎フレーム入れる。技名の表示に使う）
    // 今バーストできるか。読めない項目は「できる」とみなす（出なければ burstWindow であきらめる）
    bool burstReady(const IMemory& mem, uint64_t chara, bool hitstun = true) const;
    bool usesBurst() const;  // バーストを使う設定が 1 つでもあるか
    bool anyTrigger() const { return wakeup.enabled() || guard.enabled() || hit.enabled(); }

    static DummyConfig fromIni(const Ini& ini, std::vector<std::string>* warnings);
};

// 1 ゲームフレームぶんのダミーの様子
struct DummyObs {
    bool valid = false;
    bool actionable = true;
    bool hitstun = false;
    bool blockstun = false;
    bool wakeupState = false;  // ダウン・受け身などのステート
    bool falling = false;      // 吹き飛んで落ちている間（名前は CmnActDown… だが、まだ食らい中でバーストできる）
    bool ukemi = false;        // 受け身を取った（コンボが終わった）
    bool burstState = false;   // バーストが出ている
    bool burstReady = true;    // バーストできる（ゲージがあり、バーストできない攻撃の最中でもない）
    bool newHit = false;       // このフレームに攻撃をもらった（体力が減った）
    bool thrown = false;       // 投げられている（投げ抜けを受け付けている間を含む）
    bool threwOff = false;     // 投げ抜けした
    bool facingRight = true;
    bool moveStarted = false;  // 動けず、硬直でもなく、共通動作（CmnAct…）でもない ＝ 技が始まった（クイックエスケープは共通動作だが、技に数える）
    bool rising = false;       // 起き上がりの動作中（または受け身）
    bool reversal = false;     // 今 A+C+D を入れるとリバーサルバーストになる
    bool jumping = false;      // ジャンプの動作の間（ミニジャンプには専用の動作が無く、ここに入る）
};

// 何をするか（DummyDirector が決め、Controller がメモリに書く）
struct DummyOrder {
    enum Kind { None, PlaySlot, StartMash, StopMash, Skipped } kind = None;
    DummyEvent event = DummyEvent::None;
    int slot = 0;
    std::string command;
    bool facingRight = true;
    bool fired = false;  // StopMash: 技が出たので止める
};

// 場面ごとに、スロットの再生か、コマンドの連続入力かを決める
class DummyDirector {
public:
    DummyOrder step(const DummyObs& o, const DummyConfig& c, std::mt19937& rng);
    void reset();
    bool mashing() const { return mashing_ || bursting_; }

private:
    DummyOrder fire(const DummyChoice& ch, DummyEvent e, const DummyObs& o);
    bool prevStun_ = false;
    bool sawWake_ = false, sawHit_ = false, sawBlock_ = false;
    DummyEvent rolledFor_ = DummyEvent::None;
    std::optional<DummyChoice> choice_;
    bool waitMax_ = false;  // マックスバーストになるまで待っている
    int delay_ = 0;  // 今回遅らせるフレーム数（choice_ と一緒に決める）
    void choose(const DummyTrigger* t, std::mt19937& rng);
    // くらい後の行動にリバーサルバーストがあるときは、食らった瞬間に（1 コンボに 1 回）選んでおく
    struct HitRoll { std::optional<DummyChoice> choice; int delay = 0; };
    std::optional<HitRoll> hitRoll_;
    void chooseHit(const DummyConfig& c, std::mt19937& rng);
    int burstDelay_ = -1;       // のけぞり中のバーストまでの残りフレーム（-1 = 待っていない）
    bool mashing_ = false;
    bool mashFacing_ = true;
    std::string mashCmd_;
    DummyEvent mashEvent_ = DummyEvent::None;
    int afterStun_ = -1;
    bool bursting_ = false;     // のけぞり中にバーストを入れている
    bool burstRolled_ = false;  // この硬直でバーストするかをもう決めた
    bool burstWant_ = false;    // 決めた結果
    bool burstGaveUp_ = false;  // 出ると思ったのに出なかった。次の攻撃をもらうまで待つ
    int burstFrames_ = 0;
    bool burstTried_ = false;   // 入れてみた。出なくても、コンボの終わりにもう一度は知らせない
    bool burstUsed_ = false;    // バーストを出した。動けるようになるか受け身を取るまで、もう出さない
    void clear() { const bool used = burstUsed_; reset(); burstUsed_ = used; }  // コンボは続いている
    DummyOrder whileThrown();
    DummyEvent pending_ = DummyEvent::None;
    int pendingFrames_ = 0;
    std::optional<DummyChoice> pendingChoice_;
};

// 場面の判定（乱数を使わない部分）。ゲームのフレームが進んだときだけ step を呼ぶ
class DummyWatcher {
public:
    // 動けるようになった瞬間（delay が 0 なら同じフレーム）に場面を返す
    DummyEvent step(const DummyObs& o, const DummyConfig& c);
    void reset();

private:
    bool prevActionable_ = true;
    bool sawWake_ = false, sawHit_ = false, sawBlock_ = false;
    DummyEvent pending_ = DummyEvent::None;
    int pendingFrames_ = 0;
};

// 確率と重みでスロットを選ぶ（外れたら nullopt）
std::optional<int> pickDummySlot(const DummyTrigger& t, std::mt19937& rng);
// スロットとコマンドをまとめて、確率と重みで選ぶ
std::optional<DummyChoice> pickDummyChoice(const DummyTrigger& t, std::mt19937& rng);

}  // namespace p4im
