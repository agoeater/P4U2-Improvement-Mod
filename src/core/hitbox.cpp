#include "hitbox.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <cmath>

namespace p4im {

void projectPoint(double wx, double wy, const Camera& cam, const Projection& pr, double screenW,
                  double screenH, float* outX, float* outY) {
    const double res = pr.baseWidth > 0 ? screenW / pr.baseWidth : 1.0;
    const double ppu = pr.pixelsPerUnit * cam.zoom * res;
    const double camY = pr.cameraYFollows ? cam.y : 0.0;
    *outX = static_cast<float>((wx - cam.x) * ppu + screenW / 2 + pr.offsetX * res);
    *outY = static_cast<float>(screenH * pr.groundY - (wy - camY) * ppu + pr.offsetY * res);
}

std::vector<ScreenRect> projectBoxes(const CharSnapshot& c, int player, const Camera& cam,
                                     const Projection& pr, double screenW, double screenH) {
    std::vector<ScreenRect> out;
    if (!c.valid) return out;
    const double ox = c.posX * pr.posScale;
    const double oy = c.posY * pr.posScale;
    for (const auto& b : c.boxes) {
        if (!(b.w > 0) || !(b.h > 0) || !std::isfinite(b.x) || !std::isfinite(b.y)) continue;
        double bx = b.x * pr.boxScale, bw = b.w * pr.boxScale;
        double by = b.y * pr.boxScale, bh = b.h * pr.boxScale;
        // 横：データの向きと違う方を向いていれば左右反転
        bool flip = pr.boxesFaceLeft ? c.facingRight : pr.flipWhenFacingLeft && !c.facingRight;
        if (b.world) { bx = b.x; bw = b.w; by = b.y; bh = b.h; flip = !c.facingRight; }
        double left = flip ? -(bx + bw) : bx;
        double right = left + bw;
        // 縦：世界は上向きが正。判定の y が下向きなら、上端 = -by
        double top = pr.boxYDown && !b.world ? -by : by + bh;
        double bottom = top - bh;
        float sx1, sy1, sx2, sy2;
        projectPoint(ox + left, oy + top, cam, pr, screenW, screenH, &sx1, &sy1);
        projectPoint(ox + right, oy + bottom, cam, pr, screenW, screenH, &sx2, &sy2);
        ScreenRect r;
        r.left = std::min(sx1, sx2); r.right = std::max(sx1, sx2);
        r.top = std::min(sy1, sy2); r.bottom = std::max(sy1, sy2);
        r.kind = b.kind;
        r.player = player;
        r.inv = c.inv;
        r.spent = b.spent;
        out.push_back(r);
    }
    return out;
}

std::string invLabel(uint8_t inv) {
    if (inv & kInvAll) return inv & kInvNotThrow && !(inv & kInvThrow) ? tr("投げ可") : "";
    if (inv & kInvPoint) return "";
    if (inv & kInvHead) return tr("頭");
    if (inv & kInvFoot) return tr("足");
    if (inv & kInvChest) return tr("牽制");
    if (inv & kInvShot) return tr("飛");
    return "";
}

bool BoxFilter::shows(const ScreenRect& r) const {
    if (r.player == 0 || r.player == 1 ? !side[r.player] : !side[0] && !side[1]) return false;
    switch (r.kind) {
        case BoxKind::Hurt: return hurt;
        case BoxKind::Hit: return hit;
        case BoxKind::Push: return push;
        case BoxKind::Throw: return throwRange;
        default: return true;
    }
}

void layerBoxes(std::vector<ScreenRect>& v) {
    auto order = [](BoxKind k) { return k == BoxKind::Hit ? 3 : k == BoxKind::Throw ? 2 : k == BoxKind::Push ? 1 : 0; };
    std::stable_sort(v.begin(), v.end(), [&](const ScreenRect& a, const ScreenRect& b) { return order(a.kind) < order(b.kind); });
}

uint32_t scaleAlpha(uint32_t c, int percent) {
    const uint32_t a = std::min<uint32_t>(255, (c >> 24) * static_cast<uint32_t>(std::max(0, percent)) / 100);
    return a << 24 | (c & 0xFFFFFF);
}

GameRect gameRect(int sw, int sh) {
    GameRect r{0, 0, sw, sh};
    if (sw <= 0 || sh <= 0) return r;
    const int w = static_cast<int>((sh * 16LL + 4) / 9), h = static_cast<int>((sw * 9LL + 8) / 16);
    if (sw > w + 2) { r.w = w; r.x = (sw - w) / 2; }       // 1366x768 のような端数だけの違いは、そのまま使う
    else if (sh > h + 2) { r.h = h; r.y = (sh - h) / 2; }
    return r;
}

std::vector<ScreenRect> clipToScreen(const std::vector<ScreenRect>& in, double w, double h) {
    std::vector<ScreenRect> out;
    for (auto r : in) {
        if (r.right <= 0 || r.bottom <= 0 || r.left >= w || r.top >= h) continue;
        r.left = std::max(r.left, 0.f);
        r.top = std::max(r.top, 0.f);
        r.right = std::min(r.right, static_cast<float>(w));
        r.bottom = std::min(r.bottom, static_cast<float>(h));
        if (r.right - r.left < 0.5f || r.bottom - r.top < 0.5f) continue;
        out.push_back(r);
    }
    return out;
}

}  // namespace p4im
