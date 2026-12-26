// 画面に出すウィンドウの中身（見た目は win/ui.cpp が決める）。
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace p4im {

struct UiRow {
    enum class Kind {
        Section,  // 見出し
        Field,    // 選んで変えられる項目
        Button,   // 押す項目
        Stat,     // 名前と値だけ
        Text,     // 文だけ
    };
    enum class Tone { Normal, Good, Warn, Accent, Dim };
    Kind kind = Kind::Stat;
    std::string label, value, sub;  // sub = 値の横の小さい補足
    std::string note;               // 値の下の 2 行目
    Tone tone = Tone::Normal;       // 値の色
    uint32_t color = 0;             // 0 以外なら値の色はこれ
    bool selected = false;
    bool enabled = true;            // false = 今は変えられない
    int percent = -1;               // 0〜100 ならスライダーのように塗る
    std::vector<uint32_t> swatches; // 値の右に並べる色見本（ARGB）
};

struct UiHint {
    std::string key, text;
    bool toggle = false;  // オン・オフのある機能（オンなら札に色を付け、オフなら暗く出す）
    bool on = true;
};

// メニューの横に出す絵。chara / stage が -1 なら出さない
struct UiPreview {
    int chara = -1, color = 0, persona = -1, glasses = -1, stage = -1;
    bool shadow = false;
    uint32_t stamp = 0;  // 自作カラーを変えるたびに変わる番号
    std::string tag, title, stageTitle;
};

struct UiWindow {
    std::string title, caption;
    UiPreview preview;
    std::vector<UiRow> rows;
    std::vector<UiHint> hints;
    bool atRight = false;  // 画面の右端に寄せる（キャラを見ながら使う画面）
};

// 文字だけにしたもの（テストと記録用）
inline std::vector<std::string> uiText(const UiWindow& w) {
    std::vector<std::string> L{w.title};
    for (auto& r : w.rows) L.push_back((r.selected ? "> " : "  ") + r.label + (r.label.empty() || r.value.empty() ? "" : ": ") + r.value + (r.sub.empty() ? "" : "  " + r.sub) + (r.note.empty() ? "" : "  " + r.note));
    return L;
}

}  // namespace p4im
