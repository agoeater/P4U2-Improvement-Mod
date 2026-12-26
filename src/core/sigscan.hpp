// バイト列のパターン検索（"48 8B 05 ?? ?? ?? ??" の形）。
// P4U2 の Steam 版は Denuvo で守られているため、exe のコード部分が読めない／形が変わる可能性があります。
// そのため、このmodはパターン検索を「補助」とし、基本は settings.ini のアドレス式を使います。
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace p4im {

struct Pattern {
    std::vector<int16_t> bytes;  // -1 = ワイルドカード
    static std::optional<Pattern> parse(std::string_view text);
};

std::optional<size_t> findPattern(const uint8_t* data, size_t size, const Pattern& p, size_t start = 0);
size_t countPattern(const uint8_t* data, size_t size, const Pattern& p);

// x64 の RIP 相対アドレス（例: mov rax,[rip+disp32]）を解決する。
// instrAddr = 命令の先頭, dispOffset = 命令内の disp32 の位置, instrLen = 命令の長さ
std::optional<uint64_t> ripRelative(const uint8_t* data, size_t size, size_t instrOffset,
                                    uint64_t instrAddr, size_t dispOffset, size_t instrLen);

}  // namespace p4im
