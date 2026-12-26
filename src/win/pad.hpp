#pragma once
#include <cstdint>
#include <vector>

namespace p4im::win {

// ゲームが使う XInput の読み取りに割り込む（ゲームの関数表の 1 か所だけを差し替える。コードは書き換えない）。
// mod のメニューを開いている間だけ、ゲームには「何も押していない」と返す。
bool installPadHook();
// 毎フレーム呼ぶ。キーボードの入力も一緒に止める
void setPadBlocked(bool blocked);
// 今押されているボタン（全パッドの合計。左スティックは十字キーとして数える）。XINPUT_GAMEPAD_* の値と、LT = 0x10000・RT = 0x20000
uint32_t padButtons();

// ゲームのパッドの関数表のうち「n 番のボタンが押されているか」の 1 か所を差し替える（アケコンなど全部のパッドが通る）。
// 表の中身が知っている値と違うときは何もしないで false。
bool installGamePadHook();
// 今押されているボタン（全パッドの合計。ゲームの入力のビット）
uint32_t gamePadBits();
// キーボードで押されているもの（ゲームのキー設定のとおり。ゲームの入力のビット）
uint32_t keyboardGameBits();
// mod が使うキー（VK_*）。ゲームのキー設定で同じキーにボタンが割り当てられていても、ゲームには「押していない」と返す
// （例: 標準の設定では TAB が START）。空なら何も止めない
void setReservedKeys(const std::vector<int>& vks);
// このボタン（ゲームの入力のビット 1 つ）を押していることにする。0 なら何も押さない（再戦のときだけ。毎フレーム呼び直さないと 0.1 秒で切れる）
void setAutoPress(uint32_t bit);
// 本人の入力をゲームに渡さない（setAutoPress は通す。再戦のキャラ選択だけ）。やめたあとは、全部離されるまで渡さない
void setPadHold(bool hold);
// ゲームに伝える入力を、このフレーム数だけ遅らせる（トレーニングの練習用。0 = 遅らせない）。mod の画面の操作は遅れない
void setInputDelay(int frames);
// 読み取った入力を、パッドを読むたびにこの場所へ書く（録画と同じ形。リプレイの操作用。nullptr で止める）。
// 描画を待たずに書くので、入力が 1 フレーム遅れない
void setInputSink(uint16_t* p);
// ゲームがパッドを読んでいるスレッド（まだ読んでいなければ 0）。試合の更新と同じスレッドで動いている
uint32_t gamePadThread();
// XInput のボタンを、ゲームのボタン設定のとおりにゲームの入力のビットへ直す
// （メニューを開いている間は XInput をゲームに渡さないので、gamePadBits には出ない）
uint32_t xinputToGameBits(uint32_t buttons);

}  // namespace p4im::win
