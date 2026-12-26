// ダミーの録画（ゲームの「記録と再生」のメモリー 1〜5）の読み書き・ファイル・編集。
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "config.hpp"
#include "dummy_action.hpp"
#include "dummy_menu.hpp"
#include "game_layout.hpp"

namespace p4im {

// 1 フレームぶんの入力: 下 4 ビットが方向（テンキー、画面の向き）、A 0x10・B 0x20・C 0x40・D 0x80
using InputFrames = std::vector<uint16_t>;

struct InputRun { uint16_t value = 5; int length = 1; };
std::vector<InputRun> toRuns(const InputFrames& f);
InputFrames fromRuns(const std::vector<InputRun>& runs, size_t maxFrames);
InputFrames mirrorFrames(const InputFrames& f);  // 左右を入れ替える
std::string inputText(uint16_t v);                // "2A" "6" "5AC"
std::string inputLabel(uint16_t v);               // "↓ A" "→" "なし"

// ファイルの中身。人が読んで直せる「入力 フレーム数」の並び
std::string serializeRecording(const InputFrames& f);
std::optional<InputFrames> parseRecording(const std::string& text, size_t maxFrames, std::string* err);

// ゲームのメモリー（1〜5）
std::optional<InputFrames> readRecordSlot(const IMemory& mem, const DummyConfig& c, int slot);
bool writeRecordSlot(const IMemory& mem, IMemoryWriter& w, const DummyConfig& c, int slot, const InputFrames& f);

// 録画ファイルの置き場所
class RecordLibrary {
public:
    void setDir(std::filesystem::path dir) { dir_ = std::move(dir); }
    void refresh();
    const std::vector<std::string>& names() const { return names_; }  // 拡張子なし。新しい順
    // 日時と label を名前にして保存する。成功したら名前を返す
    std::optional<std::string> save(const InputFrames& f, const std::string& label);
    std::optional<InputFrames> load(const std::string& name, size_t maxFrames, std::string* err) const;

private:
    std::filesystem::path file(const std::string& name) const;
    std::filesystem::path dir_;
    std::vector<std::string> names_;
};

// 録画を「同じ入力が続く区間」ごとに直す画面
class RecordEditor {
public:
    bool open() const { return open_; }
    void start(const InputFrames& f, int slot, int maxFrames);
    void cancel() { open_ = capturing_ = false; }
    bool capturing() const { return capturing_; }
    // 閉じるとき、変えた中身を書き戻す必要があれば true（frames() が新しい中身）
    bool onKey(MenuKey k);
    void capture(uint32_t gameBits);  // 入力の読み取り中に毎フレーム呼ぶ
    int slot() const { return slot_; }
    InputFrames frames() const { return fromRuns(runs_, static_cast<size_t>(maxFrames_)); }
    UiWindow window() const;

private:
    int total() const;
    void setInput(uint16_t v);
    std::vector<InputRun> runs_;
    int slot_ = 1, maxFrames_ = 2400, row_ = 0;
    bool open_ = false, capturing_ = false, changed_ = false;
    uint32_t padPrev_ = ~0u, held_ = 0;
    uint16_t draft_ = 5;
};

// ゲームが保存したリプレイ（replay00.dat など）と一覧を、別のフォルダに残す。まだ残していないものだけを写し、写した数を返す。
// 書き込みの途中かもしれないので、更新されてから settleSec 秒たっていないものは次に回す
int archiveReplays(const std::filesystem::path& saveDir, const std::filesystem::path& destDir, int settleSec = 5);

// ゲームの入力のビットを、録画と同じ形（方向 + A〜D）にする
uint16_t gameBitsToInput(uint32_t gameBits);

}  // namespace p4im
