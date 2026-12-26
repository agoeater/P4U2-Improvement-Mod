#pragma once

namespace p4im::win {

// 想定しているゲームの版（Steam 版、2022-09 のビルド）か。違えば、番地を決め打ちする機能は使わない
bool isKnownGame();

// ゲームを閉じて、終わったのを待ってから起動し直す。
// 待つ役は、ゲームに付いている P4U2_Reboot.bat。ゲームには「ウィンドウを閉じる」合図を送るだけで、
// 強制終了はしない
bool restartGame();

}  // namespace p4im::win
