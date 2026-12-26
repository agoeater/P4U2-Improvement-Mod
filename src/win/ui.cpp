#include "ui.hpp"
#include "../core/i18n.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace p4im::win {

namespace {
constexpr DWORD kBg = 0xEB101218, kBgPanel = 0xC8101218, kBorder = 0x40FFFFFF, kField = 0xFF262B36, kFieldOff = 0xFF171A20;
constexpr DWORD kText = 0xFFF2F4F8, kDim = 0xFF9AA3B2, kOff = 0xFF5C6472, kGood = 0xFF5BE08A, kWarn = 0xFFFF9A4D;
constexpr DWORD kInk = 0xFF14161B;  // 差し色の上の文字

DWORD withAlpha(DWORD c, int a) { return (static_cast<DWORD>(a) << 24) | (c & 0xFFFFFF); }

// 幅に収まる文字の大きさ
float fit(Overlay& o, const std::string& t, float px, bool bold, float room) {
    for (int i = 0; i < 8; ++i) {  // 小さい字は、大きさと幅がきっちり比例しない
        const float w = o.measure(t, px, bold);
        if (w <= room || px <= 6) break;
        px = std::max(6.f, std::min(px * room / w, px - 0.5f));
    }
    return px;
}

// 幅に収まるように行を分ける。空白のある言語は空白で、日本語や中国語は字の間で切る
std::vector<std::string> wrap(Overlay& o, const std::string& t, float px, float width) {
    std::vector<std::string> out;
    std::string line;
    size_t space = std::string::npos;  // 今の行の最後の空白
    for (size_t i = 0; i < t.size();) {
        size_t n = 1;
        while (i + n < t.size() && (static_cast<unsigned char>(t[i + n]) & 0xC0) == 0x80) ++n;
        const std::string ch = t.substr(i, n);
        if (!line.empty() && o.measure(line + ch, px, false) > width) {
            if (ch == " ") { out.push_back(line); line.clear(); space = std::string::npos; i += n; continue; }
            const bool word = space != std::string::npos && space * 3 > line.size();  // 空白が遠すぎるときは字の間で切る
            const std::string rest = word ? line.substr(space + 1) : "";
            out.push_back(word ? line.substr(0, space) : line);
            line = rest;
            space = std::string::npos;
        }
        if (ch == " ") space = line.size();
        line += ch;
        i += n;
    }
    if (!line.empty() || out.empty()) out.push_back(line);
    return out;
}

DWORD toneColor(const UiRow& r, const UiTheme& th) {
    if (r.color) return r.color | 0xFF000000;
    switch (r.tone) {
        case UiRow::Tone::Good: return kGood;
        case UiRow::Tone::Warn: return kWarn;
        case UiRow::Tone::Accent: return th.accent;
        case UiRow::Tone::Dim: return kDim;
        default: return kText;
    }
}

void shadow(Overlay& o, float l, float t, float r, float b, float rad, float s) {
    for (int i = 4; i >= 1; --i) o.round(l - i * 2 * s, t - i * 2 * s + 3 * s, r + i * 2 * s, b + i * 2 * s + 3 * s, rad + i * 2 * s, 0x1C000000);
}

// キーの名前の札と説明。幅を返す（draw = false なら測るだけ）
float hint(Overlay& o, const UiHint& h, float x, float mid, float s, const UiTheme& th, bool draw) {
    const float px = 14 * s, pad = 7 * s;
    const float kw = o.measure(h.key, px, true) + pad * 2, tw = o.measure(h.text, px, false);
    if (draw) {
        const bool lit = h.toggle && h.on;
        o.round(x, mid - 10 * s, x + kw, mid + 10 * s, 4 * s, lit ? th.accent : 0xFF2C313C);
        o.text(h.key, x + pad, mid, px, true, lit ? kInk : h.on ? kText : kDim);
        o.text(h.text, x + kw + 6 * s, mid, px, false, h.on ? kText : kOff);
    }
    return kw + 6 * s + tw;
}

// 札を幅に合わせて折り返しながら並べる。高さを返す
float hints(Overlay& o, const std::vector<UiHint>& hs, float x, float y, float width, float s, const UiTheme& th, bool draw) {
    if (hs.empty()) return 0;
    const float line = 26 * s, gap = 14 * s;
    float cx = 0, cy = 0;
    for (auto& h : hs) {
        const float w = hint(o, h, 0, 0, s, th, false);
        if (cx > 0 && cx + w > width) { cx = 0; cy += line; }
        if (draw) hint(o, h, x + cx, y + cy + line / 2, s, th, true);
        cx += w + gap;
    }
    return cy + line;
}

constexpr float kMenuTextPx = 14, kMenuInner = 600;  // 設定ウィンドウの文だけの行（大きさ 1 のとき）

float menuRowH(Overlay& o, const UiRow& r) {
    switch (r.kind) {
        case UiRow::Kind::Section: return 34;
        case UiRow::Kind::Button: return 50;
        case UiRow::Kind::Text: return 6 + 20.f * static_cast<float>(wrap(o, r.label, kMenuTextPx, kMenuInner - 4).size());
        default: return r.note.empty() ? 33.f : 52.f;
    }
}

// 絵の枠に収まる大きさにして、足元をそろえて描く。cx = 左右の中心、foot = 足元の高さ
void sprite(Overlay& o, int slot, float cx, float foot, float maxW, float maxH, float maxScale) {
    int w, h;
    if (!o.imageSize(slot, &w, &h)) return;
    const float k = std::min({maxW / static_cast<float>(w), maxH / static_cast<float>(h), maxScale});
    const float l = std::round(cx - w * k / 2), t = std::round(foot - h * k);
    o.image(slot, l, t, std::round(l + w * k), std::round(foot));
}

// メニューの右の絵（キャラ・ペルソナ・メガネを 1 枚に、下にステージ）
void drawPreview(Overlay& o, const UiPreview& v, const PreviewData& pd, const PreviewData::Tint& tint, float x, float y, float W, float H, float s, const UiTheme& th) {
    const uint64_t who = (static_cast<uint64_t>(v.stamp) << 40) | (static_cast<uint64_t>(v.chara + 1) << 32);
    const uint64_t body = who | static_cast<uint64_t>(v.color) << 16 | static_cast<uint64_t>(v.glasses + 1) << 8 | (v.shadow ? 1u : 0u);
    const uint64_t persona = who | static_cast<uint64_t>(v.persona + 1);
    auto put = [&](int slot, uint64_t key, auto make) {
        if (!o.needImage(slot, key)) return;
        const PreviewImage i = make();
        o.setImage(slot, key, i.w, i.h, i.px.data());
    };
    put(0, body, [&] { return pd.body(v.chara, v.color, v.glasses, v.shadow, tint); });
    put(1, persona, [&] { return v.persona >= 0 ? pd.persona(v.chara, v.persona, tint) : PreviewImage{}; });
    put(2, static_cast<uint64_t>(v.stage + 1), [&] { return pd.stage(v.stage); });

    const float pad = 14 * s, rad = 10 * s, head = 46 * s, l = x + pad, r = x + W - pad;
    shadow(o, x, y, x + W, y + H, rad, s);
    o.round(x, y, x + W, y + H, rad, kBg);
    o.roundTop(x, y, x + W, y + head, rad, 0xFF1A1D25);
    o.fill(x, y + head - 2 * s, x + W, y + head, th.accent);
    const float hm = y + head / 2 - s, tw = o.measure(v.tag, 15 * s, true) + 16 * s;
    o.round(l, hm - 12 * s, l + tw, hm + 12 * s, 4 * s, th.accent);
    o.text(v.tag, l + 8 * s, hm, 15 * s, true, kInk);
    o.text(v.title, l + tw + 10 * s, hm, fit(o, v.title, 19 * s, true, r - l - tw - 10 * s), true, kText);

    // 下にステージ
    int sw, sh;
    float bottom = y + H - pad;
    if (o.imageSize(2, &sw, &sh)) {
        const float ih = std::round((r - l) * static_cast<float>(sh) / static_cast<float>(sw)), it = std::round(bottom - ih);
        o.image(2, l, it, r, bottom);
        o.gradientV(l, bottom - 44 * s, r, bottom, 0x00000000, 0xD0000000);
        o.text(v.stageTitle, r - 10 * s, bottom - 14 * s, 16 * s, true, kText, Align::Right);
        o.frame(l, it, r, bottom, kBorder);
        bottom = it - 10 * s;
    }
    const float top = y + head + 10 * s, h = bottom - top, w = r - l, foot = bottom - 10 * s;
    o.gradientV(l, top, r, bottom, 0xFF343B4A, 0xFF20242E);
    o.gradientV(l, bottom - 60 * s, r, bottom, withAlpha(th.accent, 0), withAlpha(th.accent, 0x30));
    int pw, ph;
    const bool two = o.imageSize(1, &pw, &ph);
    if (two) sprite(o, 1, l + w * 0.62f, foot - 6 * s, w * 0.74f, h - 24 * s, 1.2f * s);
    sprite(o, 0, l + w * (two ? 0.27f : 0.5f), foot, w * (two ? 0.52f : 0.9f), h * (two ? 0.72f : 0.92f), 1.2f * s);
    o.frame(l, top, r, bottom, kBorder);
    // メガネの色は全身の絵だと小さいので、顔を大きくして隅に出す
    int fx, fy, bw, bh;
    if (v.glasses >= 0 && pd.face(v.chara, &fx, &fy) && o.imageSize(0, &bw, &bh)) {
        const float cut = 34, box = 102 * s, x0 = l + 8 * s, y0 = top + 8 * s;
        o.fill(x0, y0, x0 + box, y0 + box, 0xFF4A5263);
        // 絵の外にはみ出す分は描かない
        const float sx = std::max(0.f, fx - cut / 2), sy = std::max(0.f, fy - cut / 2);
        const float ex = std::min(static_cast<float>(bw), fx + cut / 2), ey = std::min(static_cast<float>(bh), fy + cut / 2), k = box / cut;
        o.imagePart(0, x0 + (sx - fx + cut / 2) * k, y0 + (sy - fy + cut / 2) * k, x0 + (ex - fx + cut / 2) * k, y0 + (ey - fy + cut / 2) * k, sx, sy, ex - sx, ey - sy);
        o.frame(x0, y0, x0 + box, y0 + box, th.accent);
    }
}
}  // namespace

void drawMenu(Overlay& o, const UiWindow& w, int sw, int sh, float s, const UiTheme& th, UiAnim& anim, float dt,
              const PreviewData* pd, const PreviewData::Tint& tint) {
    float rowsH = 0;
    for (auto& r : w.rows) rowsH += menuRowH(o, r);
    const float titleH = 46, footPad = 12;
    // 画面に収まらないときは縮める
    const float need = (titleH + rowsH + 8 + footPad * 2 + 60) * s;
    if (need > sh * 0.94f) s *= sh * 0.94f / need;
    const bool pic = pd && pd->ok() && w.preview.chara >= 0;
    const float all = pic ? 640.f + 12.f + 440.f : 640.f;
    if (all * s > sw * 0.97f) s = sw * 0.97f / all;
    const float W = std::round(640 * s), pad = 20 * s, full = std::round(all * s);
    const float footH = hints(o, w.hints, 0, 0, W - pad * 2, s, th, false);
    const float H = std::round((titleH + rowsH + 8 + footPad * 2) * s + footH);

    anim.shown = std::min(1.f, anim.shown + dt / 0.12f);
    const float ease = 1 - (1 - anim.shown) * (1 - anim.shown);
    o.setAlpha(ease);
    const float x = std::round(w.atRight ? sw - full - 16 * s : (sw - full) / 2), y = std::round((sh - H) / 2 + (1 - ease) * 14 * s), rad = 10 * s;

    if (pic) drawPreview(o, w.preview, *pd, tint, std::round(x + W + 12 * s), y, std::round(440 * s), H, s, th);
    shadow(o, x, y, x + W, y + H, rad, s);
    o.round(x, y, x + W, y + H, rad, kBg);
    // タイトル
    o.roundTop(x, y, x + W, y + titleH * s, rad, 0xFF1A1D25);
    o.fill(x, y + titleH * s - 2 * s, x + W, y + titleH * s, th.accent);
    const float tm = y + (titleH / 2 - 1) * s;
    o.round(x + pad, tm - 10 * s, x + pad + 5 * s, tm + 10 * s, 2 * s, th.accent);
    const float titleW = o.text(w.title, x + pad + 15 * s, tm, 21 * s, true, kText);
    o.text(w.caption, x + W - pad, tm, fit(o, w.caption, 14 * s, false, W - pad * 2 - 15 * s - titleW - 16 * s), false, kDim, Align::Right);

    // 選んでいる行の印を先に描く
    float cy = y + (titleH + 4) * s, target = -1, targetH = 0;
    for (auto& r : w.rows) {
        const float h = menuRowH(o, r) * s;
        if (r.selected) { target = cy - y; targetH = h; }
        cy += h;
    }
    if (target >= 0) {
        if (anim.mark < 0) anim.mark = target;
        anim.mark += (target - anim.mark) * std::min(1.f, dt * 22.f);
        if (std::fabs(target - anim.mark) < 1.f) anim.mark = target;
        const float my = std::round(y + anim.mark);
        o.gradientH(x + 1, my, x + W - 1, my + targetH, withAlpha(th.accent, 0x48), withAlpha(th.accent, 0x08));
        o.fill(x + 1, my, x + 1 + 4 * s, my + targetH, th.accent);
    }

    const float fx = x + 190 * s, fr = x + W - pad;  // 値の欄
    cy = y + (titleH + 4) * s;
    for (auto& r : w.rows) {
        const float h = menuRowH(o, r) * s, mid = cy + h / 2;
        switch (r.kind) {
            case UiRow::Kind::Section: {
                const float lw = o.text(r.label, x + pad, mid + 2 * s, 15 * s, true, th.accent);
                o.gradientH(x + pad + lw + 12 * s, std::round(mid + 2 * s), fr, std::round(mid + 2 * s) + 1, withAlpha(th.accent, 0x70), withAlpha(th.accent, 0));
                break;
            }
            case UiRow::Kind::Button: {
                const float bt = cy + 8 * s, bb = cy + h - 6 * s;
                o.round(x + pad, bt, fr, bb, 6 * s, r.selected ? th.accent : 0xFF2C313C);
                o.text(r.label, x + W / 2, (bt + bb) / 2, fit(o, r.label, 18 * s, true, fr - x - pad - 24 * s), true, r.selected ? kInk : kText, Align::Center);
                break;
            }
            case UiRow::Kind::Text:
            {
                float ty = cy + 13 * s;
                for (auto& t : wrap(o, r.label, kMenuTextPx, kMenuInner - 4)) {
                    o.text(t, x + pad, ty, fit(o, t, kMenuTextPx * s, false, fr - x - pad), false, toneColor(r, th));
                    ty += 20 * s;
                }
                break;
            }
            default: {
                o.text(r.label, x + pad + 8 * s, mid, fit(o, r.label, 17 * s, false, fx - x - pad - 18 * s), false, !r.enabled ? kOff : r.selected ? kText : kDim);
                const float ft = cy + 3 * s, fb = cy + h - 3 * s;
                o.round(fx, ft, fr, fb, 5 * s, r.enabled ? kField : kFieldOff);
                if (r.percent > 0 && r.enabled)
                    o.round(fx, ft, fx + (fr - fx) * std::max(3, r.percent) / 100.f, fb, 5 * s, withAlpha(th.accent, r.selected ? 0x80 : 0x40));
                if (r.selected && r.enabled) {
                    o.roundFrame(fx, ft, fr, fb, 5 * s, th.accent);
                    o.text("◀", fx + 16 * s, mid, 12 * s, false, th.accent, Align::Center);
                    o.text("▶", fr - 16 * s, mid, 12 * s, false, th.accent, Align::Center);
                }
                float px = 18 * s;  // 長い曲名は欄に収まるまで小さくする
                float right = fr;
                if (!r.swatches.empty()) {  // 右側に色見本を並べる
                    right = fx + (fr - fx) * 0.40f;
                    const float x1 = fr - 32 * s, cw = (x1 - right) / static_cast<float>(r.swatches.size());
                    for (size_t i = 0; i < r.swatches.size(); ++i)
                        o.fill(std::round(right + cw * static_cast<float>(i)), ft + 6 * s, std::round(right + cw * static_cast<float>(i + 1)), fb - 6 * s, r.swatches[i]);
                }
                px = fit(o, r.value, px, true, right - fx - 60 * s);
                float subPx = 13 * s, vc = (fx + right) / 2;
                if (!r.sub.empty()) {  // 補足と重なるときは、値を左に寄せ、それでも足りなければ両方小さくする
                    const float l0 = fx + 30 * s, r0 = fr - 32 * s, gap = 14 * s;
                    float vw = o.measure(r.value, px, true), sub = o.measure(r.sub, subPx, false);
                    if (vc + vw / 2 + gap > r0 - sub) {
                        if (const float both = vw + sub, room = r0 - l0 - gap; both > room) {
                            px *= room / both;
                            subPx *= room / both;
                            vw = o.measure(r.value, px, true);
                            sub = o.measure(r.sub, subPx, false);
                        }
                        vc = std::min(vc, std::max(l0 + vw / 2, r0 - sub - gap - vw / 2));
                    }
                }
                const float vm = r.note.empty() ? mid : mid - 9 * s;
                o.text(r.value, vc, vm, px, true, r.enabled ? toneColor(r, th) : kOff, Align::Center);
                if (!r.note.empty()) o.text(r.note, (fx + fr) / 2, mid + 13 * s, fit(o, r.note, 13 * s, false, fr - fx - 20 * s), false, kDim, Align::Center);
                o.text(r.sub, fr - 32 * s, mid, subPx, false, r.enabled ? kDim : kOff, Align::Right);
            }
        }
        cy += h;
    }
    cy += 4 * s;
    o.fill(x + pad, std::round(cy + footPad * s * 0.5f), fr, std::round(cy + footPad * s * 0.5f) + 1, 0x24FFFFFF);
    hints(o, w.hints, x + pad, cy + footPad * s, W - pad * 2, s, th, true);
    o.roundFrame(x, y, x + W, y + H, rad, kBorder);
    o.setAlpha(1.f);
}

void drawHitboxes(Overlay& o, const std::vector<ScreenRect>& rects, const std::vector<std::pair<float, float>>& origins, const Colors& col, float s) {
    auto pick = [&](const ScreenRect& r) -> std::pair<uint32_t, uint32_t> {
        switch (r.kind) {
            case BoxKind::Hit: return {col.hit, col.hitEdge};
            case BoxKind::Push: return {col.push, r.inv & (kInvAll | kInvThrow) ? col.pushInv : col.pushEdge};
            case BoxKind::Throw: return {col.throwFill, col.throwEdge};
            default: break;
        }
        if (r.inv & kInvAll) return {col.invuln, col.invulnEdge};
        if (r.inv & kInvPoint) return {col.point, col.pointEdge};
        if (r.inv & kInvPart) return {col.part, col.partEdge};
        return {col.hurt, col.hurtEdge};
    };
    for (auto& r : rects)
        if (const auto c = scaleAlpha(pick(r).first, r.spent ? 0 : col.fill); c >> 24) o.fill(r.left, r.top, r.right, r.bottom, c);
    const float line = std::max(1.f, std::round(static_cast<float>(col.line) * s));
    for (auto& r : rects) {
        const float n = std::max(1.f, std::min(line, std::floor(std::min(r.right - r.left, r.bottom - r.top) / 2)));  // 小さい判定が枠だけにならないように
        const auto c = scaleAlpha(pick(r).second, r.spent ? 45 : 100);
        o.fill(r.left, r.top, r.right, r.top + n, c);
        o.fill(r.left, r.bottom - n, r.right, r.bottom, c);
        o.fill(r.left, r.top + n, r.left + n, r.bottom - n, c);
        o.fill(r.right - n, r.top + n, r.right, r.bottom - n, c);
    }
    // 一部の攻撃だけの無敵は、色だけでは分からないので、いちばん上の喰らい判定の上に名前を出す
    for (int p = 0; p < 3; ++p) {
        const ScreenRect* top = nullptr;
        for (auto& r : rects)
            if (r.kind == BoxKind::Hurt && r.player == p && (r.inv & (kInvPart | kInvNotThrow)) && (!top || r.top < top->top)) top = &r;
        const std::string name = top ? invLabel(top->inv) : "";
        if (name.empty()) continue;
        const float px = 14 * s, half = o.measure(name, px, true) / 2 + 6 * s, cx = (top->left + top->right) / 2, y = std::max(12 * s, top->top - 14 * s);
        o.round(cx - half, y - 10 * s, cx + half, y + 10 * s, 4 * s, kBgPanel);
        o.text(name, cx, y, px, true, top->inv & kInvAll ? col.invulnEdge : col.partEdge, Align::Center);
    }
    for (auto& p : origins) {
        o.fill(p.first - 6 * s, p.second - 1, p.first + 6 * s, p.second + 1, col.origin);
        o.fill(p.first - 1, p.second - 6 * s, p.first + 1, p.second + 6 * s, col.origin);
    }
}

void drawPanel(Overlay& o, const UiWindow& w, float x, float y, float s, const UiTheme& th) {
    const float titleH = 32 * s, rowH = 25 * s, pad = 12 * s, px = 16 * s, subPx = 14 * s, maxW = 900 * s;
    float labelW = 92 * s;  // 見出しの幅。長い言語では広げる
    for (auto& r : w.rows) if (r.kind != UiRow::Kind::Text) labelW = std::max(labelW, o.measure(r.label, subPx, false) + 12 * s);
    float W = std::max(400 * s, o.measure(w.title, px, true) + o.measure(w.caption, subPx, false) + pad * 2 + 16 * s);
    for (auto& r : w.rows) {
        const float need = r.kind == UiRow::Kind::Text
            ? o.measure(r.label, subPx, false)
            : labelW + o.measure(r.value, px, true) + (r.sub.empty() ? 0 : 12 * s + o.measure(r.sub, subPx, false));
        W = std::max(W, std::min(maxW, need + pad * 2));
    }
    W = std::round(W);
    size_t lines = 0;
    std::vector<std::vector<std::string>> texts;  // 文だけの行は、広がりすぎるなら折り返す
    for (auto& r : w.rows) {
        texts.push_back(r.kind == UiRow::Kind::Text ? wrap(o, r.label, subPx, W - pad * 2 + 1) : std::vector<std::string>(1));
        lines += texts.back().size();
    }
    const float hintH = hints(o, w.hints, 0, 0, W - pad * 2, s, th, false);
    const float H = std::round(titleH + 6 * s + rowH * lines + (hintH > 0 ? hintH + 12 * s : 6 * s));
    x = std::round(x);
    y = std::round(y);
    const float rad = 8 * s;
    o.round(x, y, x + W, y + H, rad, kBgPanel);
    o.roundTop(x, y, x + W, y + titleH, rad, 0xD01A1D25);
    o.gradientH(x, y + titleH - 2 * s, x + W, y + titleH, th.accent, withAlpha(th.accent, 0x20));
    o.text(w.title, x + pad, y + titleH / 2 - 1, px, true, kText);
    o.text(w.caption, x + W - pad, y + titleH / 2 - 1, subPx, false, kDim, Align::Right);
    float cy = y + titleH + 4 * s;
    for (size_t i = 0; i < w.rows.size(); ++i) {
        const auto& r = w.rows[i];
        const float mid = cy + rowH / 2;
        if (r.kind == UiRow::Kind::Text) {
            for (auto& t : texts[i]) { o.text(t, x + pad, cy + rowH / 2, subPx, false, toneColor(r, th)); cy += rowH; }
            continue;
        } else {
            o.text(r.label, x + pad, mid, subPx, false, kDim);
            const float vw = o.text(r.value, x + pad + labelW, mid, px, true, toneColor(r, th));
            o.text(r.sub, x + pad + labelW + vw + 12 * s, mid, fit(o, r.sub, subPx, false, W - pad * 2 - labelW - vw - 11 * s), false, kDim);
        }
        cy += rowH;
    }
    if (hintH > 0) {
        o.fill(x + pad, std::round(cy + 3 * s), x + W - pad, std::round(cy + 3 * s) + 1, 0x24FFFFFF);
        hints(o, w.hints, x + pad, cy + 8 * s, W - pad * 2, s, th, true);
    }
    o.roundFrame(x, y, x + W, y + H, rad, kBorder);
}

namespace {
DWORD kindColor(FrameKind k) {
    switch (k) {
        case FrameKind::Idle: return 0xFF2A2E37;
        case FrameKind::Startup: return 0xFF30C860;    // 発生：緑
        case FrameKind::Active: return 0xFFF03C3C;     // 持続：赤
        case FrameKind::Recovery: return 0xFF3C80F0;   // 硬直：青
        case FrameKind::Busy: return 0xFF7C859C;       // 攻撃判定の無い行動
        case FrameKind::Hitstun: return 0xFFF0CC28;    // のけぞり：黄
        case FrameKind::Blockstun: return 0xFFF08828;  // ガード硬直：橙
    }
    return 0xFF000000;
}

DWORD darker(DWORD c) {
    return (c & 0xFF000000) | (((c >> 16 & 0xFF) * 7 / 10) << 16) | (((c >> 8 & 0xFF) * 7 / 10) << 8) | ((c & 0xFF) * 7 / 10);
}
}  // namespace

void drawPauseBar(Overlay& o, const std::vector<UiHint>& keys, int w, int h, float s, const UiTheme& th) {
    const std::string title = tr("一時停止中");
    const float pad = 16 * s, gap = 14 * s, H = std::round(40 * s), titleW = o.measure(title, 18 * s, true);
    float W = pad * 2 + titleW;
    for (auto& k : keys) W += gap + hint(o, k, 0, 0, s, th, false);
    const float x = std::round((w - W) / 2), y = std::round(h - 82 * s - H), mid = y + H / 2;  // フレームメーターの上
    o.round(x, y, x + W, y + H, 8 * s, kBgPanel);
    o.roundFrame(x, y, x + W, y + H, 8 * s, th.accent);
    o.text(title, x + pad, mid, 18 * s, true, th.accent);
    float cx = x + pad + titleW + gap;
    for (auto& k : keys) cx += hint(o, k, cx, mid, s, th, true) + gap;
}

void drawNotice(Overlay& o, const std::string& text, int below, int w, float s, const UiTheme& th) {
    if (text.empty()) return;
    const float pad = 14 * s, H = std::round(32 * s), px = 16 * s;
    const float W = pad * 2 + o.measure(text, px, true), x = std::round((static_cast<float>(w) - W) / 2);
    const float y = std::round(4 * s) + static_cast<float>(below) * (H + std::round(4 * s));
    o.setAlpha(1);
    o.round(x, y, x + W, y + H, 6 * s, kBg);
    o.roundFrame(x, y, x + W, y + H, 6 * s, th.accent);
    o.text(text, x + pad, y + H / 2, px, true, kText);
}

void drawRematchCover(Overlay& o, const std::string& text, int stage, float shown, double now, int w, int h, float s, const UiTheme& th) {
    const float W = static_cast<float>(w), H = static_cast<float>(h), cx = W / 2, cy = H / 2;
    o.setAlpha(shown);
    o.gradientV(0, 0, W, H, 0xFF0B0D13, 0xFF1A1F2B);
    o.gradientH(0, cy - 74 * s, cx, cy + 74 * s, 0x00000000, 0xA0000000);
    o.gradientH(cx, cy - 74 * s, W, cy + 74 * s, 0xA0000000, 0x00000000);
    const std::string title = tr("再戦");
    const float px = 52 * s, sub = 20 * s;
    o.text(title, cx - o.measure(title, px, true) / 2, cy - 30 * s, px, true, th.accent);
    o.text(text, cx - o.measure(text, sub, false) / 2, cy + 22 * s, sub, false, kText);
    // 4 段階の進み具合。今のところは、ゆっくり明るさが変わる
    const float bw = 44 * s, bh = 5 * s, gap = 8 * s, x0 = std::round(cx - (4 * bw + 3 * gap) / 2), y = std::round(cy + 50 * s);
    for (int i = 0; i < 4; ++i) {
        const float x = x0 + static_cast<float>(i) * (bw + gap);
        o.setAlpha(shown);
        o.round(x, y, x + bw, y + bh, bh / 2, kFieldOff);
        if (i > stage) continue;
        o.setAlpha(i < stage ? shown : shown * (0.65f + 0.35f * static_cast<float>(std::sin(now * 5))));
        o.round(x, y, x + bw, y + bh, bh / 2, th.accent);
    }
    o.setAlpha(1);
}

void drawJoins(Overlay& o, const std::vector<JoinLine>& lines, double now, int w, float s, const UiTheme& th) {
    const float pad = 14 * s, gap = 14 * s, H = std::round(32 * s), px = 17 * s, sub = 14 * s;
    const float barW = 4 * s, barGap = 2 * s, bars = 4 * barW + 3 * barGap;
    float y = std::round(4 * s);
    for (const auto& l : lines) {
        o.setAlpha(std::clamp(static_cast<float>(now - l.since) * 6, 0.f, 1.f));
        const std::string who = l.name.empty() ? std::string(tr("誰かが入室しました")) : trf("{0} さんが入室しました", l.name);
        const std::string label = l.ping < 0 && l.left ? tr("すぐに退室しました") : l.toMe ? tr("自分との回線") : tr("部屋主との回線");
        const std::string value = l.ping >= 0 ? std::to_string(l.ping) + " ms" : l.left ? "" : tr("測定中…");
        const float whoW = o.measure(who, px, true), labelW = o.measure(label, sub, false), valueW = value.empty() ? 0 : 8 * s + o.measure(value, px, true);
        const float tagW = l.mod ? std::round(o.measure("mod", sub, true) + 14 * s) : 0;  // 同じ mod を入れている人の印
        const float W = pad * 2 + whoW + (l.mod ? 8 * s + tagW : 0) + gap + labelW + valueW + (l.ping >= 0 ? 8 * s + bars : 0);
        const float x = std::round((static_cast<float>(w) - W) / 2), mid = y + H / 2;
        o.round(x, y, x + W, y + H, 6 * s, kBg);
        o.roundFrame(x, y, x + W, y + H, 6 * s, th.accent);
        float cx = x + pad;
        o.text(who, cx, mid, px, true, kText);
        cx += whoW;
        if (l.mod) {
            cx = std::round(cx + 8 * s);
            o.round(cx, mid - 10 * s, cx + tagW, mid + 10 * s, 4 * s, th.accent);
            o.text("mod", cx + 7 * s, mid, sub, true, 0xFF12141A);
            cx += tagW;
        }
        cx += gap;
        o.text(label, cx, mid, sub, false, kDim);
        cx += labelW;
        const int n = pingBars(l.ping);
        const DWORD tone = l.ping < 0 ? kDim : n >= 3 ? kGood : n == 2 ? th.accent : kWarn;
        if (!value.empty()) o.text(value, cx + 8 * s, mid, px, true, tone);
        cx += valueW + 8 * s;
        if (l.ping >= 0)
            for (int i = 0; i < 4; ++i) {
                const float bx = std::round(cx + static_cast<float>(i) * (barW + barGap)), base = std::round(mid + 7 * s);
                o.fill(bx, base - std::round((5 + 3 * static_cast<float>(i)) * s), bx + std::max(1.f, std::round(barW)), base, i < n ? tone : kOff);
            }
        y += H + std::round(4 * s);
    }
    o.setAlpha(1);
}

void drawFrameMeter(Overlay& o, const MeterView& v, int w, int h, float s) {
    constexpr int N = MeterView::kCells;
    if (!v.ready) return;
    const float cell = std::max(2.f, std::floor(std::min(8.f * s, (w * 0.8f) / N)));
    const float rowH = std::round(16.f * s), invH = std::max(1.f, std::round(3.f * s)), gap = 4.f * s, label = 32.f * s, pad = 7.f * s;
    const float total = cell * N;
    const float x0 = std::round((w - total) / 2.f);
    const float bodyH = (rowH + invH + gap) * 2.f;
    float y = std::round(h - bodyH - 18.f * s);
    const float l = x0 - label, t = y - pad, r = x0 + total + pad, b = y + bodyH + pad - gap;
    o.round(l, t, r, b, 7 * s, kBgPanel);
    if (v.fixed)  // 10 フレームごとの目盛り
        for (int i = 10; i < N; i += 10) o.fill(x0 + i * cell - 1, t + 2 * s, x0 + i * cell, b - 2 * s, 0x48FFFFFF);
    for (int p = 0; p < 2; ++p) {
        const float mid = y + rowH / 2;
        o.text(p == 0 ? "1P" : "2P", l + label / 2, mid, 13 * s, true, p == 0 ? 0xFFFF7A7A : 0xFF7AB4FF, Align::Center);
        for (int i = 0; i < N; ++i) {
            const auto& c = v.cells[p][i];
            const float x = x0 + i * cell;
            o.setAlpha(!c.used ? 0.4f : c.old ? 0.3f : 1.f);
            const DWORD k = kindColor(c.kind);
            o.gradientV(x, y, x + cell - 1, y + rowH, k, darker(k));
            if (c.used && c.inv)  // 白 = 全身無敵、紫 = 攻撃を受け止める、青 = 一部の攻撃だけ、水色 = 投げ無敵
                o.fill(x, y + rowH + 1, x + cell - 1, y + rowH + 1 + invH, c.inv & kInvAll ? 0xFFFFFFFF : c.inv & kInvPoint ? 0xFFB070FF : c.inv & kInvPart ? 0xFF6C9CFF : 0xFF40E0FF);
        }
        // 数字は、となりのマスに隠れないように、色を全部塗ってから書く
        const float px = 13 * s;
        for (int i = 0; i < N; ++i) {
            const auto& c = v.cells[p][i];
            if (c.count < 2) continue;  // 1 フレームだけの所は見れば分かる。書くと、となりの数字とつながって読めない
            o.setAlpha(c.old ? 0.45f : 1.f);
            const std::string n = std::to_string(c.count);
            const float tw = o.measure(n, px, true), x1 = x0 + (i + 1) * cell - 1;
            const float x = std::round(x1 - tw);
            for (const auto& d : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}}) o.text(n, x + d.first, mid + d.second, px, true, 0xE0101218);
            o.text(n, x, mid, px, true, 0xFFFFFFFF);
        }
        o.setAlpha(1);
        y = std::round(y + rowH + invH + gap);
    }
    o.roundFrame(l, t, r, b, 7 * s, kBorder);
}

// オンラインの対戦中: ping（上）とロールバック（下）の推移
void drawNetGraph(Overlay& o, const NetMeter& net, int w, int h, float s) {
    const auto& hist = net.history();
    if (hist.empty()) return;
    const float pad = 10 * s, head = 24 * s, gw = 340 * s, pingH = 44 * s, rbH = 26 * s, gap = 6 * s;
    const float r = std::round(w - 10 * s), b = std::round(h - 10 * s);
    const float l = std::round(r - gw - pad * 2), t = std::round(b - head - pingH - gap - rbH - pad);
    const float x0 = l + pad, x1 = r - pad, y1 = t + head + pingH, y2 = b - pad;
    o.round(l, t, r, b, 7 * s, kBgPanel);
    double top = 100, rbTop = 8;  // 目盛りの上の端。大きい値が出たら広げる
    for (auto& m : hist) {
        top = std::max(top, m.pingMs.value_or(0));
        rbTop = std::max(rbTop, m.rollbackPeak.value_or(0));
    }
    const std::string scale = trf("上の端 {0} ms / {1} F", static_cast<int>(top + 0.5), static_cast<int>(rbTop + 0.5));
    const float sw = o.text(scale, x1, t + head / 2 + 1, fit(o, scale, 13 * s, false, gw * 0.55f), false, kDim, Align::Right);
    o.text(tr("ping / ロールバック"), x0, t + head / 2 + 1, fit(o, tr("ping / ロールバック"), 13 * s, false, gw - sw - 10 * s), false, kDim);
    o.fill(x0, y1, x1, y1 + 1, 0x30FFFFFF);
    o.fill(x0, y2, x1, y2 + 1, 0x30FFFFFF);
    const double span = net.historySec(), tEnd = hist.back().t;
    auto xAt = [&](double when) { return x0 + static_cast<float>((when - (tEnd - span)) / span) * gw; };
    for (size_t i = 0; i < hist.size(); ++i) {
        const auto& m = hist[i];
        const float a = std::round(std::max(x0, xAt(m.t)));  // 端数があると重なって縦じまになる
        // 次の点まで塗る。間が 1 秒より空いていたら（試合の合間）つながない
        const double next = i + 1 < hist.size() && hist[i + 1].t - m.t < 1 ? hist[i + 1].t : m.t + 0.1;
        const float e = std::round(std::min(x1, xAt(next)));
        if (e <= a) continue;
        if (m.pingMs) {
            const DWORD c = *m.pingMs <= 60 ? kGood : *m.pingMs <= 120 ? 0xFFFFE066 : kWarn;
            const float y = y1 - std::max(2 * s, pingH * static_cast<float>(*m.pingMs / top));
            o.gradientV(a, y, e, y1, withAlpha(c, 0x90), withAlpha(c, 0x18));
            o.fill(a, y, e, y + std::max(1.f, 2 * s), c);
        }
        if (m.rollback && *m.rollback > 0) {
            const double peak = m.rollbackPeak.value_or(*m.rollback);
            const DWORD c = peak <= 3 ? 0xFF6FB6FF : peak <= 6 ? 0xFFFFE066 : kWarn;
            o.fill(a, y2 - rbH * static_cast<float>(peak / rbTop), e, y2, withAlpha(c, 0x50));
            o.fill(a, y2 - rbH * static_cast<float>(*m.rollback / rbTop), e, y2, c);
        }
    }
    o.roundFrame(l, t, r, b, 7 * s, kBorder);
}

namespace {
// 段々の線。lo〜hi を高さいっぱいに取る
void steps(Overlay& o, const std::vector<OnlineCard::Point>& v, float l, float t, float r, float b, double lo, double hi, float s, DWORD fixed) {
    if (v.empty()) return;
    const float th = std::max(2.f, 2.5f * s), step = (r - l) / static_cast<float>(std::max<size_t>(8, v.size()));
    auto yAt = [&](double y) { return b - (b - t) * static_cast<float>((y - lo) / (hi - lo)); };
    float x = l, prev = yAt(v[0].y);
    for (auto& p : v) {
        const float y = yAt(p.y);
        const DWORD c = fixed ? fixed : p.argb;
        o.gradientV(x, y, x + step, b, withAlpha(c, 0x40), withAlpha(c, 0x08));
        o.fill(x, std::min(prev, y), x + th, std::max(prev, y) + th, c);
        o.fill(x, y, x + step, y + th, c);
        prev = y;
        x += step;
    }
    o.round(x - 4 * s, prev + th / 2 - 4 * s, x + 4 * s, prev + th / 2 + 4 * s, 4 * s, 0xFFFFFFFF);  // 今
}
}  // namespace

// メニューやロビー: 段位とカラーの今と推移、最近の試合
void drawOnlineCard(Overlay& o, const OnlineCard& k, int w, int h, float s, const UiTheme& th) {
    const float W = 470 * s, pad = 14 * s, titleH = 32 * s, line = 28 * s, chart = 56 * s, gap = 8 * s, rowH = 24 * s;
    const float labelW = std::max(54 * s, std::max(o.measure(tr("段位"), 14 * s, false), o.measure(tr("カラー"), 14 * s, false)) + 14 * s);
    // 値の右に置くと小さくなりすぎる補足は、次の行に回す
    const float subH = 20 * s;
    auto below = [&](const std::string& v, const std::string& sub) {
        const float room = W - pad * 2 - labelW - o.measure(v, 20 * s, true) - 12 * s;
        const float px = fit(o, sub, 14 * s, false, room);
        return px < 10.5f * s || o.measure(sub, px, false) > room;
    };
    const bool rankBelow = below(k.rank, k.rankSub), colorBelow = below(k.color, k.colorSub);
    const float H = titleH + gap + (line + chart + gap) * 2 + (rankBelow ? subH : 0) + (colorBelow ? subH : 0) + rowH + (k.recent.empty() ? 0 : gap + rowH * k.recent.size()) + gap;
    const float x = std::round(w - W - 10 * s), y = std::round(h - H - 10 * s), rad = 8 * s, l = x + pad, r = x + W - pad;
    o.round(x, y, x + W, y + H, rad, 0xE0101218);
    o.roundTop(x, y, x + W, y + titleH, rad, 0xD01A1D25);
    o.gradientH(x, y + titleH - 2 * s, x + W, y + titleH, th.accent, withAlpha(th.accent, 0x20));
    o.text(tr("オンラインの戦績"), l, y + titleH / 2 - 1, 16 * s, true, kText);
    float cy = y + titleH + gap;
    auto head = [&](const char* name, const std::string& v, const std::string& sub, DWORD c, bool under) {
        const float mid = cy + line / 2;
        o.text(name, l, mid, 14 * s, false, kDim);
        const float vw = o.text(v, l + labelW, mid, 20 * s, true, c);
        const float room = under ? r - l : r - (l + labelW + vw + 12 * s);
        o.text(sub, r, under ? cy + line + subH / 2 - 2 * s : mid, fit(o, sub, 14 * s, false, room), false, kDim, Align::Right);
        cy += line + (under ? subH : 0);
    };
    const float axis = 46 * s;  // 右の目盛りの名前
    auto graph = [&](const std::vector<OnlineCard::Point>& v, const OnlineCard::Scale& sc, DWORD c) {
        o.fill(l, cy, r, cy + chart, 0x60000000);
        std::vector<float> used;  // 名前を書いた高さ。大事なものから順に、重ならないものだけ書く
        for (auto& t : sc.ticks) {
            const float gy = cy + chart - chart * static_cast<float>((t.y - sc.lo) / (sc.hi - sc.lo));
            o.fill(l, gy, r - axis, gy + 1, t.argb ? withAlpha(t.argb, 0x50) : 0x28FFFFFF);
            const float ty = std::clamp(gy, cy + 7 * s, cy + chart - 7 * s);
            if (std::any_of(used.begin(), used.end(), [&](float u) { return std::abs(u - ty) < 13 * s; })) continue;
            used.push_back(ty);
            o.text(t.name, r - 4 * s, ty, fit(o, t.name, 12 * s, false, axis - 4 * s), false, t.argb ? t.argb : kDim, Align::Right);
        }
        steps(o, v, l, cy, r - axis - 6 * s, cy + chart, sc.lo, sc.hi, s, c);
        cy += chart + gap;
    };
    head(tr("段位"), k.rank, k.rankSub, kText, rankBelow);
    graph(k.ranks, k.rankScale, th.accent);
    head(tr("カラー"), k.color, k.colorSub, k.colorArgb, colorBelow);
    graph(k.colors, k.colorScale, 0);

    o.text(k.foot, l, cy + rowH / 2, fit(o, k.foot, 14 * s, true, r - l), true, kText);
    cy += rowH;
    if (!k.recent.empty()) {
        o.fill(l, std::round(cy + gap / 2), r, std::round(cy + gap / 2) + 1, 0x24FFFFFF);
        cy += gap;
        float resultW = 68 * s;
        for (auto& m : k.recent) resultW = std::max(resultW, o.measure(m.label, 14 * s, true) + 14 * s);
        for (auto& m : k.recent) {
            const float mid = cy + rowH / 2;
            o.text(m.label, l, mid, 14 * s, true, toneColor(m, th));
            const float vw = o.text(m.value, l + resultW, mid, 14 * s, false, kText);
            const float room = r - (l + resultW + vw + 10 * s);
            o.text(m.sub, r, mid, fit(o, m.sub, 13 * s, false, room), false, kDim, Align::Right);
            cy += rowH;
        }
    }
    o.roundFrame(x, y, x + W, y + H, rad, kBorder);
}

}  // namespace p4im::win
