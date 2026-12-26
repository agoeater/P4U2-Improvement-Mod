// オンラインのトレーニングの個別設定: ゲームが値を尋ねる入口に、2 人で決めた値を返す処理を差し込む。
//
// ゲームのプログラムのコードは書き換えない。キャラの処理の一覧（関数の番地の表）2 か所の番地を 1 つずつ、起動中のメモリの上で差し替える。
// 使うのは、約束（core/train_set.hpp）が成り立っている間だけで、終わったら元の番地に戻す。ゲームのファイルは変えない。
#pragma once
#include "../core/train_set.hpp"

namespace p4im::win {

class TrainHook {
public:
    void apply(const TrainOut& out);   // 毎フレーム。差し込む・外すと、返す値の入れ替え
    bool hooked() const;
    TrainAsked asked() const;
    ~TrainHook();
};

}  // namespace p4im::win
