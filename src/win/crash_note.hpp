// リプレイを巻き戻した直後や、状態を読み込んだ直後にゲームが落ちたとき、落ちた場所を p4u2im.log に残す（原因を調べるため）。
// 見るだけで、エラーの扱いは変えない。書くのは番地と種類だけ。
#pragma once

namespace p4im::win {

void watchCrash(int ms);  // これから ms ミリ秒の間に起きたエラーを、数件まで残す

}  // namespace p4im::win
