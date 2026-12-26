// 同じ部屋にいる人のうち、誰がこの mod を入れているか（プレイヤーマッチだけ）。
//
// 部屋の参加者の一覧（ゲームが持っている札）を読み、一人ずつに 8 バイトの合図を送る。mod を入れている人だけが返事をする。
// 送る先と、返事をする先は、今その一覧にいる人だけ。相手が入れていなければ、少し間を空けて数回送ったらやめる。
// 対戦相手との共有（share.hpp）とは別のチャンネルを使うので、この機能の無い版には何も起きない（対戦が始まれば、共有の合図で分かる）。
// 名前は画面に出すためだけに持つ。保存も送信もせず、記録にも書かない。ゲームのメモリには書かない。
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "config.hpp"
#include "share.hpp"

namespace p4im {

class RoomMods {
public:
    using NameOf = std::function<std::string(uint64_t)>;
    void setNameOf(NameOf f) { nameOf_ = std::move(f); }
    // on = 設定がオン。known = 共有の合図で mod を入れていると分かった対戦相手（いなければ 0）
    void tick(const IMemory& mem, const AddrExpr& room, const AddrExpr& match, bool on, double now, ShareTransport* net, uint64_t known = 0);
    bool inRoom() const { return started_; }
    int others() const { return static_cast<int>(people_.size()); }   // 自分のほかに部屋にいる人の数
    const std::vector<std::string>& names() const { return names_; }  // 入れている人。空の文字列 = 名前が分からない
    bool has(uint64_t id) const { const auto it = people_.find(id); return it != people_.end() && it->second.mod; }
    int found() const { return found_; }                               // 今の部屋で見つけた、のべ人数

private:
    struct Person {
        double seen = 0;                 // 最後に一覧にいた時刻
        bool mod = false, reply = false;
        int tries = 0;
        double nextHello = 0, nextReply = 0;
        std::string name;
    };
    void reset();
    void read(const IMemory& mem, uint64_t room, double now);
    NameOf nameOf_;
    bool started_ = false;
    int found_ = 0;
    double next_ = 0, last_ = 0, read_ = 0, away_ = -1;
    uint64_t self_ = 0;
    std::map<uint64_t, Person> people_;
    std::map<uint64_t, double> early_;   // 一覧に出る前に合図が届いた人と、その時刻
    std::vector<std::string> names_;
};

}  // namespace p4im
