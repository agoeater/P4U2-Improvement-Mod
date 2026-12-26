// セーブステート。ゲーム自身のロールバック用の仕組みが持っている「保存する範囲の一覧」を読み、
// その範囲を丸ごと写す／書き戻す。一覧はオフラインのトレーニングでも埋まっている（合計およそ 8 MB）。
// 4 KB ずつに分けて持ち、前の保存と同じ中身のページは共有する（リプレイの巻き戻しで何十個も持つため）。
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "config.hpp"
#include "game_layout.hpp"

namespace p4im {

struct StateRegion {
    uint64_t ptr = 0, size = 0;
    bool operator==(const StateRegion& o) const { return ptr == o.ptr && size == o.size; }
};

// 一覧を読む。形がおかしければ空
std::vector<StateRegion> readStateRegions(const IMemory& mem, uint64_t manager);

struct StateSnapshot {
    using Page = std::vector<uint8_t>;
    std::vector<StateRegion> regions;
    std::vector<uint8_t> identity;  // 試合の情報（キャラ・ステージなど）。違う試合には戻さない
    std::vector<std::shared_ptr<const Page>> pages;
    bool filled() const { return !pages.empty(); }
    void clear() { *this = StateSnapshot{}; }
};

enum class StateResult { Ok, Empty, NoList, Changed, CannotWrite, Failed };

// base と同じ中身のページは共有する。added = 新しく持ったバイト数
StateResult captureState(const IMemory& mem, uint64_t manager, const std::vector<uint8_t>& identity, StateSnapshot& out,
                         const StateSnapshot* base = nullptr, size_t* added = nullptr);
// 一覧と試合が保存したときと同じで、全部の範囲に書けるときだけ戻す。中身が違うページだけ書く
StateResult restoreState(const IMemory& mem, IMemoryWriter& w, uint64_t manager, const std::vector<uint8_t>& identity,
                         const StateSnapshot& s);

}  // namespace p4im
