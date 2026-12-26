// オンラインのトレーニングの「キャラクター個別設定」の値を選ぶ。
//
// ゲームは、オンラインのトレーニングで個別設定を有効にすると、値を選ばせずに決まった値（順平の得点なら 55）を使う。
// 値を尋ねる入口は 1 つなので、そこ（win/train_hook.cpp）で、2 人で決めた値を代わりに返す。
//
// 値は試合の計算に使われるので、片方だけ違うと画面が食い違う。だから入力遅延（net_delay.hpp）と同じ約束をする。
//  1. 2 人だけの部屋のプレイヤーマッチで、2 人とも同じ mod でオンにしているときだけ。値は、それぞれが自分のキャラの分を選ぶ
//  2. 試合の場面に入る前に伝え合い、互いに受け取ったと分かり、決まった中身が同じだと確かめてから使う
//  3. ゲームが最初に値を尋ねた時点で固定し、その試合の間は変えない。間に合わなければ、その試合は使わない
//  4. 相手だけ使えていないと分かったら、ゲームの値に戻して知らせる
// 個別設定がゲームのほうで「通常」になっている側には、何もしない。
#pragma once
#include <string>
#include <vector>

#include "share.hpp"

namespace p4im {

struct TrainItem {
    int chara;
    const char* key;                   // 設定ファイルでの名前
    const char* name;                  // 日本語（訳を引くキー）
    int game;                          // オンラインでゲームが使う値
    int max;                           // 選べる一番大きい値（0 = 通常）
    std::vector<const char*> labels;   // 1〜max の名前（空なら数字のまま）
};
constexpr uint8_t kTrainGame = 255;    // 選んでいない（ゲームのまま）
const std::vector<TrainItem>& trainItems();           // ゲームの番号順（kTrainItems 個）
const std::vector<int>& trainCharas();                // 個別設定のあるキャラ
std::string trainLabel(int item, int value);          // 今の言語で
TrainValues trainNone();                              // 全部ゲームのまま
TrainValues trainFromText(const std::string& s);      // "junpei_score:30, rise_analyze:0"。知らない名前や範囲の外は読み飛ばす
std::string trainToText(const TrainValues& v);

// ゲームへの差し込み（Windows 側）に渡すもの
struct TrainOut {
    bool hook = false;    // 差し込んでおく
    bool on = false;      // 選んだ値を使ってよい
    int match = 0;        // 試合が変わるたびに増える。変わったら「尋ねられたか」を最初に戻す
    TrainValues value[2] = {trainNone(), trainNone()};  // 1P・2P
};
// この試合で、ゲームがもう値を尋ねたか
enum class TrainAsked { No, Game, Chosen };  // Game = まだ約束が無く、ゲームの値を返した

class TrainSet {
public:
    struct In {
        bool online = false;   // オンラインの対戦中（観戦は含まない）
        bool usable = false;   // 2 人部屋のプレイヤーマッチで、相手と合図を送り合える
        int scene = -1, side = 0;
        bool on = false;       // 自分がオンにしている
        TrainValues values = trainNone();
        bool hooked = false;   // 差し込めている
        TrainAsked asked = TrainAsked::No;
        double now = 0;
    };
    void tick(const In& in, Share& share);
    const TrainOut& out() const { return out_; }
    bool peerOn() const { return peer_.nonce != 0; }
    bool agreed() const { return agreed_; }
    bool busy() const { return locked_ || out_.on; }  // 試合の途中。合図のやり取りを続ける
    bool used() const { return state_ == TrainState::Used && !failed_; }
    bool failed() const { return failed_; }

private:
    void newMatch();
    TrainNote mine_, peer_, sent_;
    TrainStateNote peerState_, sentState_;
    TrainState state_ = TrainState::None;
    TrainOut out_;
    bool agreed_ = false, locked_ = false, failed_ = false, early_ = false;
    int repeats_ = 0;
    uint8_t nonce_ = 0;
    double next_ = -1e9, nextState_ = -1e9;
};
uint32_t trainHash(const TrainValues& a, const TrainValues& b);

}  // namespace p4im
