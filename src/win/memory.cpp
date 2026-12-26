#include "memory.hpp"

#include <windows.h>

#include <cstring>

namespace p4im::win {

namespace {

// addr から始まる、同じ性質のページが続く長さ（最大 n）。read / write に使えなければ 0
size_t runLength(uint64_t addr, size_t n, bool forWrite) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<const void*>(static_cast<uintptr_t>(addr)), &mbi, sizeof mbi) == 0) return 0;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return 0;
    // 実行できるページ（コード）には書かない
    if (forWrite && !(mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY))) return 0;
    const uint64_t end = reinterpret_cast<uint64_t>(mbi.BaseAddress) + mbi.RegionSize;
    return end - addr < n ? static_cast<size_t>(end - addr) : n;
}

bool pageReadable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(p, &mbi, sizeof mbi) == 0) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return false;
    const auto end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return reinterpret_cast<uintptr_t>(p) + n <= end;
}

bool pageWritable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(p, &mbi, sizeof mbi) == 0) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & PAGE_GUARD)) return false;
    const DWORD w = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if (!(mbi.Protect & w)) return false;
    // 実行できるページ（コード）には書かない
    if (mbi.Protect & (PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) return false;
    const auto end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return reinterpret_cast<uintptr_t>(p) + n <= end;
}

bool sehCopy(void* dst, const void* src, size_t n) {
    __try {
        std::memcpy(dst, src, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

bool ProcessMemory::read(uint64_t addr, void* out, size_t n) const {
    if (addr < 0x10000 || n == 0 || n > 0x10000) return false;
    if (sizeof(void*) == 4 && addr > 0xFFFFFFFFull) return false;
    const void* src = reinterpret_cast<const void*>(static_cast<uintptr_t>(addr));
    if (!pageReadable(src, n)) return false;
    return sehCopy(out, src, n);
}

uint64_t ProcessMemory::moduleBase(const std::string& name) const {
    HMODULE m = (name == "$main") ? GetModuleHandleW(nullptr) : GetModuleHandleA(name.c_str());
    return reinterpret_cast<uint64_t>(m);
}

bool ProcessMemory::readBulk(uint64_t addr, void* out, size_t n) const {
    if (addr < 0x10000) return false;
    auto* p = static_cast<uint8_t*>(out);
    while (n > 0) {
        const size_t k = runLength(addr, n, false);
        if (k == 0 || !sehCopy(p, reinterpret_cast<const void*>(static_cast<uintptr_t>(addr)), k)) return false;
        addr += k; p += k; n -= k;
    }
    return true;
}

bool ProcessWriter::writable(uint64_t addr, size_t n) const {
    if (addr < 0x10000) return false;
    while (n > 0) {
        const size_t k = runLength(addr, n, true);
        if (k == 0) return false;
        addr += k; n -= k;
    }
    return true;
}

bool ProcessWriter::writeBulk(uint64_t addr, const void* data, size_t n) {
    if (addr < 0x10000) return false;
    auto* p = static_cast<const uint8_t*>(data);
    while (n > 0) {
        const size_t k = runLength(addr, n, true);
        if (k == 0 || !sehCopy(reinterpret_cast<void*>(static_cast<uintptr_t>(addr)), p, k)) return false;
        addr += k; p += k; n -= k;
    }
    return true;
}

bool ProcessWriter::write(uint64_t addr, const void* data, size_t n) {
    if (addr < 0x10000 || n == 0 || n > 64) return false;
    void* dst = reinterpret_cast<void*>(static_cast<uintptr_t>(addr));
    if (!pageWritable(dst, n)) return false;
    return sehCopy(dst, data, n);
}

}  // namespace p4im::win
