#include "update.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace p4im {

std::optional<ModVersion> parseVersion(std::string_view s) {
    if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.remove_prefix(1);
    auto number = [&]() -> int {
        size_t n = 0;
        int v = 0;
        while (n < s.size() && n < 5 && s[n] >= '0' && s[n] <= '9') v = v * 10 + (s[n++] - '0');
        if (n == 0 || n > 4) return -1;
        s.remove_prefix(n);
        return v;
    };
    ModVersion r;
    if ((r.major = number()) < 0) return std::nullopt;
    if (!s.empty() && s[0] == '.') {
        s.remove_prefix(1);
        if ((r.minor = number()) < 0) return std::nullopt;
    }
    if (s.empty()) return r;
    if (s[0] != '-' || s.size() < 2) return std::nullopt;
    r.final = false;
    return r;
}

bool newerThan(const ModVersion& a, const ModVersion& b) {
    if (a.major != b.major) return a.major > b.major;
    if (a.minor != b.minor) return a.minor > b.minor;
    return a.final && !b.final;
}

// ---------------------------------------------------------------- JSON（要るところだけ）

namespace {
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool flag = false;
    double number = 0;
    std::string text;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> fields;
    const Json* get(std::string_view key) const {
        for (auto& f : fields) if (f.first == key) return &f.second;
        return nullptr;
    }
    std::string str(std::string_view key) const {
        const Json* j = get(key);
        return j && j->type == Type::String ? j->text : std::string();
    }
};

class JsonReader {
public:
    explicit JsonReader(std::string_view s) : s_(s) {}
    bool read(Json& out) { return value(out, 0) && (space(), at_ == s_.size()); }

private:
    void space() { while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\n' || s_[at_] == '\r' || s_[at_] == '\t')) ++at_; }
    bool take(char c) { space(); if (at_ < s_.size() && s_[at_] == c) { ++at_; return true; } return false; }
    bool word(std::string_view w) { if (s_.substr(at_, w.size()) != w) return false; at_ += w.size(); return true; }
    bool hex4(unsigned& v) {
        if (at_ + 4 > s_.size()) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s_[at_++];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return false;
            v = v << 4 | static_cast<unsigned>(d);
        }
        return true;
    }
    bool string(std::string& out) {
        if (!take('"')) return false;
        while (at_ < s_.size()) {
            const char c = s_[at_++];
            if (c == '"') return true;
            if (c != '\\') { out += c; continue; }
            if (at_ >= s_.size()) return false;
            const char e = s_[at_++];
            unsigned u = 0;
            switch (e) {
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'b': case 'f': break;
                case 'u':  // 使うのは英数字の欄だけなので、それ以外の文字は ? にする
                    if (!hex4(u)) return false;
                    out += u < 0x80 ? static_cast<char>(u) : '?';
                    break;
                default: out += e;
            }
        }
        return false;
    }
    bool value(Json& out, int depth) {
        if (depth > 32) return false;
        space();
        if (at_ >= s_.size()) return false;
        const char c = s_[at_];
        if (c == '"') { out.type = Json::Type::String; return string(out.text); }
        if (c == '[') {
            out.type = Json::Type::Array;
            ++at_;
            if (take(']')) return true;
            do { out.items.emplace_back(); if (!value(out.items.back(), depth + 1)) return false; } while (take(','));
            return take(']');
        }
        if (c == '{') {
            out.type = Json::Type::Object;
            ++at_;
            if (take('}')) return true;
            do {
                std::string key;
                if (!string(key) || !take(':')) return false;
                out.fields.emplace_back(std::move(key), Json{});
                if (!value(out.fields.back().second, depth + 1)) return false;
            } while (take(','));
            return take('}');
        }
        if (word("true")) { out.type = Json::Type::Bool; out.flag = true; return true; }
        if (word("false")) { out.type = Json::Type::Bool; return true; }
        if (word("null")) return true;
        const size_t from = at_;
        while (at_ < s_.size() && std::strchr("+-.eE0123456789", s_[at_]) && s_[at_]) ++at_;
        if (at_ == from || at_ - from > 40) return false;
        out.type = Json::Type::Number;
        out.number = std::atof(std::string(s_.substr(from, at_ - from)).c_str());
        return true;
    }
    std::string_view s_;
    size_t at_ = 0;
};

std::string versionText(const ModVersion& v) { return std::to_string(v.major) + (v.minor ? "." + std::to_string(v.minor) : ""); }
}  // namespace

std::optional<UpdateInfo> pickUpdate(std::string_view json, const std::string& current, bool* ok, std::string_view files) {
    Json root;
    const auto now = parseVersion(current);
    *ok = now && JsonReader(json).read(root) && root.type == Json::Type::Array;
    if (!*ok) return std::nullopt;
    std::optional<UpdateInfo> best;
    ModVersion bestV = *now;
    for (auto& r : root.items) {
        const auto v = parseVersion(r.str("tag_name"));
        const Json* draft = r.get("draft");
        if (!v || !v->final || (draft && draft->flag) || !newerThan(*v, bestV)) continue;
        bestV = *v;
        best.emplace();
        best->version = versionText(*v);
        const Json* assets = r.get("assets");
        if (!assets) continue;
        for (auto& a : assets->items) {
            const std::string url = a.str("browser_download_url"), digest = a.str("digest");
            const Json* size = a.get("size");
            // 中身を確かめられるもの（SHA-256 が付いているもの）だけを使う
            if (a.str("name") != "d3d9.dll" || url.compare(0, files.size(), files) != 0 || digest.size() != 71 || digest.compare(0, 7, "sha256:") != 0) continue;
            if (!size || size->number < 1024 || size->number > static_cast<double>(kUpdateMaxDll)) continue;
            best->url = url;
            best->sha256 = digest.substr(7);
            for (char& c : best->sha256) if (c >= 'A' && c <= 'F') c = static_cast<char>(c + 32);
            best->size = static_cast<int64_t>(size->number);
        }
    }
    return best;
}

std::string updatePageUrl(const std::string& version) {
    const auto v = parseVersion(version);
    return v && v->final ? std::string(kUpdatePage) + "/tag/v" + versionText(*v) : kUpdatePage;
}

// ---------------------------------------------------------------- 中身の確かめ

std::string sha256Hex(std::string_view in) {
    static constexpr uint32_t K[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::array<uint32_t, 8> h = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    auto rot = [](uint32_t x, int n) { return x >> n | x << (32 - n); };
    auto block = [&](const uint8_t* p) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) w[i] = static_cast<uint32_t>(p[i * 4]) << 24 | static_cast<uint32_t>(p[i * 4 + 1]) << 16 | static_cast<uint32_t>(p[i * 4 + 2]) << 8 | p[i * 4 + 3];
        for (int i = 16; i < 64; ++i)
            w[i] = w[i - 16] + (rot(w[i - 15], 7) ^ rot(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (rot(w[i - 2], 17) ^ rot(w[i - 2], 19) ^ w[i - 2] >> 10);
        auto v = h;
        for (int i = 0; i < 64; ++i) {
            const uint32_t t1 = v[7] + (rot(v[4], 6) ^ rot(v[4], 11) ^ rot(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
            const uint32_t t2 = (rot(v[0], 2) ^ rot(v[0], 13) ^ rot(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            v = {t1 + t2, v[0], v[1], v[2], v[3] + t1, v[4], v[5], v[6]};
        }
        for (size_t i = 0; i < 8; ++i) h[i] += v[i];
    };
    const auto* p = reinterpret_cast<const uint8_t*>(in.data());
    size_t left = in.size();
    for (; left >= 64; left -= 64, p += 64) block(p);
    uint8_t tail[128] = {};
    if (left) std::memcpy(tail, p, left);
    tail[left] = 0x80;
    const size_t n = left < 56 ? 64 : 128;
    const uint64_t bits = static_cast<uint64_t>(in.size()) * 8;
    for (size_t i = 0; i < 8; ++i) tail[n - 1 - i] = static_cast<uint8_t>(bits >> (8 * i));
    block(tail);
    if (n == 128) block(tail + 64);
    std::string out;
    for (uint32_t x : h) for (int i = 28; i >= 0; i -= 4) out += "0123456789abcdef"[x >> i & 15];
    return out;
}

std::string modDllVersion(std::string_view d) {
    auto u16 = [&](size_t at) { uint16_t v = 0; if (at + 2 <= d.size()) std::memcpy(&v, d.data() + at, 2); return v; };
    uint32_t pe = 0;
    if (d.size() < 0x400 || d.compare(0, 2, "MZ") != 0) return "";
    std::memcpy(&pe, d.data() + 0x3C, 4);
    if (pe > d.size() - 0x100 || d.compare(pe, 4, std::string_view("PE\0\0", 4)) != 0 || u16(pe + 4) != 0x8664 || !(u16(pe + 22) & 0x2000)) return "";
    auto wide = [](std::string_view s) { std::string w; for (char c : s) { w += c; w += '\0'; } return w + std::string(2, '\0'); };
    auto field = [&](std::string_view name) {  // 版の情報の中の「名前・0・（そろえるための 0）・値・0」
        const std::string key = wide(name);
        size_t at = d.find(key);
        if (at == std::string_view::npos) return std::string();
        at += key.size();
        for (int i = 0; i < 2 && u16(at) == 0; ++i) at += 2;
        std::string v;
        for (uint16_t c; v.size() < 64 && (c = u16(at)) != 0 && c < 0x80; at += 2) v += static_cast<char>(c);
        return v;
    };
    return field("ProductName") == "P4U2 Improvement Mod" ? field("FileVersion") : std::string();
}

}  // namespace p4im
