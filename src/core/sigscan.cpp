#include "sigscan.hpp"

#include <cstring>

#include "config.hpp"

namespace p4im {

std::optional<Pattern> Pattern::parse(std::string_view text) {
    Pattern p;
    for (auto& tok : splitList(text, ' ')) {
        if (tok == "?" || tok == "??") { p.bytes.push_back(-1); continue; }
        if (tok.size() != 2) return std::nullopt;
        auto v = parseInt("0x" + tok);
        if (!v || *v < 0 || *v > 255) return std::nullopt;
        p.bytes.push_back(static_cast<int16_t>(*v));
    }
    if (p.bytes.empty()) return std::nullopt;
    // 先頭がワイルドカードだけのパターンは誤検出が多いので拒否
    bool anyFixed = false;
    for (auto b : p.bytes) anyFixed |= (b >= 0);
    if (!anyFixed) return std::nullopt;
    return p;
}

std::optional<size_t> findPattern(const uint8_t* data, size_t size, const Pattern& p, size_t start) {
    const size_t n = p.bytes.size();
    if (n == 0 || size < n) return std::nullopt;
    for (size_t i = start; i + n <= size; ++i) {
        bool ok = true;
        for (size_t j = 0; j < n; ++j) {
            int16_t b = p.bytes[j];
            if (b >= 0 && data[i + j] != static_cast<uint8_t>(b)) { ok = false; break; }
        }
        if (ok) return i;
    }
    return std::nullopt;
}

size_t countPattern(const uint8_t* data, size_t size, const Pattern& p) {
    size_t count = 0, pos = 0;
    while (auto hit = findPattern(data, size, p, pos)) { ++count; pos = *hit + 1; }
    return count;
}

std::optional<uint64_t> ripRelative(const uint8_t* data, size_t size, size_t instrOffset,
                                    uint64_t instrAddr, size_t dispOffset, size_t instrLen) {
    if (instrOffset + dispOffset + 4 > size || dispOffset + 4 > instrLen) return std::nullopt;
    int32_t disp;
    std::memcpy(&disp, data + instrOffset + dispOffset, 4);
    return instrAddr + instrLen + static_cast<int64_t>(disp);
}

}  // namespace p4im
