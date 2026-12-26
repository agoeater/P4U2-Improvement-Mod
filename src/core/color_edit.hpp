// カラー編集: キャラとペルソナの 256 色のうち、似た色の並び（部分）ごとに、色合い・あざやかさ・明るさを変える。
// 変えた内容は「キャラ・カラー番号・体かペルソナか」ごとに覚えておき、同じ組み合わせが出たら自動でつける。
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "config.hpp"

namespace p4im {

using PaletteColors = std::array<uint32_t, 256>;  // ARGB（メモリの並びは B G R A）

struct ColorPart { int first = 0, count = 0; bool operator==(const ColorPart& o) const { return first == o.first && count == o.count; } };
// 明るい色から暗い色へ続く並びを 1 つの部分とみなす。0 番（透明）と、使っていない色は含めない
std::vector<ColorPart> colorParts(const PaletteColors& p);

struct ColorTune {
    int hue = 0, sat = 0, val = 0;  // -180〜180、-100〜100、-100〜100
    bool zero() const { return hue == 0 && sat == 0 && val == 0; }
};
uint32_t tuneColor(uint32_t argb, const ColorTune& t);

// 全体の調整（whole）と、部分ごとの調整。部分に調整があるところは、全体の調整より優先する
struct ColorEdit {
    ColorTune whole;
    struct Part { ColorPart at; ColorTune tune; };
    std::vector<Part> parts;
    bool empty() const { return whole.zero() && parts.empty(); }
    ColorTune get(const ColorPart& p) const;
    ColorTune shown(const ColorPart& p) const;     // 今かかっている調整。1 色だけを見ているときは、それを含む部分や全体の分も数える
    bool touches(int index) const;                 // その番号の色を、名指しで変えているか（全体の調整は数えない）
    void set(const ColorPart& p, const ColorTune& t);
    PaletteColors apply(const PaletteColors& src) const;
    std::string text() const;                      // "all:30:0:0 1-4:-20:10:0"
    static std::optional<ColorEdit> parse(const std::string& s);
};

// 保存した調整（p4u2im_colors.ini の [colors]）と、割り当てたパレットのファイル（[files]）。
// キーは「キャラ番号.カラー番号.body / persona」。ファイルの色を調整した分は、後ろに @file を付けて別に覚える
class ColorBook {
public:
    void load(const std::string& iniText);
    std::string save(std::string iniText) const;   // 元の文に書き足して返す（消した項目は空になる）
    const ColorEdit& get(const std::string& key) const;
    ColorEdit& edit(const std::string& key) { return edits_[key]; }
    static std::string key(int chara, int color, bool persona);
    const std::string& file(const std::string& key) const;   // 無ければ空
    void setFile(const std::string& key, const std::string& id);

private:
    std::map<std::string, std::string> files_;
    std::map<std::string, ColorEdit> edits_;
};

// ゲームの中の色の表の場所
struct ColorConfig {
    AddrExpr textures;  // 絵の一覧の管理データ（先頭 = 一覧のポインタ、+0xC = 数）
    AddrExpr banks;     // 1P・2P の絵の情報（1 人 0xBCC0 バイト）
    bool use = true;    // 自作カラーをつけるか
    bool online = true; // オンラインの対戦でもつけるか（自分の画面だけ）
    bool configured() const { return textures.valid && banks.valid; }
    static ColorConfig fromIni(const Ini& ini, std::vector<std::string>* warnings);
};

}  // namespace p4im
