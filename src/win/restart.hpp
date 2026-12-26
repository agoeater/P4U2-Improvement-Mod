#pragma once

namespace p4im::win {

// 想定しているゲームの版（Steam 版、2022-09 のビルド）か。違えば、番地を決め打ちする機能は使わない
bool isKnownGame();

// ゲームを閉じて起動し直す。先に次のゲームを直接起動し、今のゲームには「ウィンドウを閉じる」合図を送る（強制終了はしない）。
// 次のゲームは、読み込まれたこの DLL の中で、前のゲームが終わるのを待ってから始まる。cmd やバッチは使わない
bool restartGame();

// DllMain から呼ぶ。再起動で始まったゲームなら、前のゲームが終わるのを待つ（最大 60 秒）。待ったら true
bool waitForOldGame();

}  // namespace p4im::win
