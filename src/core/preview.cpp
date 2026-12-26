#include "preview.hpp"

#include <algorithm>
#include <cstring>

namespace p4im {

namespace {
constexpr int kSets = 32, kSetBytes = 256 * 4;

struct Reader {
    const std::string& d;
    size_t at = 0;
    bool ok = true;
    bool need(size_t n) { return ok = ok && n <= d.size() - at; }
    template <typename T>
    T get() {
        T v{};
        if (need(sizeof v)) { std::memcpy(&v, d.data() + at, sizeof v); at += sizeof v; }
        return v;
    }
    size_t skip(size_t n) {
        const size_t r = at;
        if (need(n)) at += n;
        return r;
    }
    std::vector<uint8_t> list() {
        const size_t n = get<uint8_t>(), p = skip(n);
        return ok ? std::vector<uint8_t>(d.begin() + static_cast<std::ptrdiff_t>(p), d.begin() + static_cast<std::ptrdiff_t>(p + n)) : std::vector<uint8_t>{};
    }
};
}  // namespace

bool PreviewData::load(std::string bytes) {
    data_ = std::move(bytes);
    chara_.clear();
    stages_.clear();
    Reader r{data_};
    const auto magic = r.get<uint32_t>(), version = r.get<uint32_t>(), charas = r.get<uint32_t>(), stages = r.get<uint32_t>();
    bool good = r.ok && magic == 0x56503450 && version == 1 && charas <= 64 && stages <= 256;  // "P4PV"
    auto image = [&](size_t step) {
        Img i;
        i.w = r.get<uint16_t>();
        i.h = r.get<uint16_t>();
        i.at = r.skip(static_cast<size_t>(i.w) * i.h * step);
        good = good && i.w <= 2048 && i.h <= 2048;
        return i;
    };
    for (uint32_t k = 0; good && r.ok && k < charas; ++k) {
        Chara c;
        c.plain = image(1);
        c.glasses = image(1);
        c.persona = image(1);
        c.glassIdx = r.list();
        c.shadowIdx = r.list();
        c.pal = r.skip(static_cast<size_t>(2) * kSets * kSetBytes);
        if (r.ok && c.plain.w == c.glasses.w && c.plain.h == c.glasses.h) {  // メガネの有無で違うところの範囲
            int x0 = c.plain.w, x1 = -1, y0 = c.plain.h, y1 = -1;
            for (int y = 0; y < c.plain.h; ++y)
                for (int x = 0; x < c.plain.w; ++x) {
                    const size_t o = static_cast<size_t>(y) * c.plain.w + x;
                    const uint8_t g = static_cast<uint8_t>(data_[c.glasses.at + o]);
                    if (data_[c.plain.at + o] == data_[c.glasses.at + o] || g >= 128) continue;  // 128 以上はコロマルの分
                    x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
                }
            if (x1 >= 0) { c.faceX = (x0 + x1) / 2; c.faceY = (y0 + y1) / 2; }
        }
        chara_.push_back(std::move(c));
    }
    for (uint32_t k = 0; good && r.ok && k < stages; ++k) {
        const int id = r.get<uint16_t>();
        stages_[id] = image(4);
    }
    if (good && r.ok && r.at == data_.size()) return true;
    chara_.clear();
    stages_.clear();
    data_.clear();
    return false;
}

uint32_t PreviewData::color(const Chara& c, int kind, int set, int index) const {
    uint32_t v;
    std::memcpy(&v, data_.data() + c.pal + static_cast<size_t>(kind * kSets + set) * kSetBytes + static_cast<size_t>(index) * 4, 4);
    return v | 0xFF000000;
}

PreviewImage PreviewData::paint(const Img& i, const std::array<uint32_t, 256>& pal) const {
    PreviewImage out;
    if (!i.w || !i.h) return out;
    out.w = i.w;
    out.h = i.h;
    out.px.resize(static_cast<size_t>(i.w) * i.h);
    const auto* src = reinterpret_cast<const uint8_t*>(data_.data() + i.at);
    for (size_t k = 0; k < out.px.size(); ++k) out.px[k] = src[k] ? pal[src[k]] : 0;
    return out;
}

PreviewImage PreviewData::body(int chara, int col, int glasses, bool shadow, const Tint& tint) const {
    if (chara < 0 || chara >= static_cast<int>(chara_.size()) || col < 0 || col >= kSets || glasses >= kSets) return {};
    const Chara& c = chara_[static_cast<size_t>(chara)];
    std::array<uint32_t, 256> pal;
    for (int i = 0; i < 256; ++i) pal[static_cast<size_t>(i)] = color(c, 0, col, i);
    if (tint) tint(chara, col, false, pal);
    if (glasses >= 0 && (glasses != col || !tint)) for (int i : c.glassIdx) pal[static_cast<size_t>(i)] = color(c, 0, glasses, i);
    if (shadow) for (int i : c.shadowIdx) pal[static_cast<size_t>(i)] = color(c, 0, 31, i);
    for (auto& p : pal) p |= 0xFF000000;
    return paint(glasses >= 0 ? c.glasses : c.plain, pal);
}

PreviewImage PreviewData::persona(int chara, int col, const Tint& tint) const {
    if (chara < 0 || chara >= static_cast<int>(chara_.size()) || col < 0 || col >= kSets) return {};
    const Chara& c = chara_[static_cast<size_t>(chara)];
    std::array<uint32_t, 256> pal;
    for (int i = 0; i < 256; ++i) pal[static_cast<size_t>(i)] = color(c, 1, col, i);
    if (tint) tint(chara, col, true, pal);
    for (auto& p : pal) p |= 0xFF000000;
    return paint(c.persona, pal);
}

bool PreviewData::palette(int chara, int col, bool persona, std::array<uint32_t, 256>& out) const {
    if (chara < 0 || chara >= static_cast<int>(chara_.size()) || col < 0 || col >= kSets) return false;
    for (int i = 0; i < 256; ++i) out[static_cast<size_t>(i)] = color(chara_[static_cast<size_t>(chara)], persona ? 1 : 0, col, i);
    out[0] &= 0xFFFFFF;  // 0 番は透明
    return true;
}

bool PreviewData::face(int chara, int* x, int* y) const {
    if (chara < 0 || chara >= static_cast<int>(chara_.size()) || chara_[static_cast<size_t>(chara)].faceX < 0) return false;
    *x = chara_[static_cast<size_t>(chara)].faceX;
    *y = chara_[static_cast<size_t>(chara)].faceY;
    return true;
}

PreviewImage PreviewData::stage(int id) const {
    PreviewImage out;
    auto it = stages_.find(id);
    if (it == stages_.end() || !it->second.w || !it->second.h) return out;
    out.w = it->second.w;
    out.h = it->second.h;
    out.px.resize(static_cast<size_t>(out.w) * out.h);
    std::memcpy(out.px.data(), data_.data() + it->second.at, out.px.size() * 4);
    for (auto& p : out.px) p |= 0xFF000000;
    return out;
}

}  // namespace p4im
