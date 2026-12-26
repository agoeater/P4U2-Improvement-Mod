// 入力の受付の記録: ボタンを押したとき、ゲームがどのコマンドとして受け付け、何フレーム後に技が出たか。
#pragma once
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "config.hpp"
#include "i18n.hpp"
#include "ui_model.hpp"

namespace p4im {

// mod が使うキーの集まり（ゲームの中でのキーの番号。0〜127）。ゲームのキー設定と重なったときに、ゲームへ渡さないために使う
struct KeySet {
    uint64_t lo = 0, hi = 0;
    void add(int code) { if (code >= 0 && code < 64) lo |= 1ull << code; else if (code >= 64 && code < 128) hi |= 1ull << (code - 64); }
    bool has(int code) const { return code >= 0 && code < 128 && ((code < 64 ? lo >> code : hi >> (code - 64)) & 1); }
};
// vkToCode = ゲームの「Windows のキー → ゲームのキーの番号」の表（256 件。0x72 = ゲームが使わないキー）
inline KeySet keySet(const uint8_t* vkToCode, const std::vector<int>& vks) {
    KeySet s;
    for (int vk : vks) if (vk > 0 && vk < 256 && vkToCode[vk] != 0x72) s.add(vkToCode[vk]);
    return s;
}

struct InputLogConfig {
    int player = 1;                       // 1 か 2
    bool show = true;
    int64_t buffers = -1;                 // A・B・C・D の先行入力の残りフレーム（i32 が 4 つ。押すと 4 になり、1 ずつ減る）
    int64_t commands = -1;                // 受け付けているコマンドの表（1 バイトずつ。0 以外 = 受付中）
    int64_t side = -1, sideStride = 0;    // 今の向きの表の番号と、表の間隔
    int64_t stateName = -1, stateTime = -1;
    int dirBase = -1, dirStep = 0;        // 表の中の「方向 1〜9」の場所
    struct Command { std::string name; int index = 0; };
    std::vector<Command> list;            // 前にあるものほど優先
    bool configured() const { return buffers >= 0 && commands >= 0 && stateName >= 0; }
    static InputLogConfig fromIni(const Ini& ini, std::vector<std::string>* warnings);
};

struct InputObs {
    int buffer[4] = {};
    std::string command;    // 受付中のコマンド（なければ空）
    int dir = 5;            // 向きに合わせた方向
    std::string state;
    int stateTime = 0;
};

class InputLog {
public:
    enum class Result { Waiting, Out, Lost };
    struct Entry {
        std::string command, buttons;
        int dir = 5;
        int age = 0, idle = 0;
        Result result = Result::Waiting;
        int waited = 0;     // 押してから技が出るまで
        std::string text() const { return (command.empty() ? std::to_string(dir) : std::string(tr(command.c_str()))) + buttons; }
    };
    static std::optional<InputObs> read(const IMemory& mem, uint64_t playerBase, const InputLogConfig& c);
    void push(const InputObs& o);  // ゲームのフレームが 1 つ進むたびに呼ぶ
    void clear() { entries_.clear(); last_.reset(); }
    const std::deque<Entry>& entries() const { return entries_; }  // 新しいものが前
    const std::optional<InputObs>& last() const { return last_; }
    void addRows(UiWindow& w) const;

private:
    std::deque<Entry> entries_;
    std::optional<InputObs> last_;
};

}  // namespace p4im
