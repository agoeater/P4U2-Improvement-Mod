// キャラ変更メニューに出す絵のデータ（tools/make_preview.py が作る p4u2im_preview.dat）。
// 選んだ色どおりの絵を、ゲームと同じ決まりで作る:
//  * 体の色の組に、メガネの番号だけ「メガネの色」の組から移す
//  * シャドウタイプは、決まった番号だけ 31 番の組から移す
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace p4im {

struct PreviewImage {
    int w = 0, h = 0;
    std::vector<uint32_t> px;  // ARGB
    explicit operator bool() const { return w > 0; }
};

class PreviewData {
public:
    bool load(std::string bytes);  // 形がおかしければ false（何も持たない）
    bool ok() const { return !chara_.empty(); }
    using Tint = std::function<void(int chara, int color, bool persona, std::array<uint32_t, 256>& pal)>;  // 自作カラーをつける
    PreviewImage body(int chara, int color, int glasses, bool shadow, const Tint& tint = {}) const;  // glasses = -1 で素顔
    PreviewImage persona(int chara, int color, const Tint& tint = {}) const;
    PreviewImage stage(int id) const;
    bool palette(int chara, int color, bool persona, std::array<uint32_t, 256>& out) const;  // ゲームの元の色
    bool face(int chara, int* x, int* y) const;  // 体の絵の中のメガネの真ん中

private:
    struct Img { int w = 0, h = 0; size_t at = 0; };
    struct Chara { Img plain, glasses, persona; int faceX = -1, faceY = -1; std::vector<uint8_t> glassIdx, shadowIdx; size_t pal = 0; };
    uint32_t color(const Chara& c, int kind, int set, int index) const;
    PreviewImage paint(const Img& i, const std::array<uint32_t, 256>& pal) const;
    std::string data_;
    std::vector<Chara> chara_;
    std::map<int, Img> stages_;
};

}  // namespace p4im
