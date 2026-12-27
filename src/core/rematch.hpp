// プレイヤーマッチの再戦。2 人だけの部屋で、2 人とも同じ mod でオンにしているときだけ。
//
//  1. 試合の結果の画面で「再戦しますか？」に答え、相手と伝え合う（share.hpp の Rematch）
//  2. 2 人とも「はい」なら、ゲームがふだんどおり部屋へ戻ったあとで、準備完了を自動で選ぶ
//  3. キャラ選択では、決定ボタンを自動で押す（カーソルは前の試合のキャラと色から始まる。ステージは「おまかせ」）
//
// 試合の流れも通信もゲーム自身のもので、手で押すところを代わりに進めるだけ。ゲームのメモリには書かない。
// 準備完了はゲームの「部屋の操作を受け付ける」関数を win 側が呼ぶ。ボタンを押すのは、2 人が合意したあとの結果の画面と
// キャラ選択だけで、試合中は何も押さない。リプレイを保存するかの確認には、1 で選んだとおりに答える（カーソルの位置を読んで、合っているときだけ決定する）。
// 進めている間は、部屋やキャラ選択を「再戦」の画面で覆う（描くだけ。本人の操作が要る案内が出たら、すぐに外す）。
// 人数・相手・場面のどれかが想定と違えば、そこで自動をやめて、ふつうの操作に戻る。
#pragma once
#include <cstdint>
#include <string>

#include "config.hpp"
#include "dummy_menu.hpp"
#include "game_layout.hpp"
#include "ui_model.hpp"

namespace p4im {

// ゲームの決定ボタン（ゲームの入力のビット。設定で B と D が入れ替わる）。読めないときは 0
uint32_t confirmButton(const IMemory& m, const AddrExpr& at);

// 伝え合う値
enum RematchSay : int { kRematchOff = 0, kRematchOn = 1, kRematchYes = 2, kRematchNo = 3 };  // 使わない / 使う（まだ選んでいない）/ する / しない

class Rematch {
public:
    enum class Phase { Idle, Ask, Wait, Agreed, Room, Ready, Select };
    struct In {
        bool on = false;           // 設定がオン
        bool usable = false;       // 2 人だけの部屋のプレイヤーマッチの対戦中で、相手と合図を送り合える
        bool busy = false;         // ほかのメニューを開いている
        int scene = -1;            // 今の場面の番号
        int peerSays = kRematchOff, sent = kRematchOff;  // 相手の選択と、相手に送り終えた自分の選択
        uint64_t peer = 0;         // 対戦相手の番号（usable のときだけ）
        uint32_t held = 0;         // 今押されている本人の入力（ゲームの入力のビット）
        double now = 0;
    };
    struct Where { AddrExpr room, match, select, confirm, popup; };
    void tick(const IMemory& m, const Where& at, const In& in);
    void onKey(MenuKey k, double now);

    Phase phase() const { return phase_; }
    bool open() const { return phase_ == Phase::Ask || phase_ == Phase::Wait; }  // 選ぶ画面を出している（ゲームへの入力は止める）
    int says() const { return says_; }                      // 相手に伝える値
    uint32_t press() const { return confirm_ ? press_ : 0; }  // 押していることにするボタン（ゲームの入力のビット。0 = 何も押さない）
    // 本人の入力をゲームに渡さない（キャラ選択を進めている間。レバーに触れて別のキャラに決まらないように）
    bool hold() const { return phase_ == Phase::Select && cover_ && confirm_; }
    bool cover() const { return cover_; }                   // 「再戦」の画面で覆う
    int stage() const { return phase_ == Phase::Agreed ? 0 : phase_ == Phase::Room ? 1 : phase_ == Phase::Ready ? 2 : 3; }  // 4 段階のどこか
    uint32_t confirm() const { return confirm_; }          // 決定ボタン（ゲームの入力のビット。設定で B か D）。読めないときは 0
    bool takeReady() { const bool r = ready_; ready_ = false; return r; }  // 部屋の準備完了を選ぶ（1 回）
    int count() const { return count_; }                    // 2 人とも選んだ回数（ログ用）
    UiWindow window() const;
    std::string notice() const;                             // 画面の上に出す一言。無ければ空

private:
    enum class End { None, PeerNo, Stopped, Timeout };
    void finish(End e);
    Phase phase_ = Phase::Idle;
    End end_ = End::None;
    int says_ = kRematchOff, peerSays_ = kRematchOff, row_ = 0, tries_ = 0, count_ = 0;
    bool asked_ = false, ready_ = false, cover_ = false;
    bool save_ = false;                                      // リプレイを保存する
    bool popup_ = false, answered_ = false, manual_ = false, ask_ = false;  // 結果の画面の小窓: 出ている / もう出て閉じた / 本人に任せる / 保存するかの確認
    int popSlot_ = -1;
    double popAt_ = 0;
    uint32_t held_ = 0, confirm_ = 0, press_ = 0, popKey_ = 0;
    void tickPopup(const IMemory& m, uint64_t pop, bool open, uint32_t edge);
    uint64_t peer_ = 0;
    double now_ = 0, since_ = 0, endAt_ = -1e9, nextTry_ = 0, seen_ = 0;
};

}  // namespace p4im
