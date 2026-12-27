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

// 3D の演出に使うモデル。どの箱を使っているかの表は保存する範囲に入っているが、箱の中身は入っていない。
// 演出が終わると次のフレームで中身が片付くので、使っていた場面へそのまま戻すと、空の箱を読んで落ちる。
// 片付けを待っているちょうど 1 フレームの間に戻すときは、ゲームのロールバックと同じように、待っている分を取り消す
struct StateModels {
    uint64_t slots = 0, pool = 0;  // 使っている箱の表と、箱の置き場。0 なら調べない
};
struct StateModel {
    int32_t slot = 0, box = 0;
    uint64_t model = 0;
    bool ending = false;  // 使い終わって、片付けを待っている
    bool same(const StateModel& o) const { return slot == o.slot && box == o.box && model == o.model; }
};

struct StateSnapshot {
    using Page = std::vector<uint8_t>;
    std::vector<StateRegion> regions;
    std::vector<uint8_t> identity;  // 試合の情報（キャラ・ステージなど）。違う試合には戻さない
    std::vector<std::shared_ptr<const Page>> pages;
    std::vector<StateModel> models;  // このとき使っていたモデル
    bool filled() const { return !pages.empty(); }
    void clear() { *this = StateSnapshot{}; }
};

enum class StateResult { Ok, Empty, NoList, Changed, CannotWrite, Failed, ModelGone };

// base と同じ中身のページは共有する。added = 新しく持ったバイト数
StateResult captureState(const IMemory& mem, uint64_t manager, const std::vector<uint8_t>& identity, StateSnapshot& out,
                         const StateSnapshot* base = nullptr, size_t* added = nullptr, const StateModels& models = {});
// 保存したときに使っていたモデルが、今も全部残っているか
bool stateModelsAlive(const IMemory& mem, const StateSnapshot& s, const StateModels& models);
// 一覧と試合が保存したときと同じで、全部の範囲に書けるときだけ戻す。中身が違うページだけ書く
StateResult restoreState(const IMemory& mem, IMemoryWriter& w, uint64_t manager, const std::vector<uint8_t>& identity,
                         const StateSnapshot& s, const StateModels& models = {});

}  // namespace p4im
