// 対戦カード表示のスキップと、トレーニング中のキャラ変更。
// どちらもゲームのデータを書くだけで、コードは書き換えません。
//  * スキップ   … 裏のバトル読み込みが終わってから、ゲーム自身が使う「終了の印」を立てる
//  * キャラ変更 … 試合の情報のキャラの欄を書き換え、ゲーム自身の「対戦カードから試合を読み直す」を要求する
#pragma once
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "config.hpp"
#include "dummy_menu.hpp"
#include "game_layout.hpp"
#include "mode_gate.hpp"
#include "ui_model.hpp"

namespace p4im {

struct CharPick {
    int chara = 0;
    bool shadow = false;
    int color = 0;
    int persona = 0;   // ペルソナの色
    int glasses = -1;  // メガネの色。-1 = なし
};

// メインメニューから直接トレーニングに入るときの内容。前回のトレーニングを覚えておく
struct QuickPick {
    CharPick pick[2];
    int stage = -1, bgm = -1;  // -1 = まだ覚えていない
    int side = 0;              // 0 = 1P 側、1 = 2P 側を動かす
    std::string text() const;
    static std::optional<QuickPick> parse(const std::string& s);  // 形がおかしければ無し
};

struct SceneConfig {
    AddrExpr info;    // 試合の情報の先頭（+0x90 がモード）
    AddrExpr net;     // 通信の情報の先頭（+0x2D4 が 0 以外なら通信中）
    AddrExpr vsCtr;   // 対戦カード画面の管理データ
    AddrExpr select;  // キャラ選択画面の一覧（選べる色の数・ステージ・曲）。省略可
    AddrExpr tasks;   // タスク一覧の親へのポインタがある場所
    int64_t loadTaskVtable = 0;     // バトル読み込みタスクの見分け（$main からのずれ）
    bool skip = false;              // ボタンで飛ばす
    bool skipAuto = false;          // 何も押さなくても飛ばす
    std::vector<int64_t> autoModes; // skipAuto でなくても自動で飛ばすモード（skipModes にも入っているものだけ）
    std::vector<int64_t> skipModes; // 飛ばしてよいモード（4 = オンラインは書いても無視）
    bool charChange = false;
    int colorMax = 28;              // 一覧から読めないときに使う色の数
    bool quick = false;             // メインメニューから直接トレーニングに入れるようにする
    std::vector<int64_t> quickScenes;  // 入ってよい場面（メインメニュー）
    std::optional<QuickPick> last;  // 前回の内容（mod が書く）
    std::vector<int> stagesOwned, bgmOwned;  // 選べるもの（キャラ選択で見えた一覧。mod が書く）
    int colorsOwned = 0;
    std::map<int, std::string> bgmNames, stageNames;  // ini で付けた名前
    bool configured() const { return info.valid && net.valid && vsCtr.valid && tasks.valid && loadTaskVtable != 0; }
    static SceneConfig fromIni(const Ini& ini);
};

const char* charaName(int id);     // 今の言語で
const char* charaNameJa(int id);   // 日本語（訳を引くキー）。範囲外は "?"
bool charaHasShadow(int id);
bool charaHasPersona(int id);
std::string stageName(int id);
std::string bgmName(int id);  // 正式な曲名
std::string bgmNote(int id);  // だれの曲か（無ければ空）
constexpr int kCharaCount = 22;
// ゲームの入力のビット（上 1・右 2・下 4・左 8、A 0x1000・B 0x2000・C 0x4000・D 0x8000、SELECT 0x2000000）を、
// メニュー操作用のパッドの値（XINPUT_GAMEPAD_*）に直す。A 決定・B 閉じる・C / D は LB / RB
uint32_t gameBitsToPad(uint32_t g);

class SceneControl {
public:
    explicit SceneControl(SceneConfig c) : c_(std::move(c)) {}
    // 毎フレーム 1 回。pressed = 決定などのボタンが今押されたか
    void tick(const IMemory& mem, IMemoryWriter* w, bool pressed);

    // オンラインの対戦カード（tick のあとに呼ぶ）。ボタンや vs_skip の設定では飛ばない。
    // 相手との約束ができているか（2 人とも飛ばす設定で、2 人とも読み込みが終わった）は Controller が確かめてから endOnlineCard を呼ぶ
    bool onlineCardReady(const IMemory& m) const;            // カードが動いていて、通信も正常で、読み込みも終わった
    bool onlineCardOver(const IMemory& m) const;             // カードでも試合でもない場面にいる（または読めない）
    bool endOnlineCard(const IMemory& m, IMemoryWriter& w);
    int onlineSkipped() const { return onlineSkipped_; }

    bool menuOpen() const { return open_; }
    bool openMenu(const IMemory& mem, const Permissions& perm);
    void closeMenu() { open_ = kept_ = false; }
    void hideMenu() { kept_ = open_; open_ = false; }  // 選びかけの内容を残して隠す（次の openMenu で続きから）
    // 決定したら true（apply を呼ぶ）
    bool onKey(MenuKey k);
    bool apply(const IMemory& mem, IMemoryWriter& w, const Permissions& perm);
    UiWindow menuWindow() const;
    std::vector<std::string> menuLines() const { return uiText(menuWindow()); }
    const CharPick& pick(int p) const { return pick_[p]; }
    int stage() const { return stage_; }
    // 今の曲・選べる曲・名前（ツールの「曲」で使う）
    int currentBgm(const IMemory& m) const;
    std::vector<int> bgmList(const IMemory& m) const;
    std::string bgmTitle(int id) const;
    std::vector<int> ownedBgm(const IMemory& m) const;  // 選べる曲。キャラ選択を一度も開いていなければ空
    bool setBgm(const IMemory& m, IMemoryWriter& w, int id) const;  // 次に読み直したときの曲
    int bgm() const { return bgm_; }
    // メインメニューから直接トレーニングに入れるか（通信していない・場面の切り替え中でない）
    bool quickReady(const IMemory& m, const Permissions& perm) const;
    bool atMainMenu(const IMemory& m, const Permissions& perm) const;  // オフラインのメインメニューで、場面の切り替え中でもない
    bool quick() const { return quick_; }
    int side() const { return ownSide_; }
    void setBgmOwned(const std::vector<int>& v) { c_.bgmOwned = v; }
    // トレーニング中に呼ぶ。今の内容と選べるものを覚え、ini に残すもの（キーと値）を返す
    std::vector<std::pair<std::string, std::string>> remember(const IMemory& m, int ownSide);
    int colors() const { return colors_; }
    int skipped() const { return skipped_; }
    const std::string& message() const { return msg_; }

private:
    std::optional<int32_t> readInfo(const IMemory& m, uint64_t off) const;
    bool offline(const IMemory& m) const;             // 通信中でないと読めたときだけ true
    // 試合に進んでよいところまで読み込めたか。
    // 読み込みは 2 段で、後半はバトル場面に入ってから始まる。そのため対戦カードの間は「全部完了」(3) にならず、
    // ゲームが元から持っているスキップは効かない。前半（キャラと共通データ）が終わっていれば進んでよい
    bool loadReady(const IMemory& m) const;
    // ゲーム自身がまとめた入力から「ボタンが今押された」を拾う（アケコンなど DirectInput の機器もここに出る）
    bool gameButtonPressed(const IMemory& m);
    void tickSkip(const IMemory& m, IMemoryWriter& w, bool pressed);
    void tickFixType(const IMemory& m, IMemoryWriter& w);

    SceneConfig c_;
    bool startQuick(const IMemory& m, IMemoryWriter& w, const Permissions& perm);
    bool loadLists(const IMemory& m);
    int rows() const;
    int lineOf(int row) const;  // 画面の行 → 項目の番号（操作する側は -1）

    bool open_ = false, kept_ = false;
    bool quick_ = false;      // メインメニューで開いた
    int ownSide_ = 0;
    int row_ = 0, side_ = 0;  // side_ = 絵に出す側
    CharPick pick_[2];
    int stage_ = 0, bgm_ = 0, colors_ = 28;
    std::vector<int> stages_, bgms_;  // 選べる番号（ゲームの一覧。持っていない DLC は入らない）
    std::vector<int> readList(const IMemory& m, uint64_t count, uint64_t items, int maxCount, int current) const;
    std::optional<int32_t> lastCount_;
    int idle_ = 1000;        // 対戦カードの処理が止まってから何回目か
    bool latched_ = false;   // この対戦カードの間にボタンが押された
    bool force_ = false;     // キャラ変更のあとは自動で飛ばす
    uint32_t padHeld_[4] = {~0u, ~0u, ~0u, ~0u};  // 前回押されていたボタン。最初は「全部押されている」として誤反応を防ぐ
    int fixTicks_ = 0;       // 1P のタイプの直しを続ける残り回数
    int skipped_ = 0, onlineSkipped_ = 0;
    std::string msg_;
};

}  // namespace p4im
