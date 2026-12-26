#include "color_edit.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace p4im {

static int luma(uint32_t c) { return static_cast<int>(((c >> 16) & 255) * 299 + ((c >> 8) & 255) * 587 + (c & 255) * 114) / 1000; }

static bool unused(uint32_t c) { return (c & 0xFFFFFF) == 0xFF00FF; }  // ゲームは、使っていない番号をこの色で埋めている

std::vector<ColorPart> colorParts(const PaletteColors& p) {
    std::vector<ColorPart> out;
    int first = -1;
    auto close = [&](int end) {
        if (first >= 0) {
            bool used = false;
            for (int i = first; i < end; ++i) used = used || (p[static_cast<size_t>(i)] & 0xF8F8F8) != 0;
            // だんだん明るくなる並び（使われていない灰色の目盛り）は、部分に数えない
            const bool rising = end - first >= 8 && luma(p[static_cast<size_t>(end - 1)]) > luma(p[static_cast<size_t>(first)]) + 6;
            if (used && !rising) out.push_back({first, end - first});
        }
        first = -1;
    };
    for (int i = 1; i < 256; ++i) {
        const uint32_t c = p[static_cast<size_t>(i)];
        if (unused(c)) { close(i); continue; }
        if (first >= 0 && (luma(c) > luma(p[static_cast<size_t>(i - 1)]) + 6 || i - first >= 16)) close(i);  // 明るくなったら次の部分
        if (first < 0) first = i;
    }
    close(256);
    return out;
}

uint32_t tuneColor(uint32_t argb, const ColorTune& t) {
    if (t.zero() || unused(argb)) return argb;
    const double r = ((argb >> 16) & 255) / 255.0, g = ((argb >> 8) & 255) / 255.0, b = (argb & 255) / 255.0;
    const double mx = std::max({r, g, b}), mn = std::min({r, g, b}), d = mx - mn;
    double h = 0, s = mx > 0 ? d / mx : 0, v = mx;
    if (d > 0) h = mx == r ? std::fmod((g - b) / d + 6, 6.0) : mx == g ? (b - r) / d + 2 : (r - g) / d + 4;
    h = std::fmod(h + t.hue / 60.0 + 12, 6.0);
    s = t.sat >= 0 ? s + (1 - s) * t.sat / 100.0 : s * (1 + t.sat / 100.0);
    v = t.val >= 0 ? v + (1 - v) * t.val / 100.0 : v * (1 + t.val / 100.0);
    const double c = v * s, x = c * (1 - std::fabs(std::fmod(h, 2.0) - 1)), m = v - c;
    double q[3] = {0, 0, 0};
    const int k = static_cast<int>(h) % 6;
    static constexpr int kMain[6] = {0, 1, 1, 2, 2, 0}, kSub[6] = {1, 0, 2, 1, 0, 2};
    q[kMain[k]] = c;
    q[kSub[k]] = x;
    auto u = [&](double a) { return static_cast<uint32_t>(std::lround(std::clamp(a + m, 0.0, 1.0) * 255)); };
    return (argb & 0xFF000000u) | (u(q[0]) << 16) | (u(q[1]) << 8) | u(q[2]);
}

ColorTune ColorEdit::get(const ColorPart& p) const {
    if (p.count == 0) return whole;
    for (auto& e : parts) if (e.at == p) return e.tune;
    return {};
}

void ColorEdit::set(const ColorPart& p, const ColorTune& t) {
    if (p.count == 0) { whole = t; return; }
    parts.erase(std::remove_if(parts.begin(), parts.end(), [&](const Part& e) { return e.at == p; }), parts.end());
    if (t.zero()) return;
    parts.push_back({p, t});
    std::stable_sort(parts.begin(), parts.end(), [](const Part& a, const Part& b) { return a.at.count > b.at.count; });  // 1 色だけの調整が、部分の調整より優先
}

ColorTune ColorEdit::shown(const ColorPart& p) const {
    if (p.count != 1) return get(p);
    for (auto e = parts.rbegin(); e != parts.rend(); ++e) if (p.first >= e->at.first && p.first < e->at.first + e->at.count) return e->tune;
    return whole;
}

bool ColorEdit::touches(int i) const {
    return std::any_of(parts.begin(), parts.end(), [&](const Part& e) { return i >= e.at.first && i < e.at.first + e.at.count; });
}

PaletteColors ColorEdit::apply(const PaletteColors& src) const {
    PaletteColors out = src;
    for (size_t i = 1; i < out.size(); ++i) out[i] = tuneColor(src[i], whole);
    for (auto& e : parts)
        for (int i = std::max(1, e.at.first); i < e.at.first + e.at.count && i < 256; ++i)
            out[static_cast<size_t>(i)] = tuneColor(src[static_cast<size_t>(i)], e.tune);
    return out;
}

std::string ColorEdit::text() const {
    std::string s;
    char b[64];
    auto add = [&](const char* at, const ColorTune& t) {
        std::snprintf(b, sizeof b, "%s%s:%d:%d:%d", s.empty() ? "" : " ", at, t.hue, t.sat, t.val);
        s += b;
    };
    if (!whole.zero()) add("all", whole);
    for (auto& e : parts) {
        char at[24];
        std::snprintf(at, sizeof at, "%d-%d", e.at.first, e.at.first + e.at.count - 1);
        add(at, e.tune);
    }
    return s;
}

std::optional<ColorEdit> ColorEdit::parse(const std::string& s) {
    ColorEdit e;
    std::istringstream in(s);
    std::string w;
    while (in >> w) {
        ColorTune t;
        int a = 0, b = 0, n = 0;
        ColorPart at;
        if (std::sscanf(w.c_str(), "all:%d:%d:%d%n", &t.hue, &t.sat, &t.val, &n) == 3 && n == static_cast<int>(w.size())) {
        } else if (std::sscanf(w.c_str(), "%d-%d:%d:%d:%d%n", &a, &b, &t.hue, &t.sat, &t.val, &n) == 5 && n == static_cast<int>(w.size()) && a >= 1 && b >= a && b <= 255) {
            at = {a, b - a + 1};
        } else {
            return std::nullopt;
        }
        t.hue = std::clamp(t.hue, -180, 180);
        t.sat = std::clamp(t.sat, -100, 100);
        t.val = std::clamp(t.val, -100, 100);
        e.set(at, t);
    }
    return e;
}

std::string ColorBook::key(int chara, int color, bool persona) {
    return std::to_string(chara) + "." + std::to_string(color) + (persona ? ".persona" : ".body");
}

void ColorBook::load(const std::string& iniText) {
    edits_.clear();
    files_.clear();
    const Ini ini = Ini::parse(iniText);
    for (int ch = 0; ch < 64; ++ch)
        for (int co = 0; co < 64; ++co)
            for (bool pe : {false, true}) {
                const std::string base = key(ch, co, pe), file = ini.get("files", base);
                if (!file.empty()) files_[base] = file;
                for (auto& k : {base, base + "@file"}) {
                    const std::string v = ini.get("colors", k);
                    if (v.empty()) continue;
                    if (auto e = ColorEdit::parse(v)) edits_[k] = *e;
                }
            }
}

std::string ColorBook::save(std::string text) const {
    const Ini now = Ini::parse(text);
    for (auto& [k, e] : edits_)
        if (now.get("colors", k) != e.text()) text = Ini::setValue(text, "colors", k, e.text());
    for (auto& [k, f] : files_)
        if (now.get("files", k) != f) text = Ini::setValue(text, "files", k, f);
    return text;
}

const std::string& ColorBook::file(const std::string& k) const {
    static const std::string none;
    auto it = files_.find(k);
    return it != files_.end() ? it->second : none;
}

void ColorBook::setFile(const std::string& k, const std::string& id) {
    if (file(k) == id) return;
    files_[k] = id;
    if (edits_.count(k + "@file")) edits_[k + "@file"] = {};  // 前のファイルに合わせた調整は引き継がない
}

const ColorEdit& ColorBook::get(const std::string& k) const {
    static const ColorEdit none;
    auto it = edits_.find(k);
    return it != edits_.end() ? it->second : none;
}

ColorConfig ColorConfig::fromIni(const Ini& ini, std::vector<std::string>* w) {
    ColorConfig c;
    auto addr = [&](const char* key, AddrExpr& out) {
        const std::string s = ini.get("color", key);
        if (s.empty()) return;
        out = AddrExpr::parse(s);
        if (!out.valid && w) w->push_back(trf("[{0}] {1} のアドレス式が読めません", "color", key));
    };
    addr("textures", c.textures);
    addr("banks", c.banks);
    c.use = ini.getBool("color", "use", true);
    c.online = ini.getBool("color", "online", true);
    return c;
}

}  // namespace p4im
