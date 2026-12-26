#include "overlay.hpp"

#include "../core/hitbox.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "log.hpp"

namespace p4im::win {

namespace {
constexpr DWORD kFVF = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;
constexpr int kAtlas = 1024;   // 文字と角丸を貯めるテクスチャの大きさ
constexpr int kGlyphBox = 256; // 1 字を描く作業用の画像の大きさ
constexpr int kPad = 2;
// 言語ごとの文字の形（ふつう・太字）。どれも Windows に最初から入っている。
// 日本語と欧文のふつうの字は、小さくても読めるように少し太いものにする
constexpr struct { const wchar_t *mid, *bold; } kFaces[kLangs] = {
    {L"Yu Gothic UI Semibold", L"Yu Gothic UI"}, {L"Segoe UI Semibold", L"Segoe UI"}, {L"Microsoft YaHei UI", L"Microsoft YaHei UI"},
    {L"Malgun Gothic", L"Malgun Gothic"}, {L"Segoe UI Semibold", L"Segoe UI"}, {L"Segoe UI Semibold", L"Segoe UI"}};

template <typename T>
void safeRelease(T*& p) {
    if (p) { p->Release(); p = nullptr; }
}

uint64_t glyphKey(wchar_t ch, int px, bool bold) {
    return (static_cast<uint64_t>(px) << 24) | (static_cast<uint64_t>(bold) << 16) | ch;
}
}  // namespace

Overlay::~Overlay() {
    // プロセス終了時に D3D のものを解放すると落ちることがあるので、GDI だけ片づける
    if (dc_) {
        if (oldBmp_) SelectObject(dc_, oldBmp_);
        DeleteDC(dc_);
    }
    if (bmp_) DeleteObject(bmp_);
    for (auto& [k, f] : fonts_) if (f.h) DeleteObject(f.h);
}

void Overlay::setDevice(IDirect3DDevice9* dev) {
    if (dev == dev_) return;
    // 前のデバイスはもう無い可能性があるので、解放せずに手放す
    sb_ = nullptr;
    tex_ = nullptr;
    for (auto& t : sys_) t = nullptr;
    savedRT_ = nullptr;
    for (auto& i : img_) i = {};
    dev_ = dev;
    resetAtlas();
}

void Overlay::setLang(Lang l) {
    if (l == lang_) return;
    lang_ = l;
    if (dc_) SelectObject(dc_, GetStockObject(SYSTEM_FONT));  // 使っている途中のものは消せない
    for (auto& [k, f] : fonts_) if (f.h) DeleteObject(f.h);
    fonts_.clear();
    advances_.clear();
    resetAtlas();
}

void Overlay::lost() { releaseAll(); }

void Overlay::releaseAll() {
    safeRelease(sb_);
    safeRelease(tex_);
    for (auto& t : sys_) safeRelease(t);
    safeRelease(savedRT_);
    for (auto& i : img_) { safeRelease(i.tex); i = {}; }
    resetAtlas();
}

void Overlay::resetAtlas() {
    cells_.clear();
    fresh_.clear();
    penX_ = 0;
    penY_ = 4;  // 左上の 4x4 は塗りつぶし用の白
    shelfH_ = 0;
}

bool Overlay::ensureResources() {
    if (!dev_) return false;
    if (!sb_ && FAILED(dev_->CreateStateBlock(D3DSBT_ALL, &sb_))) { sb_ = nullptr; return false; }
    if (!dc_) {
        dc_ = CreateCompatibleDC(nullptr);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = kGlyphBox;
        bi.bmiHeader.biHeight = -kGlyphBox;  // 上から下
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        bmp_ = CreateDIBSection(dc_, &bi, DIB_RGB_COLORS, &bits_, nullptr, 0);
        if (bmp_) oldBmp_ = SelectObject(dc_, bmp_);
        SetBkMode(dc_, TRANSPARENT);
        SetTextColor(dc_, RGB(255, 255, 255));
    }
    if (!bmp_) return false;
    if (!tex_) {
        for (auto& t : sys_)
            if (!t && FAILED(dev_->CreateTexture(kAtlas, kAtlas, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &t, nullptr))) { t = nullptr; return false; }
        if (FAILED(dev_->CreateTexture(kAtlas, kAtlas, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &tex_, nullptr))) {
            tex_ = nullptr;
            return false;
        }
        resetAtlas();
        upload({0, 0, 4, 4, 0}, std::vector<uint8_t>(16, 255));
    }
    return true;
}

bool Overlay::begin(int* outW, int* outH) {
    if (!dev_ || inFrame_) return false;
    if (dev_->TestCooperativeLevel() != D3D_OK) return false;
    if (!ensureResources()) return false;

    IDirect3DSurface9* bb = nullptr;
    if (FAILED(dev_->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return false;
    D3DSURFACE_DESC desc{};
    bb->GetDesc(&desc);

    sb_->Capture();
    savedRT_ = nullptr;
    dev_->GetRenderTarget(0, &savedRT_);
    dev_->SetRenderTarget(0, bb);
    bb->Release();

    if (FAILED(dev_->BeginScene())) {
        if (savedRT_) { dev_->SetRenderTarget(0, savedRT_); safeRelease(savedRT_); }
        sb_->Apply();
        return false;
    }
    inFrame_ = true;
    alpha_ = 1.f;
    batch_.clear();

    const GameRect g = gameRect(static_cast<int>(desc.Width), static_cast<int>(desc.Height));
    ox_ = static_cast<float>(g.x);
    oy_ = static_cast<float>(g.y);
    D3DVIEWPORT9 vp{0, 0, desc.Width, desc.Height, 0.f, 1.f};
    dev_->SetViewport(&vp);
    const RECT clip{g.x, g.y, g.x + g.w, g.y + g.h};
    dev_->SetScissorRect(&clip);
    dev_->SetVertexShader(nullptr);
    dev_->SetPixelShader(nullptr);
    dev_->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev_->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    dev_->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    dev_->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    dev_->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    dev_->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
    dev_->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    dev_->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev_->SetRenderState(D3DRS_LIGHTING, FALSE);
    dev_->SetRenderState(D3DRS_FOGENABLE, FALSE);
    dev_->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    dev_->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
    dev_->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
    dev_->SetRenderState(D3DRS_COLORWRITEENABLE, 0xF);
    dev_->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    dev_->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    dev_->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    dev_->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    dev_->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    dev_->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    dev_->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    dev_->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    dev_->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    *outW = g.w;
    *outH = g.h;
    return true;
}

void Overlay::end() {
    if (!inFrame_) return;
    flush();
    dev_->SetTexture(0, nullptr);
    dev_->EndScene();
    if (savedRT_) dev_->SetRenderTarget(0, savedRT_);
    safeRelease(savedRT_);
    sb_->Apply();
    inFrame_ = false;
}

// ---------------------------------------------------------------- まとめ描き

DWORD Overlay::fade(DWORD c) const {
    if (alpha_ >= 1.f) return c;
    return (static_cast<DWORD>((c >> 24) * std::max(0.f, alpha_)) << 24) | (c & 0xFFFFFF);
}

void Overlay::quad(float l, float t, float r, float b, DWORD tl, DWORD tr, DWORD bl, DWORD br, float u0, float v0,
                   float u1, float v1) {
    if (!inFrame_) return;
    l += ox_ - .5f; t += oy_ - .5f; r += ox_ - .5f; b += oy_ - .5f;
    const Vtx a{l, t, 0, 1, fade(tl), u0, v0}, c{r, t, 0, 1, fade(tr), u1, v0}, d{l, b, 0, 1, fade(bl), u0, v1},
        e{r, b, 0, 1, fade(br), u1, v1};
    batch_.insert(batch_.end(), {a, c, d, d, c, e});
    if (batch_.size() >= 6000) flush();
}

void Overlay::flush(IDirect3DTexture9* tex) {
    if (batch_.empty()) return;
    if (tex == tex_) copyFresh();
    dev_->SetTexture(0, tex);
    dev_->SetFVF(kFVF);
    dev_->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
    dev_->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    dev_->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    dev_->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    dev_->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    dev_->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    dev_->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    dev_->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    dev_->DrawPrimitiveUP(D3DPT_TRIANGLELIST, static_cast<UINT>(batch_.size() / 3), batch_.data(), sizeof(Vtx));
    batch_.clear();
}

bool Overlay::reserve(int w, int h, Cell* out) {
    if (w > kAtlas || h > kAtlas - 4) return false;
    if (penX_ + w > kAtlas) { penX_ = 0; penY_ += shelfH_; shelfH_ = 0; }
    if (penY_ + h > kAtlas) {  // いっぱいになったら、ここまでを描いてから作り直す
        flush();
        resetAtlas();
    }
    out->x = penX_;
    out->y = penY_;
    out->w = w;
    out->h = h;
    penX_ += w;
    shelfH_ = std::max(shelfH_, h);
    return true;
}

void Overlay::upload(const Cell& c, const std::vector<uint8_t>& alpha) {
    RECT rc{c.x, c.y, c.x + c.w, c.y + c.h};
    D3DLOCKED_RECT lr{};
    if (FAILED(sys_[cur_]->LockRect(0, &lr, &rc, 0))) return;
    for (int y = 0; y < c.h; ++y) {
        auto* dst = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(lr.pBits) + y * lr.Pitch);
        for (int x = 0; x < c.w; ++x) dst[x] = (static_cast<uint32_t>(alpha[y * c.w + x]) << 24) | 0x00FFFFFF;
    }
    sys_[cur_]->UnlockRect(0);
    fresh_.push_back(rc);
}

void Overlay::copyFresh() {
    if (fresh_.empty()) return;
    IDirect3DSurface9 *from = nullptr, *to = nullptr;
    if (SUCCEEDED(sys_[cur_]->GetSurfaceLevel(0, &from)) && SUCCEEDED(tex_->GetSurfaceLevel(0, &to)))
        for (auto& r : fresh_) {
            const POINT at{r.left, r.top};
            dev_->UpdateSurface(from, &r, to, &at);
        }
    safeRelease(from);
    safeRelease(to);
    fresh_.clear();
    cur_ = (cur_ + 1) % kStaging;
}

// ---------------------------------------------------------------- 絵

void Overlay::setImage(int slot, uint64_t key, int w, int h, const uint32_t* argb) {
    Image& i = img_[slot];
    safeRelease(i.tex);
    i = {};
    i.key = key;
    i.valid = true;  // 作れなくても毎フレームやり直さない
    if (!dev_ || w <= 0 || h <= 0) return;
    // 周りに透明な 1 ドットを足す（拡大縮小したときに端がにじんで伸びないように）
    if (FAILED(dev_->CreateTexture(static_cast<UINT>(w + 2), static_cast<UINT>(h + 2), 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8,
                                   D3DPOOL_DEFAULT, &i.tex, nullptr))) { i.tex = nullptr; return; }
    D3DLOCKED_RECT lr{};
    if (FAILED(i.tex->LockRect(0, &lr, nullptr, 0))) { safeRelease(i.tex); return; }
    for (int y = 0; y < h + 2; ++y) {
        auto* dst = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(lr.pBits) + y * lr.Pitch);
        std::memset(dst, 0, static_cast<size_t>(w + 2) * 4);
        if (y > 0 && y <= h) std::memcpy(dst + 1, argb + static_cast<size_t>(y - 1) * w, static_cast<size_t>(w) * 4);
    }
    i.tex->UnlockRect(0);
    i.w = w;
    i.h = h;
}

bool Overlay::imageSize(int slot, int* w, int* h) const {
    *w = img_[slot].w;
    *h = img_[slot].h;
    return img_[slot].tex != nullptr;
}

void Overlay::image(int slot, float l, float t, float r, float b) {
    imagePart(slot, l, t, r, b, 0, 0, static_cast<float>(img_[slot].w), static_cast<float>(img_[slot].h));
}

void Overlay::imagePart(int slot, float l, float t, float r, float b, float sx, float sy, float sw, float sh) {
    const Image& i = img_[slot];
    if (!inFrame_ || !i.tex) return;
    flush();
    const float du = 1.f / (i.w + 2), dv = 1.f / (i.h + 2);
    quad(l, t, r, b, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, (sx + 1) * du, (sy + 1) * dv, (sx + sw + 1) * du, (sy + sh + 1) * dv);
    dev_->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    dev_->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    flush(i.tex);
    dev_->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    dev_->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
}

// ---------------------------------------------------------------- 形

namespace {
constexpr float kWhite = 2.f / kAtlas;
}

void Overlay::fill(float l, float t, float r, float b, DWORD c) {
    quad(l, t, r, b, c, c, c, c, kWhite, kWhite, kWhite, kWhite);
}

void Overlay::gradientV(float l, float t, float r, float b, DWORD top, DWORD bottom) {
    quad(l, t, r, b, top, top, bottom, bottom, kWhite, kWhite, kWhite, kWhite);
}

void Overlay::gradientH(float l, float t, float r, float b, DWORD left, DWORD right) {
    quad(l, t, r, b, left, right, left, right, kWhite, kWhite, kWhite, kWhite);
}

void Overlay::frame(float l, float t, float r, float b, DWORD c) {
    fill(l, t, r, t + 1, c);
    fill(l, b - 1, r, b, c);
    fill(l, t + 1, l + 1, b - 1, c);
    fill(r - 1, t + 1, r, b - 1, c);
}

bool Overlay::corner(int radius, bool ring, Cell* out) {
    const uint64_t key = (1ull << 60) | (static_cast<uint64_t>(ring) << 32) | static_cast<uint32_t>(radius);
    auto it = cells_.find(key);
    if (it != cells_.end()) { *out = it->second; return true; }
    if (!reserve(radius, radius, out)) return false;
    std::vector<uint8_t> a(static_cast<size_t>(radius) * radius);
    for (int y = 0; y < radius; ++y) {
        for (int x = 0; x < radius; ++x) {
            int n = 0;
            for (int k = 0; k < 64; ++k) {
                const float dx = radius - (x + (k % 8 + .5f) / 8), dy = radius - (y + (k / 8 + .5f) / 8);
                const float d = std::sqrt(dx * dx + dy * dy);
                if (d <= radius && (!ring || d > radius - 1.f)) ++n;
            }
            a[y * radius + x] = static_cast<uint8_t>(n * 255 / 64);
        }
    }
    upload(*out, a);
    cells_[key] = *out;
    return true;
}

void Overlay::cornerQuad(const Cell& c, float x, float y, bool flipX, bool flipY, DWORD col) {
    float u0 = static_cast<float>(c.x) / kAtlas, u1 = static_cast<float>(c.x + c.w) / kAtlas;
    float v0 = static_cast<float>(c.y) / kAtlas, v1 = static_cast<float>(c.y + c.h) / kAtlas;
    if (flipX) std::swap(u0, u1);
    if (flipY) std::swap(v0, v1);
    quad(x, y, x + c.w, y + c.h, col, col, col, col, u0, v0, u1, v1);
}

void Overlay::roundTop(float l, float t, float r, float b, float radius, DWORD c) {
    if (!inFrame_) return;
    l = std::round(l); t = std::round(t); r = std::round(r); b = std::round(b);
    const int q = static_cast<int>(std::min({radius, (r - l) / 2, b - t}));
    Cell k;
    if (q < 2 || !corner(q, false, &k)) { fill(l, t, r, b, c); return; }
    cornerQuad(k, l, t, false, false, c);
    cornerQuad(k, r - q, t, true, false, c);
    fill(l + q, t, r - q, t + q, c);
    fill(l, t + q, r, b, c);
}

void Overlay::round(float l, float t, float r, float b, float radius, DWORD c) {
    if (!inFrame_) return;
    l = std::round(l); t = std::round(t); r = std::round(r); b = std::round(b);
    const int q = static_cast<int>(std::min({radius, (r - l) / 2, (b - t) / 2}));
    Cell k;
    if (q < 2 || !corner(q, false, &k)) { fill(l, t, r, b, c); return; }
    cornerQuad(k, l, t, false, false, c);
    cornerQuad(k, r - q, t, true, false, c);
    cornerQuad(k, l, b - q, false, true, c);
    cornerQuad(k, r - q, b - q, true, true, c);
    fill(l + q, t, r - q, t + q, c);
    fill(l, t + q, r, b - q, c);
    fill(l + q, b - q, r - q, b, c);
}

void Overlay::roundFrame(float l, float t, float r, float b, float radius, DWORD c) {
    if (!inFrame_) return;
    l = std::round(l); t = std::round(t); r = std::round(r); b = std::round(b);
    const int q = static_cast<int>(std::min({radius, (r - l) / 2, (b - t) / 2}));
    Cell k;
    if (q < 2 || !corner(q, true, &k)) { frame(l, t, r, b, c); return; }
    cornerQuad(k, l, t, false, false, c);
    cornerQuad(k, r - q, t, true, false, c);
    cornerQuad(k, l, b - q, false, true, c);
    cornerQuad(k, r - q, b - q, true, true, c);
    fill(l + q, t, r - q, t + 1, c);
    fill(l + q, b - 1, r - q, b, c);
    fill(l, t + q, l + 1, b - q, c);
    fill(r - 1, t + q, r, b - q, c);
}

// ---------------------------------------------------------------- 文字

Overlay::Font& Overlay::font(int px, bool bold) {
    Font& f = fonts_[px * 2 + (bold ? 1 : 0)];
    if (!f.h) {
        f.h = CreateFontW(-px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                          OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                          bold ? kFaces[static_cast<int>(lang_)].bold : kFaces[static_cast<int>(lang_)].mid);
        SelectObject(dc_, f.h);
        TEXTMETRICW tm{};
        GetTextMetricsW(dc_, &tm);
        f.height = tm.tmHeight;
    }
    return f;
}

int Overlay::advance(wchar_t ch, int px, bool bold) {
    const uint64_t key = glyphKey(ch, px, bold);
    auto it = advances_.find(key);
    if (it != advances_.end()) return it->second;
    SelectObject(dc_, font(px, bold).h);
    SIZE sz{};
    GetTextExtentPoint32W(dc_, &ch, 1, &sz);
    return advances_[key] = sz.cx;
}

bool Overlay::glyph(wchar_t ch, int px, bool bold, Cell* out) {
    const uint64_t key = glyphKey(ch, px, bold);
    auto it = cells_.find(key);
    if (it != cells_.end()) { *out = it->second; return true; }
    const auto began = std::chrono::steady_clock::now();
    Font& f = font(px, bold);
    const int adv = advance(ch, px, bold);
    const int w = std::min(adv + kPad * 2, kGlyphBox), h = std::min(f.height, kGlyphBox);
    if (!reserve(w, h, out)) return false;
    out->advance = adv;
    std::memset(bits_, 0, static_cast<size_t>(kGlyphBox) * kGlyphBox * 4);
    SelectObject(dc_, f.h);
    TextOutW(dc_, kPad, 0, &ch, 1);
    GdiFlush();
    std::vector<uint8_t> a(static_cast<size_t>(w) * h);
    const auto* src = static_cast<const uint32_t*>(bits_);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) a[y * w + x] = static_cast<uint8_t>((src[y * kGlyphBox + x] >> 8) & 0xFF);
    upload(*out, a);
    cells_[key] = *out;
    glyphSec_ += std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    return true;
}

float Overlay::measure(const std::string& utf8, float size, bool bold) {
    if (!dc_) return 0;
    const int px = std::clamp(static_cast<int>(std::lround(size)), 9, 160);
    int w = 0;
    for (wchar_t ch : widen(utf8)) w += advance(ch, px, bold);
    return static_cast<float>(w);
}

float Overlay::text(const std::string& utf8, float x, float midY, float size, bool bold, DWORD c, Align align) {
    if (!inFrame_ || utf8.empty()) return 0;
    const int px = std::clamp(static_cast<int>(std::lround(size)), 9, 160);
    const float w = measure(utf8, size, bold);
    if (align == Align::Center) x -= w / 2;
    if (align == Align::Right) x -= w;
    x = std::round(x);
    const float y = std::round(midY - font(px, bold).height / 2.f);
    for (wchar_t ch : widen(utf8)) {
        if (ch != L' ' && ch != L'\u3000') {
            Cell g;
            if (glyph(ch, px, bold, &g))
                quad(x - kPad, y, x - kPad + g.w, y + g.h, c, c, c, c, static_cast<float>(g.x) / kAtlas,
                     static_cast<float>(g.y) / kAtlas, static_cast<float>(g.x + g.w) / kAtlas,
                     static_cast<float>(g.y + g.h) / kAtlas);
        }
        x += advance(ch, px, bold);
    }
    return w;
}

}  // namespace p4im::win
