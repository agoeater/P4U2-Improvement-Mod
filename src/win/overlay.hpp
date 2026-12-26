// Direct3D 9 で四角形・角丸・グラデーション・文字を描く小さな描画係。外部のライブラリ（ImGui など）は使いません。
// 文字は Windows の GDI で 1 字ずつ画像にして 1 枚のテクスチャに貯め、形と一緒にまとめて描きます。
#pragma once
#include <windows.h>
#include <d3d9.h>

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "../core/i18n.hpp"

namespace p4im::win {

enum class Align { Left, Center, Right };

class Overlay {
public:
    ~Overlay();
    void setDevice(IDirect3DDevice9* dev);  // デバイスが替わったら呼ぶ（古いものは手放すだけ）
    void setLang(Lang l);                   // 言語に合った文字の形にする（描き始める前に呼ぶ）
    void lost();                            // Reset の前。DEFAULT プールのものを解放
    // 描画の準備。失敗したら false（このフレームは描かない）。返す大きさと、以後の座標は、ゲームの絵（16:9）の中のもの
    bool begin(int* outW, int* outH);
    void end();

    double takeGlyphSec() { const double v = glyphSec_; glyphSec_ = 0; return v; }  // 前に聞いてから、新しい文字の用意にかかった時間（秒）

    void setAlpha(float a) { alpha_ = a; }  // これから描くもの全体の濃さ（0〜1）
    void fill(float l, float t, float r, float b, DWORD argb);
    void gradientV(float l, float t, float r, float b, DWORD top, DWORD bottom);
    void gradientH(float l, float t, float r, float b, DWORD left, DWORD right);
    void frame(float l, float t, float r, float b, DWORD argb);
    void round(float l, float t, float r, float b, float radius, DWORD argb);         // 角丸の塗り
    void roundTop(float l, float t, float r, float b, float radius, DWORD argb);      // 上の角だけ丸い
    void roundFrame(float l, float t, float r, float b, float radius, DWORD argb);    // 角丸の枠（1px）
    // 1 行の文字。midY = 行の真ん中の高さ。戻り値は幅
    float text(const std::string& utf8, float x, float midY, float px, bool bold, DWORD argb,
               Align align = Align::Left);
    float measure(const std::string& utf8, float px, bool bold);
    // 絵。枠ごとに 1 枚持ち、key が変わったときだけ入れ直す（needImage が true のとき setImage を呼ぶ）
    static constexpr int kImages = 3;
    bool needImage(int slot, uint64_t key) const { return !img_[slot].valid || img_[slot].key != key; }
    void setImage(int slot, uint64_t key, int w, int h, const uint32_t* argb);  // w = 0 なら空にする
    bool imageSize(int slot, int* w, int* h) const;                             // 空なら false
    void image(int slot, float l, float t, float r, float b);
    void imagePart(int slot, float l, float t, float r, float b, float sx, float sy, float sw, float sh);  // 絵の一部（ドット単位）

private:
    struct Image { IDirect3DTexture9* tex = nullptr; uint64_t key = 0; bool valid = false; int w = 0, h = 0; };
    struct Vtx { float x, y, z, rhw; DWORD c; float u, v; };
    struct Font { HFONT h = nullptr; int height = 0; };
    struct Cell { int x = 0, y = 0, w = 0, h = 0, advance = 0; };
    bool ensureResources();
    void releaseAll();
    void resetAtlas();
    bool reserve(int w, int h, Cell* out);                 // テクスチャの空きを取る
    void copyFresh();
    void upload(const Cell& c, const std::vector<uint8_t>& alpha);
    Font& font(int px, bool bold);
    int advance(wchar_t ch, int px, bool bold);
    bool glyph(wchar_t ch, int px, bool bold, Cell* out);
    bool corner(int radius, bool ring, Cell* out);
    void quad(float l, float t, float r, float b, DWORD tl, DWORD tr, DWORD bl, DWORD br, float u0, float v0,
              float u1, float v1);
    void cornerQuad(const Cell& c, float x, float y, bool flipX, bool flipY, DWORD argb);
    void flush() { flush(tex_); }
    void flush(IDirect3DTexture9* tex);
    DWORD fade(DWORD c) const;

    IDirect3DDevice9* dev_ = nullptr;
    IDirect3DStateBlock9* sb_ = nullptr;
    IDirect3DTexture9* tex_ = nullptr;
    // 新しい文字は、まず控え（sys_ のうち 1 枚）の同じ場所に書き、描く前にその四角だけ tex_ へ写す。
    // 使用中の tex_ に直接書くと、GPU の作業が終わるまで待たされる。控えも写し終わるまでは使用中なので、順番に使う
    static constexpr int kStaging = 4;
    IDirect3DTexture9* sys_[kStaging] = {};
    int cur_ = 0;
    std::vector<RECT> fresh_;  // sys_[cur_] に書いて、まだ写していない所
    IDirect3DSurface9* savedRT_ = nullptr;
    float ox_ = 0, oy_ = 0;  // ゲームの絵の左上
    Image img_[kImages];
    std::vector<Vtx> batch_;
    std::unordered_map<uint64_t, Cell> cells_;
    int penX_ = 0, penY_ = 0, shelfH_ = 0;
    float alpha_ = 1.f;
    // GDI
    HDC dc_ = nullptr;
    HBITMAP bmp_ = nullptr;
    HGDIOBJ oldBmp_ = nullptr;
    void* bits_ = nullptr;
    std::map<int, Font> fonts_;
    std::unordered_map<uint64_t, int> advances_;
    Lang lang_ = Lang::Ja;
    bool inFrame_ = false;
    double glyphSec_ = 0;
};

}  // namespace p4im::win
