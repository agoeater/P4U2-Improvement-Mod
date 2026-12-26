#include "state_save.hpp"

#include <algorithm>
#include <cstring>

namespace p4im {

namespace {
constexpr uint64_t kListOffset = 0x600, kKindStride = 0x400, kMaxRegion = 0x280000, kMaxTotal = 0x1000000;
constexpr int kKinds = 4, kPerKind = 64;
constexpr size_t kPage = 4096;

// 範囲をページに分けて f(アドレス, 大きさ, 通し番号) を呼ぶ。f が false なら止める
template <typename F>
bool eachPage(const std::vector<StateRegion>& regions, F f) {
    size_t index = 0;
    for (auto& r : regions)
        for (uint64_t off = 0; off < r.size; off += kPage)
            if (!f(r.ptr + off, static_cast<size_t>(std::min<uint64_t>(kPage, r.size - off)), index++)) return false;
    return true;
}
}  // namespace

std::vector<StateRegion> readStateRegions(const IMemory& mem, uint64_t manager) {
    std::vector<StateRegion> out;
    std::vector<StateRegion> kind(kPerKind);
    uint64_t total = 0;
    for (int t = 0; t < kKinds; ++t) {
        if (!mem.readBulk(manager + kListOffset + t * kKindStride, kind.data(), kPerKind * sizeof(StateRegion))) return {};
        for (auto& r : kind) {
            if (!r.ptr) break;
            total += r.size;
            if (r.ptr < 0x10000 || r.size == 0 || r.size > kMaxRegion || total > kMaxTotal) return {};
            out.push_back(r);
        }
    }
    return out;
}

StateResult captureState(const IMemory& mem, uint64_t manager, const std::vector<uint8_t>& identity, StateSnapshot& out,
                         const StateSnapshot* base, size_t* added) {
    StateSnapshot s;
    s.regions = readStateRegions(mem, manager);
    if (s.regions.empty()) return StateResult::NoList;
    s.identity = identity;
    if (base && !(base->regions == s.regions)) base = nullptr;
    std::vector<uint8_t> buf(kPage);
    size_t fresh = 0;
    for (auto& r : s.regions) {
        std::vector<uint8_t> all(static_cast<size_t>(r.size));
        if (!mem.readBulk(r.ptr, all.data(), all.size())) return StateResult::Failed;
        for (size_t off = 0; off < all.size(); off += kPage) {
            const size_t n = std::min(kPage, all.size() - off), i = s.pages.size();
            if (base && i < base->pages.size() && base->pages[i]->size() == n &&
                std::memcmp(base->pages[i]->data(), all.data() + off, n) == 0) {
                s.pages.push_back(base->pages[i]);
            } else {
                s.pages.push_back(std::make_shared<const StateSnapshot::Page>(all.begin() + static_cast<std::ptrdiff_t>(off),
                                                                             all.begin() + static_cast<std::ptrdiff_t>(off + n)));
                fresh += n;
            }
        }
    }
    if (added) *added = fresh;
    out = std::move(s);
    return StateResult::Ok;
}

StateResult restoreState(const IMemory& mem, IMemoryWriter& w, uint64_t manager, const std::vector<uint8_t>& identity,
                         const StateSnapshot& s) {
    if (!s.filled()) return StateResult::Empty;
    if (!(readStateRegions(mem, manager) == s.regions) || identity != s.identity) return StateResult::Changed;
    for (auto& r : s.regions)
        if (!w.writable(r.ptr, static_cast<size_t>(r.size))) return StateResult::CannotWrite;
    std::vector<uint8_t> cur(kPage);
    const bool ok = eachPage(s.regions, [&](uint64_t addr, size_t n, size_t i) {
        const auto& page = *s.pages[i];
        if (!mem.readBulk(addr, cur.data(), n)) return false;
        return std::memcmp(cur.data(), page.data(), n) == 0 || w.writeBulk(addr, page.data(), n);
    });
    return ok ? StateResult::Ok : StateResult::Failed;
}

}  // namespace p4im
