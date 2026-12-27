// 起動したあと、メインメニューに着いたら 1 回だけ、ゲームのネットワークにログインする（メニューで NETWORK を開いたときと同じ状態にする）。
// ここでは「今、頼んでよいか」と「済んだか」を見るだけ。頼むのは Windows 側（game の関数を呼ぶ。room_ready.hpp）。
#pragma once
#include "game_layout.hpp"

namespace p4im {

class AutoLogin {
public:
    enum class State { Waiting, Asked, Done, Failed };
    // match: 対戦の状態。menu: オフラインのメインメニューにいて、場面の切り替え中でもない
    void tick(const IMemory& m, const AddrExpr& match, bool on, bool menu, double now);
    bool take() { const bool r = ask_; ask_ = false; return r; }  // 今、ログインを頼む（1 回だけ真になる）
    void refused() { state_ = State::Failed; }                    // 頼めなかった
    State state() const { return state_; }
    double seconds() const { return took_; }                      // 頼んでから、つながるまで

private:
    State state_ = State::Waiting;
    bool ask_ = false, was_ = false;
    double since_ = -1, asked_ = 0, took_ = 0;
};

}  // namespace p4im
