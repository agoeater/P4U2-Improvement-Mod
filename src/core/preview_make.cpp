#include "preview_make.hpp"

#include <algorithm>
#include <cstring>
#include <map>
#include <vector>

namespace p4im {

namespace {
using View = std::string_view;

constexpr const char* kCode[] = {"bc", "yo", "ce", "yu", "ka", "ku", "na", "mi", "ak", "ag", "el", "la", "ls", "yk", "ju", "nb", "no", "ri", "am", "ad", "nx", "mr"};  // ゲームのキャラ番号順
constexpr size_t kCharas = sizeof kCode / sizeof *kCode;
// メガネの色として差し替わる番号（ゲームが読み込んでいる表の値。天田は後ろの 8 個がコロマルの分）
const std::vector<uint8_t> kGlasses[kCharas] = {
    {45, 46, 47, 71}, {44, 45, 46, 67, 68}, {48, 49, 50, 51}, {43, 44, 45, 67, 68, 69, 70, 71, 72},
    {44, 45, 46, 47, 69, 70, 71, 72, 73, 74, 75}, {42, 43, 44, 45}, {45, 46, 47, 65, 66}, {44, 45, 46, 47, 69, 70},
    {48, 49, 50, 51, 52, 53, 75, 76}, {53, 54, 55, 56, 57, 58}, {46, 47, 82, 86}, {64, 65, 66, 67, 88, 89}, {64, 65, 66, 67, 88, 89},
    {69, 70, 71}, {74, 75, 76, 77, 78}, {75, 76, 77, 78, 79}, {75, 76, 77, 78, 79}, {61, 62, 63, 64, 85, 86},
    {53, 54, 55, 182, 183, 184, 185, 186, 187, 188, 189}, {43, 44, 45}, {39, 40, 41, 42, 67, 68, 69, 70}, {47, 48, 49}};
// シャドウタイプのとき 31 番の組から差し替わる番号（ゲームの表と同じ）
const std::vector<uint8_t> kShadow[kCharas] = {
    {40, 41, 42}, {39, 40, 41}, {44, 45, 46}, {38, 39, 40}, {41, 42, 67}, {34, 35, 36, 238, 239}, {40, 41, 42}, {39, 40, 41}, {44, 45, 71},
    {39, 40, 41}, {}, {43, 44, 45}, {}, {46, 47, 48}, {41, 42, 43}, {}, {}, {47, 48, 49}, {45, 46, 47}, {}, {}, {}};
struct Stage { int id; const char* name; };
constexpr Stage kStages[] = {
    {12, "riverbed"}, {13, "tartaros"}, {14, "town"}, {15, "foodcourt"}, {16, "astro"}, {17, "gate_3"}, {18, "corridor_2"},
    {20, "entrance"}, {21, "street"}, {22, "musicroom"}, {23, "corridor"}, {24, "classroom"}, {25, "gym"}, {26, "gate01"}, {27, "gate02"},
    {28, "boss01"}, {30, "boss02"}, {31, "street_2"}, {32, "boss_3_a"}, {33, "boss_3_b"}, {34, "gym_p4u2_b"}};

struct Bad {};  // 形が想定と違う
void check(bool ok) { if (!ok) throw Bad{}; }

uint32_t u32(View b, size_t at) {
    check(at + 4 <= b.size());
    uint32_t v;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}
View part(View b, size_t at, size_t n) {
    check(at <= b.size() && n <= b.size() - at);
    return b.substr(at, n);
}

// ひとまとめのファイル（FPAC）の中身: 名前 → 中身
std::map<std::string, View> fpac(View b) {
    check(b.substr(0, 4) == "FPAC");
    const size_t data = u32(b, 4), count = u32(b, 12), nameLen = u32(b, 20);
    check(count > 0 && count < 100000 && data > 0x20 && data <= b.size() && nameLen > 0 && nameLen < 256);
    const size_t entry = (data - 0x20) / count;
    check(entry >= nameLen + 12);
    std::map<std::string, View> out;
    for (size_t i = 0; i < count; ++i) {
        const size_t e = 0x20 + i * entry;
        View name = part(b, e, nameLen);
        name = name.substr(0, name.find('\0'));
        out[std::string(name)] = part(b, data + u32(b, e + nameLen + 4), u32(b, e + nameLen + 8));
    }
    return out;
}
View need(const std::map<std::string, View>& m, const std::string& name) {
    auto it = m.find(name);
    check(it != m.end());
    return it->second;
}

struct Pixels { size_t w = 0, h = 0, step = 1; std::string px; };

// 絵（HIP）。色番号の絵なら 1 ドット 1 バイト、そうでなければ BGRA。どちらも「値と、続く数」で縮めてある
Pixels hip(View x) {
    check(x.substr(0, 4) == View("HIP\0", 4));
    const size_t colors = u32(x, 12), extra = u32(x, 28);
    Pixels p;
    p.w = u32(x, 16);
    p.h = u32(x, 20);
    size_t o = 0x20;
    if (extra) { p.w = u32(x, o); p.h = u32(x, o + 4); o += extra; }
    p.step = colors ? 1 : 4;
    check(p.w > 0 && p.h > 0 && p.w <= 4096 && p.h <= 4096 && colors <= 256);
    o += colors * 4;
    const size_t want = p.w * p.h * p.step;
    p.px.reserve(want);
    for (; o + p.step < x.size() && p.px.size() < want; o += p.step + 1)
        for (int n = static_cast<uint8_t>(x[o + p.step]); n > 0 && p.px.size() < want; --n) p.px.append(x.substr(o, p.step));
    check(p.px.size() == want);
    return p;
}

void put16(std::string& s, size_t v) { s += static_cast<char>(v & 0xFF); s += static_cast<char>(v >> 8 & 0xFF); }
void put32(std::string& s, size_t v) { put16(s, v & 0xFFFF); put16(s, v >> 16); }

void indexImage(std::string& out, const Pixels& p) {
    check(p.step == 1);
    put16(out, p.w);
    put16(out, p.h);
    out += p.px;
}

void stageImage(std::string& out, int id, View x) {
    const Pixels p = hip(x);
    check(p.step == 4 && p.w > 8);
    auto solid = [&](size_t y) {
        for (size_t i = 0; i < p.w; ++i) if (p.px[(y * p.w + i) * 4 + 3]) return true;
        return false;
    };
    size_t top = 0, bottom = p.h;
    while (top < p.h && !solid(top)) ++top;
    while (bottom > top && !solid(bottom - 1)) --bottom;
    check(bottom > top + 8);
    top += 2;     // 外側の枠線は落とす
    bottom -= 2;
    const size_t left = 2, right = p.w - 2;
    put16(out, static_cast<size_t>(id));
    put16(out, right - left);
    put16(out, bottom - top);
    for (size_t y = top; y < bottom; ++y) out.append(p.px, (y * p.w + left) * 4, (right - left) * 4);
}
}  // namespace

std::optional<std::string> makePreview(View dotsFile, View stagesFile) {
    try {
        const auto dots = fpac(dotsFile);
        std::string out = "P4PV";
        out.reserve(16u << 20);
        put32(out, 1);
        put32(out, kCharas);
        put32(out, sizeof kStages / sizeof *kStages);
        for (size_t i = 0; i < kCharas; ++i) {
            const std::string c = kCode[i];
            const auto p = fpac(need(dots, "CHSLDot" + c + ".pac"));
            const auto act = fpac(need(p, "act.pac")), glasses = fpac(need(p, "megane.pac")), pal = fpac(need(p, "pal.pac"));
            const std::string& body = glasses.begin()->first;
            const Pixels plain = hip(need(act, body)), worn = hip(glasses.begin()->second);
            check(plain.w == worn.w && plain.h == worn.h);
            indexImage(out, plain);
            indexImage(out, worn);
            const auto persona = std::find_if(act.begin(), act.end(), [&](auto& a) { return a.first.compare(0, 4, body, 0, 4) != 0; });
            if (persona != act.end()) indexImage(out, hip(persona->second));
            else put32(out, 0);
            for (auto* t : {&kGlasses[i], &kShadow[i]}) {
                out += static_cast<char>(t->size());
                out.append(t->begin(), t->end());
            }
            for (const char* kind : {"_00.hpl", "_01.hpl"})
                for (int col = 0; col < 32; ++col) {
                    const View h = need(pal, c + static_cast<char>('0' + col / 10) + static_cast<char>('0' + col % 10) + kind);
                    check(h.substr(0, 4) == "HPAL" && h.size() == 0x420);
                    out += h.substr(0x20);
                }
        }
        const auto sel = fpac(need(fpac(stagesFile), "m_fullimg.pac"));
        for (auto& s : kStages) stageImage(out, s.id, need(sel, std::string("stg_") + s.name + ".hip"));
        return out;
    } catch (const Bad&) {
        return std::nullopt;
    }
}

}  // namespace p4im
