// 対戦中に、同じ部屋へ誰かが入ってきたことのお知らせ（プレイヤーマッチだけ）。
// ゲームが持っている部屋の参加者の一覧を読むだけで、書き込みも通信もしない。
// ping は、入ってきた人のゲームが部屋主との間で測り、部屋主が全員に配っている値（ゲームが部屋の画面でアンテナに使うもの）。
// 名前は画面に出している間だけ持つ。保存も送信もせず、記録にも書かない。
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "config.hpp"

namespace p4im {

constexpr int kRoomSlots = 8;
constexpr double kJoinShow = 5;      // 出しておく秒数
constexpr double kJoinWait = 12;     // ping がまだのとき、待つ秒数の上限
constexpr double kJoinPingShow = 3;  // ping が分かってから、少なくとも出しておく秒数
constexpr double kJoinGap = 2;       // 一覧から消えてこの秒数たったら、次に見えたときは入り直しとして扱う

int pingBars(int ms);                         // ゲームのアンテナの本数（0〜4）
std::string cleanName(const std::string& s);  // 画面に出せる形にする（改行などを除き、長い名前は切る）

struct JoinLine {
    std::string name;      // 空 = 名前が分からない
    int ping = -1;         // ms。-1 = まだ測れていない
    bool toMe = false;     // 自分が部屋主（ping は自分との間の値）
    bool left = false;     // もう部屋にいない
    bool mod = false;      // 同じ mod を入れている（room_mods.hpp）
    double since = 0;      // 出し始めた時刻
};

class JoinNotice {
public:
    using NameOf = std::function<std::string(uint64_t)>;
    void setNameOf(NameOf f) { nameOf_ = std::move(f); }
    // on = 設定がオンで、プレイヤーマッチの対戦中（自分が対戦している）
    void tick(const IMemory& mem, const AddrExpr& session, bool on, double now);
    const std::vector<JoinLine>& lines() const { return lines_; }
    // 同じ mod を入れている人に印を付ける
    template <typename F> void mark(F has) { for (size_t i = 0; i < lines_.size(); ++i) lines_[i].mod = has(entries_[i].id); }
    int joined() const { return joined_; }   // 今の対戦で入ってきた人の数

private:
    struct Entry { uint64_t id; JoinLine line; double until, limit; };
    void reset();
    NameOf nameOf_;
    bool started_ = false;             // 対戦の始めにいた人を覚えたか
    int joined_ = 0;
    double next_ = 0, last_ = 0, read_ = 0;  // read_ = 最後に一覧を読めた時刻
    std::map<uint64_t, double> seen_;  // 部屋にいた人と、最後に見えた時刻
    std::vector<Entry> entries_;
    std::vector<JoinLine> lines_;
};

}  // namespace p4im
