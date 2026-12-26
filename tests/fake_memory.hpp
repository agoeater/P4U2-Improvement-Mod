// テスト用の偽メモリ（ゲームの代わり）
#pragma once
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../src/core/config.hpp"
#include "../src/core/game_layout.hpp"

struct FakeMemory : p4im::IMemory, p4im::IMemoryWriter {
    std::map<uint64_t, uint8_t> bytes;
    std::map<std::string, uint64_t> modules{{"$main", 0x140000000ull}};
    int psize = 8;
    int writes = 0;

    bool read(uint64_t addr, void* out, size_t n) const override {
        auto* o = static_cast<uint8_t*>(out);
        for (size_t i = 0; i < n; ++i) {
            auto it = bytes.find(addr + i);
            if (it == bytes.end()) return false;
            o[i] = it->second;
        }
        return true;
    }
    uint64_t moduleBase(const std::string& name) const override {
        auto it = modules.find(name);
        return it == modules.end() ? 0 : it->second;
    }
    int pointerSize() const override { return psize; }
    bool write(uint64_t addr, const void* data, size_t n) override {
        if (n == 0 || n > 64) return false;  // 本物（ProcessWriter::write）と同じ制限
        ++writes;
        put(addr, data, n);
        return true;
    }
    void put(uint64_t addr, const void* data, size_t n) {
        auto* d = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < n; ++i) bytes[addr + i] = d[i];
    }
    template <typename T> void set(uint64_t addr, T v) { put(addr, &v, sizeof v); }
    template <typename T> T get(uint64_t addr) const { T v{}; read(addr, &v, sizeof v); return v; }
};
