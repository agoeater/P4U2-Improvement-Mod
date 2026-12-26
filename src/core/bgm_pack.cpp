#include "bgm_pack.hpp"

#include <algorithm>
#include <cstring>

namespace p4im {

namespace {
constexpr size_t kPacHead = 0x80, kWaveHead = 172, kNameMax = 24;
constexpr uint32_t kNone = 0xFFFFFFFF;

void u16(uint8_t* p, uint32_t v) { const uint16_t x = static_cast<uint16_t>(v); std::memcpy(p, &x, 2); }
void u32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
size_t up16(size_t n) { return (n + 15) & ~size_t{15}; }

uint32_t nameHash(const std::string& s) {
    uint32_t v = 0;
    for (const char c : s) v = v * 0x89 + static_cast<uint8_t>(c);
    return v;
}

uint16_t crc(const uint8_t* p, size_t n) {
    uint16_t c = 0xFFFF;
    for (size_t i = 0; i < n; ++i) {
        c = static_cast<uint16_t>(c ^ p[i]);
        for (int k = 0; k < 8; ++k) c = static_cast<uint16_t>(c & 1 ? c >> 1 ^ 0x8408 : c >> 1);
    }
    return static_cast<uint16_t>(~c);
}

void entry(uint8_t* p, const std::string& file, uint32_t index, size_t at, size_t size) {
    std::memcpy(p, file.data(), file.size());
    u32(p + 32, index); u32(p + 36, static_cast<uint32_t>(at)); u32(p + 40, static_cast<uint32_t>(size)); u32(p + 44, nameHash(file));
}

// 曲 1 つだけの Sound Bank。並びと値はゲームの曲と同じ（音の種類 = Music、ずっと繰り返す）
size_t soundBank(uint8_t* b, const std::string& name) {
    static constexpr uint8_t kTail[] = {
        3, 2, 0, 0x5A, 0, 0, 0, 0x2B, 0, 1, 7, 0, 1, 0xF1, 0, 0, 0, 0xB4, 0xE4, 0, 0, 0, 0xC0, 0x5D,
        0xE8, 3, 1, 1, 0, 0, 0x20, 0, 0, 0xFF, 0x0C, 0, 0, 0, 0xFF, 0, 0, 0, 0, 4, 0xCA, 0, 0, 0};
    constexpr size_t kSound = 0xCA, kName = 0x120;
    const size_t n = name.size() + 1;
    std::memcpy(b, "SDBK", 4);
    u16(b + 4, 0x2E); u16(b + 6, 0x2B);
    b[0x12] = 1;                                      // Windows 用
    u16(b + 0x13, 1);                                 // 単純なキューの数
    b[0x19] = 0x10;
    b[0x1B] = 1; u16(b + 0x1C, 1); u16(b + 0x1E, static_cast<uint32_t>(n));
    u32(b + 0x22, 0xF5); u32(b + 0x26, kNone); u32(b + 0x2A, kName);
    for (size_t i = 0x2E; i < 0x3A; ++i) b[i] = 0xFF;
    u32(b + 0x3A, 0x8A); u32(b + 0x3E, 0xFA); u32(b + 0x42, 0x11A); u32(b + 0x46, kSound);
    std::memcpy(b + 0x4A, name.data(), name.size());
    std::memcpy(b + 0x8A, name.data(), name.size());
    std::memcpy(b + kSound, kTail, sizeof kTail);
    for (size_t i = kSound + sizeof kTail; i < 0x11A; ++i) b[i] = 0xFF;
    u16(b + 0x10A, 0);
    u32(b + 0x11A, kName); u16(b + 0x11E, 0xFFFF);
    std::memcpy(b + kName, name.c_str(), n);
    u16(b + 8, crc(b + 18, kName + n - 18));          // 合っていないと XACT が受け付けない
    return kName + n;
}
}  // namespace

size_t finishBgmPack(uint8_t* dst, const std::string& name, uint32_t pcmBytes, int rate, int channels) {
    const uint32_t frame = static_cast<uint32_t>(channels) * 2;
    if (name.empty() || name.size() > kNameMax || channels < 1 || channels > 2 || rate < 1000 || rate > 200000 || pcmBytes < frame || pcmBytes % frame) return 0;
    const uint32_t samples = pcmBytes / frame;
    if (samples >= 1u << 28) return 0;
    static_assert(kPacHead + kWaveHead == kBgmPcmAt);
    std::memset(dst, 0, kBgmPcmAt);

    uint8_t* w = dst + kPacHead;
    std::memcpy(w, "WBND", 4);
    const uint32_t head[] = {46, 44, 52, 96, 148, 24, kWaveHead, 0, 0, 0, kWaveHead, pcmBytes, 0x80000, 1};
    std::memcpy(w + 4, head, sizeof head);
    std::memcpy(w + 60, name.data(), name.size());
    u32(w + 124, 24); u32(w + 128, 64); u32(w + 132, 4);
    const uint32_t wave[] = {samples << 4, static_cast<uint32_t>(channels) << 2 | static_cast<uint32_t>(rate) << 5 | frame << 23 | 1u << 31,
                             0, pcmBytes, 0, samples};  // 全体を繰り返す
    std::memcpy(w + 148, wave, sizeof wave);

    const size_t waveSize = kWaveHead + pcmBytes, soundAt = up16(waveSize);
    std::memset(w + waveSize, 0, soundAt - waveSize + 0x150);
    const size_t soundSize = soundBank(w + soundAt, name);
    const size_t total = kPacHead + soundAt + up16(soundSize);

    std::memcpy(dst, "FPAC", 4);
    u32(dst + 4, kPacHead); u32(dst + 8, static_cast<uint32_t>(total)); u32(dst + 12, 2); u32(dst + 16, 0x80000001); u32(dst + 20, 32);
    entry(dst + 32, name + ".xwb", 0, 0, waveSize);
    entry(dst + 80, name + ".xsb", 1, soundAt, soundSize);
    return total;
}

double bgmGain(double rms, double peak) {
    constexpr double kTarget = 0.22;  // ゲームの曲の平均（およそ -13 dB）
    if (!(rms > 0.0005) || !(peak > 0)) return 1;
    return std::min({kTarget / rms, 0.99 / peak, 8.0});
}

}  // namespace p4im
