#pragma once
#include "../core/config.hpp"
#include "../core/game_layout.hpp"

namespace p4im::win {

// 自分のプロセス（＝ゲーム）のメモリを読む。読めない場所は例外を捕まえて false を返す。
class ProcessMemory : public IMemory {
public:
    bool read(uint64_t addr, void* out, size_t n) const override;
    uint64_t moduleBase(const std::string& lowerName) const override;
    int pointerSize() const override { return static_cast<int>(sizeof(void*)); }
    bool readBulk(uint64_t addr, void* out, size_t n) const override;
};

// 書き込み。使ってよい場面かどうかは呼ぶ側（安全ゲート）が決める。書き込み可能なページ以外には書かない。
class ProcessWriter : public IMemoryWriter {
public:
    bool write(uint64_t addr, const void* data, size_t n) override;
    bool writeBulk(uint64_t addr, const void* data, size_t n) override;
    bool writable(uint64_t addr, size_t n) const override;
};

}  // namespace p4im::win
