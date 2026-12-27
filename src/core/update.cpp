#include "update.hpp"

#include <cstdlib>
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

std::optional<UpdateInfo> pickUpdate(std::string_view json, const std::string& current, bool* ok) {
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
    }
    return best;
}

std::string updatePageUrl(const std::string& version) {
    const auto v = parseVersion(version);
    return v && v->final ? std::string(kUpdatePage) + "/tag/v" + versionText(*v) : kUpdatePage;
}

}  // namespace p4im
