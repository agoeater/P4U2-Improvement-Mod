#include "config.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>

namespace p4im {

std::string trim(std::string_view s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return std::string(s.substr(b, e - b));
}

std::string lower(std::string_view s) {
    std::string r(s);
    for (auto& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

std::optional<int64_t> parseInt(std::string_view sv) {
    std::string s = trim(sv);
    if (s.empty()) return std::nullopt;
    bool neg = false;
    size_t i = 0;
    if (s[0] == '-' || s[0] == '+') { neg = s[0] == '-'; i = 1; }
    int base = 10;
    if (s.size() > i + 1 && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X')) { base = 16; i += 2; }
    if (i >= s.size()) return std::nullopt;
    uint64_t v = 0;
    for (; i < s.size(); ++i) {
        char c = s[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (base == 16 && c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (base == 16 && c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else if (c == '_' || c == '\'') continue;
        else return std::nullopt;
        if (d >= base) return std::nullopt;
        v = v * static_cast<uint64_t>(base) + static_cast<uint64_t>(d);
    }
    int64_t r = static_cast<int64_t>(v);
    return neg ? -r : r;
}

std::optional<double> parseDouble(std::string_view sv) {
    std::string s = trim(sv);
    if (s.empty()) return std::nullopt;
    if (auto i = parseInt(s); i && s.find('.') == std::string::npos &&
                               s.find('e') == std::string::npos) return static_cast<double>(*i);
    char* end = nullptr;
    double d = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || *end != '\0') return std::nullopt;
    return d;
}

std::vector<std::string> splitList(std::string_view s, char sep) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { auto t = trim(cur); if (!t.empty()) out.push_back(t); cur.clear(); }
        else cur.push_back(c);
    }
    auto t = trim(cur);
    if (!t.empty()) out.push_back(t);
    return out;
}

static std::string stripComment(const std::string& line) {
    // 値の中の ';' '#' もコメント扱い（このmodの設定値には使わない）
    size_t p = line.find_first_of(";#");
    return p == std::string::npos ? line : line.substr(0, p);
}

Ini Ini::parse(std::string_view text) {
    Ini ini;
    std::string section;
    std::istringstream in{std::string(text)};
    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (first) {  // UTF-8 BOM
            first = false;
            if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF)
                line = line.substr(3);
        }
        std::string l = trim(stripComment(line));
        if (l.empty()) continue;
        if (l.front() == '[' && l.back() == ']') { section = lower(trim(l.substr(1, l.size() - 2))); continue; }
        size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        std::string key = lower(trim(l.substr(0, eq)));
        std::string val = trim(l.substr(eq + 1));
        if (val.size() >= 2 && val.front() == '"' && val.back() == '"') val = val.substr(1, val.size() - 2);
        ini.data_[section][key] = val;
    }
    return ini;
}

void Ini::overlay(const Ini& top) {
    for (auto& [s, kv] : top.data_)
        for (auto& [k, v] : kv) if (!v.empty()) data_[s][k] = v;
}

bool Ini::has(const std::string& s, const std::string& k) const {
    auto it = data_.find(lower(s));
    return it != data_.end() && it->second.count(lower(k)) && !it->second.at(lower(k)).empty();
}

std::string Ini::get(const std::string& s, const std::string& k, const std::string& def) const {
    auto it = data_.find(lower(s));
    if (it == data_.end()) return def;
    auto jt = it->second.find(lower(k));
    if (jt == it->second.end() || jt->second.empty()) return def;
    return jt->second;
}

int64_t Ini::getInt(const std::string& s, const std::string& k, int64_t def) const {
    auto v = parseInt(get(s, k));
    return v ? *v : def;
}

double Ini::getDouble(const std::string& s, const std::string& k, double def) const {
    auto v = parseDouble(get(s, k));
    return v ? *v : def;
}

bool Ini::getBool(const std::string& s, const std::string& k, bool def) const {
    std::string v = lower(get(s, k));
    if (v == "1" || v == "true" || v == "yes" || v == "on") return true;
    if (v == "0" || v == "false" || v == "no" || v == "off") return false;
    return def;
}

std::vector<int64_t> Ini::getIntList(const std::string& s, const std::string& k) const {
    std::vector<int64_t> out;
    for (auto& item : splitList(get(s, k))) {
        if (auto v = parseInt(item)) out.push_back(*v);
    }
    return out;
}

std::string Ini::setValue(std::string_view text, const std::string& section,
                          const std::string& key, const std::string& value) {
    std::istringstream in{std::string(text)};
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    const std::string ws = lower(section), wk = lower(key);
    std::string cur;
    int sectionEnd = -1;  // 該当セクションの最後の行
    bool inTarget = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        std::string l = trim(stripComment(lines[i]));
        if (!l.empty() && l.front() == '[' && l.back() == ']') {
            cur = lower(trim(l.substr(1, l.size() - 2)));
            inTarget = (cur == ws);
            if (inTarget) sectionEnd = static_cast<int>(i);
            continue;
        }
        if (!inTarget) continue;
        if (!trim(lines[i]).empty()) sectionEnd = static_cast<int>(i);
        size_t eq = l.find('=');
        if (eq != std::string::npos && lower(trim(l.substr(0, eq))) == wk) {
            // 行末のコメントは残す
            std::string orig = lines[i];
            size_t c = orig.find_first_of(";#");
            std::string comment = c == std::string::npos ? "" : "  " + orig.substr(c);
            size_t keyStart = orig.find_first_not_of(" \t");
            std::string indent = orig.substr(0, keyStart == std::string::npos ? 0 : keyStart);
            lines[i] = indent + trim(l.substr(0, eq)) + " = " + value + comment;
            std::string out;
            for (auto& x : lines) out += x + "\n";
            return out;
        }
    }
    if (sectionEnd < 0) {
        lines.push_back("");
        lines.push_back("[" + section + "]");
        lines.push_back(key + " = " + value);
    } else {
        lines.insert(lines.begin() + sectionEnd + 1, key + " = " + value);
    }
    std::string out;
    for (auto& x : lines) out += x + "\n";
    return out;
}

AddrExpr AddrExpr::parse(std::string_view sv) {
    AddrExpr e;
    auto parts = splitList(sv, ',');
    if (parts.empty()) return e;
    std::string head = parts[0];
    size_t plus = head.rfind('+');
    if (plus != std::string::npos) {
        std::string mod = lower(trim(head.substr(0, plus)));
        auto off = parseInt(head.substr(plus + 1));
        if (mod.empty() || !off) return e;
        e.module = mod;
        e.base = *off;
    } else {
        auto abs = parseInt(head);
        if (!abs) return e;
        e.base = *abs;
    }
    for (size_t i = 1; i < parts.size(); ++i) {
        auto off = parseInt(parts[i]);
        if (!off) return AddrExpr{};
        e.offsets.push_back(*off);
    }
    e.valid = true;
    return e;
}

std::string AddrExpr::str() const {
    if (!valid) return "(invalid)";
    std::ostringstream o;
    if (!module.empty()) o << module << "+";
    o << "0x" << std::hex << std::uppercase << base;
    for (auto off : offsets) o << ", 0x" << off;
    return o.str();
}

bool IMemory::readBulk(uint64_t addr, void* out, size_t n) const {
    auto* p = static_cast<uint8_t*>(out);
    while (n > 0) {
        size_t k = 4096 - static_cast<size_t>(addr & 4095);
        if (k > n) k = n;
        if (!read(addr, p, k)) return false;
        addr += k; p += k; n -= k;
    }
    return true;
}

std::optional<uint64_t> resolve(const AddrExpr& e, const IMemory& mem) {
    if (!e.valid) return std::nullopt;
    uint64_t addr = 0;
    if (!e.module.empty()) {
        uint64_t mb = mem.moduleBase(e.module);
        if (mb == 0) return std::nullopt;
        addr = mb + static_cast<uint64_t>(e.base);
    } else {
        addr = static_cast<uint64_t>(e.base);
    }
    for (int64_t off : e.offsets) {
        uint64_t p = 0;
        if (mem.pointerSize() == 8) {
            auto v = readAs<uint64_t>(mem, addr);
            if (!v) return std::nullopt;
            p = *v;
        } else {
            auto v = readAs<uint32_t>(mem, addr);
            if (!v) return std::nullopt;
            p = *v;
        }
        if (p == 0) return std::nullopt;  // ヌルポインタ＝まだ対戦が始まっていない等
        addr = p + static_cast<uint64_t>(off);
    }
    return addr;
}

std::optional<ValueType> parseValueType(std::string_view s) {
    std::string t = lower(trim(s));
    if (t == "i8") return ValueType::I8;
    if (t == "u8" || t == "byte" || t == "bool") return ValueType::U8;
    if (t == "i16") return ValueType::I16;
    if (t == "u16") return ValueType::U16;
    if (t == "i32" || t == "int") return ValueType::I32;
    if (t == "u32") return ValueType::U32;
    if (t == "i64") return ValueType::I64;
    if (t == "u64" || t == "ptr") return ValueType::U64;
    if (t == "f32" || t == "float") return ValueType::F32;
    if (t == "f64" || t == "double") return ValueType::F64;
    return std::nullopt;
}

size_t valueTypeSize(ValueType t) {
    switch (t) {
        case ValueType::I8: case ValueType::U8: return 1;
        case ValueType::I16: case ValueType::U16: return 2;
        case ValueType::I32: case ValueType::U32: case ValueType::F32: return 4;
        case ValueType::I64: case ValueType::U64: case ValueType::F64: return 8;
    }
    return 4;
}

std::optional<double> readValue(const IMemory& mem, uint64_t addr, ValueType t) {
    switch (t) {
        case ValueType::I8: if (auto v = readAs<int8_t>(mem, addr)) return *v; break;
        case ValueType::U8: if (auto v = readAs<uint8_t>(mem, addr)) return *v; break;
        case ValueType::I16: if (auto v = readAs<int16_t>(mem, addr)) return *v; break;
        case ValueType::U16: if (auto v = readAs<uint16_t>(mem, addr)) return *v; break;
        case ValueType::I32: if (auto v = readAs<int32_t>(mem, addr)) return *v; break;
        case ValueType::U32: if (auto v = readAs<uint32_t>(mem, addr)) return *v; break;
        case ValueType::I64: if (auto v = readAs<int64_t>(mem, addr)) return static_cast<double>(*v); break;
        case ValueType::U64: if (auto v = readAs<uint64_t>(mem, addr)) return static_cast<double>(*v); break;
        case ValueType::F32: if (auto v = readAs<float>(mem, addr)) return *v; break;
        case ValueType::F64: if (auto v = readAs<double>(mem, addr)) return *v; break;
    }
    return std::nullopt;
}

}  // namespace p4im
