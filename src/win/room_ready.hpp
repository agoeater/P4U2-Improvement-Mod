// ゲームのオンラインのメニューが使う関数で、「準備完了」（再戦）と「ログイン」（自動ログイン）を頼む。呼び方はゲーム自身と同じ。
#pragma once

namespace p4im::win {

bool roomReadyUsable();  // 関数の先頭が想定と同じか（違えば何もしない）
bool pickRoomReady();    // 試合の更新と同じスレッドから呼ぶ
bool pickLogin();        // 同上。まだつないでいないとき（対戦の状態が 0）だけ頼む
bool pickRank(int what);  // ランクマッチのメニューを開く（6）・エントリーを選ぶ（0x12）。その画面にいるときだけ頼む
bool redrawRankInfo();    // ランクマッチのメニューの条件の欄（キャラクターなど）を書き直す。検索条件を変えたあとに、ゲーム自身が呼ぶ関数と同じ

}  // namespace p4im::win
