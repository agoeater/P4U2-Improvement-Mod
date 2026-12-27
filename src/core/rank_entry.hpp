// ランクマッチのエントリー。選んでおいたキャラ（カラー・ペルソナの色・メガネ・ナビ）で、ゲームのメニューを代わりに進める。
//
//  1. ログインしたメインメニューで、内容の画面を出す。自動のときは数秒待ってから始め、どれかボタンを押せば止まる
//  2. 選んだ内容を「登録したキャラ」の欄に書く（ゲームのキャラ選択で決めたときに書かれる場所と同じ）。検索条件が違えば、その欄にも書く
//  3. ランクマッチのメニューを開き、エントリーを選び、「エントリーしますか？」に答える
//
// もうエントリーしているときは、内容を変えて入れ直す: エントリーをもう一度選び、取り消しの問いに答えてから、2 と 3 をする。
// 相手が見つかったあとは、入れ直さない（試合を断ることになるため）。
//
// 進めるのはゲーム自身のメニューで、頼むのは win 側（room_ready.hpp）。書くのは 2 のときだけで、エントリーしていないときに限る。エントリーしたあとと試合中は何もしない。
// 状態・小窓の名前・カーソルのどれかが想定と違えば、そこでやめて、本人の操作に任せる。
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "config.hpp"
#include "dummy_menu.hpp"
#include "game_layout.hpp"
#include "scene_control.hpp"
#include "ui_model.hpp"

namespace p4im {

constexpr int kRankConds = 6;  // 検索条件の数。並びはゲームの欄と同じ（形式・エリア・段位・PSR・通信速度・試合完遂率）
struct RankPick {
    CharPick c;
    int navi = 7;
    std::array<int, kRankConds> cond = {0, 0, 1, 0, 0, 0};  // 何番目の選択肢か。はじめはゲームの初期値と同じ
    std::string text() const;
    std::string who() const;  // キャラの分だけ
    static std::optional<RankPick> parse(const std::string& s);  // 形がおかしければ無し。検索条件が無い前の形も読める
};
std::string naviName(int id);  // 知らない番号は "？"
int netCharOf(int chara, bool shadow);  // 通信用のキャラ番号（シャドウは 22 から）

class RankEntry {
public:
    enum class Phase { Idle, Open, Start, Menu, Cancel, Ask };
    enum class End { None, Entered, Stopped, Failed };
    enum class Change { None, Pick, Auto };
    enum Signal : int { kOpenMenu = 6, kEntry = 0x12 };  // ゲームに頼む操作の番号
    struct Where { AddrExpr match, entry, confirm, popup; };
    struct In {
        bool on = false;        // 自動でエントリーする設定
        bool loggedIn = false;  // 起動したあとの自動ログインが済んだ
        bool menu = false;      // オフラインのメインメニューで、落ち着いている
        bool scene = false;     // メニューの場面（ランクマッチのメニューも）で、落ち着いている
        bool others = false;    // 部屋にもう 1 人いる（相手が見つかった）
        bool busy = false;      // ほかのメニューを開いている
        bool pressed = false;   // 何かのボタンが今押された
        uint32_t held = 0;      // 今押されている本人の入力（ゲームの入力のビット）
        double now = 0;
    };
    // w は「始める」が選ばれたあとに 1 回だけ使う。選んだ内容がゲームのほうで変わったら true（pick を保存する）
    bool tick(const IMemory& m, IMemoryWriter* w, const Where& at, const In& in);

    void setPick(const std::optional<RankPick>& p) { known_ = p.has_value(); if (p) pick_ = *p; }
    void setFirst(const CharPick& c) { if (!known_) pick_.c = c; }  // まだ選んでいないときに、最初に出すもの
    const RankPick& pick() const { return pick_; }
    bool known() const { return known_; }
    void setColors(int n) { colors_ = n; }
    void openPage(bool on) { open(false); auto_ = on; }
    void close() { if (phase_ == Phase::Open) phase_ = Phase::Idle; }
    Change onKey(MenuKey k);
    bool autoOn() const { return auto_; }

    Phase phase() const { return phase_; }
    End end() const { return end_; }
    int runs() const { return runs_; }                         // 終わった回数（ログ用）
    bool open() const { return phase_ == Phase::Open; }
    bool atRankMenu() const { return rankMenu_; }                 // ランクマッチのメニューで、選ぶのを待っている
    bool swapping() const { return cancelled_; }                  // 入れ直しの途中か、その終わり（前のエントリーは取り消した）
    bool running() const { return phase_ > Phase::Open; }
    int take() { const int r = signal_; signal_ = 0; return r; }  // ゲームに頼む操作（1 回だけ）。0 = なし
    // ランクマッチのメニューの「キャラクター」の欄を書き直す（1 回だけ true）。ゲームはこの欄を、開いたときと条件を変えたときにしか書かない。
    // 元にするのは登録そのものではなく、メニューを出している間だけ更新される写しなので、登録を書いてからしばらく待って頼む
    bool takeRedraw() { const bool r = redraw_; redraw_ = false; return r; }
    void refused() { if (running()) finish(End::Failed); }        // 頼めなかった
    uint32_t press() const { return press_; }                     // 押していることにするボタン
    UiWindow window() const;
    std::string notice() const;

private:
    void open(bool count);
    void finish(End e);
    bool write(const IMemory& m, IMemoryWriter& w, uint64_t net);
    void answer(const IMemory& m, const Where& at, const char* name, size_t size);  // 確認の小窓に「はい」で答える
    Phase phase_ = Phase::Idle;
    End end_ = End::None;
    RankPick pick_;
    bool known_ = false, auto_ = false, asked_ = false, counting_ = false, ready_ = false, entered_ = false, seenAsk_ = false;
    bool rankMenu_ = false, written_ = false, cancelled_ = false, others_ = false, redraw_ = false;
    int colors_ = 28, row_ = 0, signal_ = 0, runs_ = 0, slot_ = -1;
    uint32_t held_ = ~0u, press_ = 0, key_ = 0;
    std::string seen_;  // ゲームに登録されているのを最後に見た内容（キャラの分）
    std::optional<std::array<int, kRankConds>> seenCond_;  // 同じく、検索条件
    double now_ = 0, since_ = 0, menuAt_ = -1, okAt_ = -1, askAt_ = -1, endAt_ = -1e9;
};

}  // namespace p4im
