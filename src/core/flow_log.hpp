// 計測用: オンラインの試合が終わってから次の試合が始まるまでに、どの場面で何秒かかったかを残す。
// ゲームが持っている値を読むだけ。何も書き込まず、入力も通信もしない。ふだんはオフ（[online] flow_log = true のときだけ動く）。
// 残すのは場面・状態の番号と時間、ボタンを押した時刻（試合中を除く）だけ。名前・ID・キャラ・入力の中身は残さない。
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "online.hpp"

namespace p4im {

std::string sceneName(int scene);  // 知らない番号は "場面0x15" のように出す

class FlowLog {
public:
    explicit FlowLog(OnlineConfig cfg) : cfg_(std::move(cfg)) {}
    // 1 フレームに 1 回。pressed = 前の回から今までに、方向以外のボタンが押されたか
    void tick(const IMemory& mem, double now, const std::string& clock, bool pressed);
    // まだ保存していない行。試合中は渡さない（対戦の間にファイルへ書かないように）
    std::vector<std::string> takeLines();

private:
    struct Sample {
        int scene = -1, state = -1, step = -1, stage = -1, on = -1, role = -1, notice = -1;
        int members = -1, room = -1, rotation = -1;                      // 部屋の人数・種類・交代の設定
        int mySync = -1, myFlags = -1, oppSync = -1, oppFlags = -1;      // 両者の札（待ち合わせの番号・席や準備完了の印）
        bool operator==(const Sample& o) const;
    };
    Sample read(const IMemory& mem) const;
    void add(double now, const std::string& clock, const std::string& what);
    void finish(double now, const std::string& clock, const char* how);

    OnlineConfig cfg_;
    Sample last_;
    bool active_ = false;       // オンラインにつながっている間
    double from_ = 0;           // 記録の始まり
    size_t count_ = 0;
    std::vector<std::string> lines_;
    // 試合の終わりから次の試合まで
    bool between_ = false;
    double endAt_ = 0, sceneAt_ = 0, myReady_ = -1, oppReady_ = -1;
    struct Part { int scene = 0; double sec = 0; int presses = 0; };
    std::vector<Part> parts_;
};

}  // namespace p4im
