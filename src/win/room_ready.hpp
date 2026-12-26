// 部屋の「準備完了」を、ゲーム自身の関数で選ぶ（再戦だけが使う。ゲームのメニューで準備完了を選んだときと同じ呼び方）。
#pragma once

namespace p4im::win {

bool roomReadyUsable();  // 関数の先頭が想定と同じか（違えば何もしない）
bool pickRoomReady();    // 試合の更新と同じスレッドから呼ぶ

}  // namespace p4im::win
