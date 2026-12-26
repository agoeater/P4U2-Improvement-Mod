// ゲームの中で開く「ダミーの行動」の設定メニュー（パッド・アケコン・キーボードで操作）。
// 変えた値はすぐに効き、iniValues() の値を mod が p4u2im.ini に書いて保存します。
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "dummy_action.hpp"
#include "ui_model.hpp"

namespace p4im {

enum class MenuKey {
    K0, K1, K2, K3, K4, K5, K6, K7, K8, K9,  // テンキーの数字
    BtnA, BtnB, BtnC, BtnD,                  // 技の入力中の A B C D
    Dot,                                     // テンキーの .（1 文字消す）
    Enter, Up, Down, Left, Right, Backspace, Toggle,
};

class DummyMenu {
public:
    bool open() const { return open_; }
    bool editing() const { return editing_; }
    // キーを処理する。設定が変わったら true（cfg・dummyOn を書き換える）
    bool handle(MenuKey k, DummyConfig& cfg, bool& dummyOn);
    // 技の入力中に、パッドで実際に入れた方向とボタンを読む（毎フレーム呼ぶ）。
    // g はゲームの入力のビット。ボタンはゲームのボタン設定のとおりに A〜D（同時押しボタンも）になる。
    // ボタンを全部離したら決定で、設定が変わったら true
    bool capture(uint32_t g, DummyConfig& cfg);
    UiWindow window(const DummyConfig& cfg, bool dummyOn) const;
    std::vector<std::string> lines(const DummyConfig& cfg, bool dummyOn) const { return uiText(window(cfg, dummyOn)); }
    // 保存する値（[dummy] のキーと値）
    static std::vector<std::pair<std::string, std::string>> iniValues(const DummyConfig& cfg);
    // 4/6 で切り替える候補（"S1"〜"S5" はメモリー、それ以外はコマンド）
    static const std::vector<std::string>& presets();
    void close() { open_ = editing_ = false; }

private:
    static constexpr int kFields = 6;  // 場面ごとの行の数
    int rowCount() const { return 1 + 3 * kFields; }
    bool adjust(int dir, DummyConfig& cfg, bool& dummyOn);
    // 選んでいる行を元に戻す。行動は「なし」、割合や確率などは初期値、一番上の行なら全部の行動を「なし」に
    bool resetRow(DummyConfig& cfg);
    bool commit(DummyConfig& cfg);
    void addButton(char ch);
    bool open_ = false, editing_ = false;
    int row_ = 0;
    std::string buf_;
    uint32_t padPrev_ = ~0u;   // ~0 = 入力を始めた直後（押しっぱなしのボタンを数えない）
    bool pressing_ = false;
};

// トリガーの中身を「行動 1・行動 2・1 の割合」として扱う
struct TriggerView {
    std::string a = "", b = "";  // "" なし / "S1" メモリー1 / "623C" コマンド
    int ratioA = 50;             // a の割合（%）
    static TriggerView from(const DummyTrigger& t);
    void apply(DummyTrigger& t) const;
};

std::string menuActionLabel(const std::string& v, bool shadow = false);  // "S1" → "メモリー1"、"" → "なし"

}  // namespace p4im
