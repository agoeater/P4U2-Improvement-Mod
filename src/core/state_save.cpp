#include "state_save.hpp"

#include <algorithm>
#include <cstring>
#include <optional>

namespace p4im {

namespace {
constexpr uint64_t kListOffset = 0x600, kKindStride = 0x400, kMaxRegion = 0x280000, kMaxTotal = 0x1000000;
constexpr int kKinds = 4, kPerKind = 64;
constexpr size_t kPage = 4096;
constexpr int32_t kModelEnding = 2;
constexpr uint64_t kEndings = 0x13028, kEndingStride = 0x104;  // 片付けを待っているモデル。1 件 = 64 個の印とフレーム番号。-1 は空き
constexpr int kEndingCount = 12;

// 範囲をページに分けて f(アドレス, 大きさ, 通し番号) を呼ぶ。f が false なら止める
template <typename F>
bool eachPage(const std::vector<StateRegion>& regions, F f) {
    size_t index = 0;
    for (auto& r : regions)
        for (uint64_t off = 0; off < r.size; off += kPage)
            if (!f(r.ptr + off, static_cast<size_t>(std::min<uint64_t>(kPage, r.size - off)), index++)) return false;
    return true;
}

// 今使っているモデルの一覧。読めなければ無し
std::optional<std::vector<StateModel>> readModels(const IMemory& mem, const StateModels& at) {
    std::vector<StateModel> out;
    if (!at.slots || !at.pool) return out;
    const auto table = readAs<uint64_t>(mem, at.slots + 8), boxes = readAs<uint64_t>(mem, at.pool + 8);
    const auto count = readAs<int32_t>(mem, at.slots + 0x10), total = readAs<int32_t>(mem, at.pool + 0x14);
    if (!table || !boxes || !count || !total || *count < 0 || *count > 256) return std::nullopt;
    for (int32_t i = 0; *table && i < *count; ++i) {
        int32_t v[2] = {};  // 使い方（0 = 空き）と、箱の番号
        if (!mem.read(*table + 8 * static_cast<uint64_t>(i), v, sizeof v)) return std::nullopt;
        if (v[0] == 0) continue;
        if (v[1] < 0 || v[1] >= *total) return std::nullopt;
        const auto box = readAs<uint64_t>(mem, *boxes + 8 * static_cast<uint64_t>(v[1]));
        const auto model = box ? readAs<uint64_t>(mem, *box + 8) : std::nullopt;
        if (!model) return std::nullopt;
        out.push_back({i, v[1], *model, v[0] == kModelEnding});
    }
    return out;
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
                         const StateSnapshot* base, size_t* added, const StateModels& models) {
    StateSnapshot s;
    auto used = readModels(mem, models);
    if (!used) return StateResult::Failed;
    s.models = std::move(*used);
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

bool stateModelsAlive(const IMemory& mem, const StateSnapshot& s, const StateModels& models) {
    if (s.models.empty()) return true;
    const auto now = readModels(mem, models);
    if (!now) return false;
    return std::all_of(s.models.begin(), s.models.end(), [&](const StateModel& m) {
        return m.ending || (m.model != 0 && std::any_of(now->begin(), now->end(), [&](const StateModel& n) { return n.same(m); }));
    });
}

StateResult restoreState(const IMemory& mem, IMemoryWriter& w, uint64_t manager, const std::vector<uint8_t>& identity,
                         const StateSnapshot& s, const StateModels& models) {
    if (!s.filled()) return StateResult::Empty;
    if (!(readStateRegions(mem, manager) == s.regions) || identity != s.identity) return StateResult::Changed;
    if (!stateModelsAlive(mem, s, models)) return StateResult::ModelGone;
    for (auto& r : s.regions)
        if (!w.writable(r.ptr, static_cast<size_t>(r.size))) return StateResult::CannotWrite;
    if (models.slots && models.pool) {
        std::vector<int32_t> ends(static_cast<size_t>(kEndingStride) / 4 * kEndingCount);
        const size_t size = ends.size() * 4;
        if (!mem.readBulk(manager + kEndings, ends.data(), size)) return StateResult::Failed;
        if (std::any_of(ends.begin(), ends.end(), [](int32_t v) { return v != -1; })) {
            const std::vector<int32_t> none(ends.size(), -1);
            if (!w.writable(manager + kEndings, size) || !w.writeBulk(manager + kEndings, none.data(), size)) return StateResult::CannotWrite;
        }
    }
    std::vector<uint8_t> cur(kPage);
    bool ok = eachPage(s.regions, [&](uint64_t addr, size_t n, size_t i) {
        const auto& page = *s.pages[i];
        if (!mem.readBulk(addr, cur.data(), n)) return false;
        return std::memcmp(cur.data(), page.data(), n) == 0 || w.writeBulk(addr, page.data(), n);
    });
    // 保存したときに片付けを待っていたものは、片付いたことにする（待つ順番は保存していないので、そのままだと空かない）
    const auto table = readAs<uint64_t>(mem, models.slots ? models.slots + 8 : 0);
    const int32_t zero = 0;
    for (auto& m : s.models)
        if (m.ending) ok = ok && table && w.write(*table + 8 * static_cast<uint64_t>(m.slot), &zero, 4);
    return ok ? StateResult::Ok : StateResult::Failed;
}

}  // namespace p4im
