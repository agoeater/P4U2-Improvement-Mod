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

private:
    bool ready();
    bool tried_ = false;
    void* net_ = nullptr;
    uint64_t self_ = 0;
};

}  // namespace p4im::win
