// 安全ゲート：どの機能を、いつ使ってよいかを決める唯一の場所。
//
// 方針（BBCF Improvement Mod の当たり判定表示が「トレーニング・VS・リプレイ」だけなのに合わせています）
//  * 当たり判定表示・フレームメーター・ダメージ表示 … トレーニング／リプレイ／オフライン対戦だけ
//  * ゲームへの書き込み（ダミーの行動・セーブステートなど）       … トレーニングだけ
//  * 一時停止・巻き戻し・途中から操作                 … トレーニングと、オフラインのリプレイだけ
//  * 自作カラー（自分の画面の色だけ）                 … オフラインの全モード。オンラインの対戦は、設定がオンで、ゲームが同期する範囲の外にある色だけ
//  * オンラインの対戦カードのスキップ                 … 2 人だけの部屋のプレイヤーマッチで、2 人とも同じ mod でオンにし、2 人とも読み込みが終わったときだけ（既定はオフ）
//  * 曲の変更（自分の音だけ）                         … 上に加えて、メニューでも
//  * 言語などの mod 自身の設定                        … いつでも可（ゲームには書かない）
//  * 回線の色・数値の表示                             … いつでも可（読むだけ・自分の画面に出すだけ）
//
// 「許可リスト方式」です。モードの値が settings.ini の一覧に無い・読めない・オンラインの印がある、
// のどれか一つでも当てはまれば、当たり判定などは出しません（分からないときは止める）。
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace p4im {

enum class ModeCategory { Unknown, Menu, Training, Replay, OfflineVersus, OfflineOther, Online };
const char* categoryName(ModeCategory c);       // 日本語（UTF-8）
std::optional<ModeCategory> parseCategory(const std::string& s);

struct ModeMap {
    std::vector<int64_t> training, replay, offlineVersus, offlineOther, online, menu;
    ModeCategory classify(std::optional<int64_t> raw) const;
    // 同じ値が二つ以上のカテゴリに入っていたら設定ミス（その値は Unknown 扱い）
    std::vector<int64_t> conflicts() const;
};

struct GateInputs {
    std::optional<int64_t> modeRaw;     // モードの値（読めなければ nullopt）
    bool onlineFlagConfigured = false;  // オンラインの印のアドレスを設定したか
    std::optional<int64_t> onlineFlag;  // 0 以外ならオンライン
    bool netValueLooksActive = false;   // 対戦の状態が「接続中」を示している
};

struct Permissions {
    ModeCategory category = ModeCategory::Unknown;
    bool overlay = false;         // 当たり判定・フレームメーター・ダメージ表示
    bool trainingWrites = false;  // ダミーの行動・セーブステートなど
    bool replayWrites = false;    // リプレイの一時停止・巻き戻し・途中から操作
    bool cosmetic = false;        // 自作カラーを付ける（オフラインの全モード。オンラインの証拠があれば止める）
    bool cosmeticOnline = false;  // オンラインの対戦中（モードの値で確定）。自作カラーを自分の画面に付けてよいかは Controller がさらに確かめる
    bool sound = false;           // 曲を変える（cosmetic に加えてメニューでも）
    bool netMeter = true;         // 回線表示（常に可）
    std::string reason;           // 止めている理由（日本語）
};

struct GateConfig {
    ModeMap modes;
    // 当たり判定などを出してよいカテゴリ。Online / Unknown / Menu はここに入れられない（parse で拒否）
    std::vector<ModeCategory> overlayAllowed{ModeCategory::Training, ModeCategory::Replay,
                                             ModeCategory::OfflineVersus};
    int debounceFrames = 30;  // オフラインと確定するまでに続けて確認するフレーム数
};

class Gate {
public:
    explicit Gate(GateConfig cfg);
    Permissions update(const GateInputs& in);  // 1 フレームに 1 回
    bool onlineSeenThisSession() const { return onlineSeen_; }

private:
    GateConfig cfg_;
    int offlineStreak_ = 0, onlineStreak_ = 0;
    ModeCategory lastCategory_ = ModeCategory::Unknown;
    bool onlineSeen_ = false;
};

// 「online」「unknown」「menu」を含む設定は受け付けない
std::vector<ModeCategory> parseOverlayAllowed(const std::string& csv, std::string* error);

}  // namespace p4im
