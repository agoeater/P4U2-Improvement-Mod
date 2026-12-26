// Steam のメッセージ（ISteamNetworkingMessages）で、対戦相手と mod どうしのやり取りをする。
// ゲームが相手とすでに開いている道を使い、ゲームとは別の番号（チャンネル）で送る。ゲームの通信は読まないし、変えない。
#pragma once
#include "../core/share.hpp"

namespace p4im::win {

class SteamNet : public ShareTransport {
public:
    uint64_t selfId() override;
    bool send(uint64_t to, const std::string& bytes) override;
    bool receive(uint64_t* from, std::string* bytes) override;

    // その人の Steam の表示名。この PC の Steam がもう知っている分だけで、問い合わせはしない。分からなければ空
    std::string nameOf(uint64_t id);

private:
    bool ready();
    bool tried_ = false;
    void* net_ = nullptr;
    uint64_t self_ = 0;
    bool friendsTried_ = false;
    void* friends_ = nullptr;
};

}  // namespace p4im::win
