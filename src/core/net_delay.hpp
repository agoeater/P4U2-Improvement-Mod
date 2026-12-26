// オンラインの入力遅延。
//
// ゲームは、ラウンドの準備のときに両者の「届いている入力の数」を 3 にする。自分の入力はその数の位置に書かれるので、
// これがそのまま 3 フレームの遅延になる。準備が終わって最初の入力が書かれる前に、この数を 2 人とも同じ値に変える。
//
// 片方だけ減らすと、相手のロールバックがその分だけ増え、始めの数フレームの入力も食い違う。だから 2 人部屋のプレイヤーマッチで、
// 2 人とも同じ mod でオンにしているときだけ使い、2 人の選んだ値の大きいほうを両方で使う。
//
//  1. 試合の場面に入る前（キャラ選択・対戦カード）に、値を伝え合う。自分の値を相手が受け取ったと分かって、はじめて約束が成り立つ
//  2. 試合の場面に入ったら約束を固定し、ラウンドごとに数を変える。相手が同じ値にできたかも伝え合う
// 0 フレームだけは、数を 0 にすると 2 人とも相手の最初の入力を待って止まる。そこで「1 フレーム目まで済み、動き出している」状態
// （数 1・フレーム 1）から始める。0 フレーム目から動かすと、ゲームは先読みの始まりが 0 のとき「先読みしていない」と扱い、
// 12 フレームの上限が効かなくなる。
//
//  3. 一度でもそろわなければ、その試合の残りはゲームのまま（3 フレーム）
#pragma once
#include <cstdint>
#include <optional>

#include "game_layout.hpp"
#include "share.hpp"

namespace p4im {

constexpr int kDelayGame = 3, kDelayMax = 6;  // ゲームのままの値と、選べる一番大きい値（フレーム）
// 値の持ち方と送り方: 0 = 選んでいない（ゲームのまま）、1〜6 = そのフレーム数、7 = 0 フレーム
constexpr int kDelayZero = 7;
constexpr int delayFrames(int code) { return code == kDelayZero ? 0 : code; }
constexpr int delayCode(int frames) { return frames < 0 || frames > kDelayMax ? 0 : frames ? frames : kDelayZero; }

class NetDelay {
public:
    struct In {
        bool online = false;   // オンラインの対戦中（観戦は含まない）
        bool usable = false;   // 2 人部屋のプレイヤーマッチで、相手と合図を送り合える
        int scene = -1;        // 今の場面の番号
        int want = 0;          // 自分が選んだ値（0 = ゲームのまま、7 = 0 フレーム）
        double now = 0;
    };
    void tick(const IMemory& m, IMemoryWriter* w, const AddrExpr& room, const In& in, Share& share);
    int agreed() const { return agreed_; }        // 2 人で決まった値（0 = 約束が無い = ゲームのまま）
    int current() const { return current_; }      // 今のラウンドの値（0 = まだ始まっていない）
    bool failed() const { return failed_; }       // この試合でそろわなかった
    bool locked() const { return locked_; }
    int peerWant() const { return peer_.want; }
    int rounds() const { return round_; }

private:
    void newMatch();
    void startRound(const IMemory& m, IMemoryWriter* w, uint64_t room, Share& share);
    void compare(const IMemory& m, IMemoryWriter* w, uint64_t room);
    DelayNote mine_, peer_, sent_;
    DelayRound done_, peerDone_;
    int agreed_ = 0, current_ = 0, round_ = 0, table_ = -1;
    bool locked_ = false, failed_ = false, compared_ = true;
    uint8_t nonce_ = 0;
    double next_ = -1e9;
};

}  // namespace p4im
