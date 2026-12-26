#include "steam_net.hpp"

#include <windows.h>

#include <cstring>

#include "../core/i18n.hpp"
#include "log.hpp"

namespace p4im::win {

namespace {
constexpr int kChannel = 0x5034;      // 「P4」。ゲームは使っていない番号
constexpr int kReliable = 8;          // 順番どおりに必ず届ける
constexpr int kMaxMessage = 2048;

#pragma pack(push, 1)
struct Identity {                     // SteamNetworkingIdentity（136 バイト）
    int32_t type = 16;                // SteamID
    int32_t size = 8;
    uint64_t id = 0;
    uint8_t rest[120] = {};
};
#pragma pack(pop)
static_assert(sizeof(Identity) == 136);

struct Message {                      // SteamNetworkingMessage_t の先頭
    const void* data;
    int32_t size;
    uint32_t conn;
    Identity peer;
};
static_assert(offsetof(Message, peer) == 16);

using SendFn = int (*)(void*, const Identity*, const void*, uint32_t, int, int);
using ReceiveFn = int (*)(void*, int, Message**, int);
using ReleaseFn = void (*)(Message*);
SendFn gSend;
ReceiveFn gReceive;
ReleaseFn gRelease;
using NameFn = const char* (*)(void*, uint64_t);
NameFn gName;
}  // namespace

bool SteamNet::ready() {
    if (tried_) return net_ != nullptr;
    tried_ = true;
    const HMODULE m = GetModuleHandleW(L"steam_api64.dll");
    auto fn = [&](const char* name) { return m ? GetProcAddress(m, name) : nullptr; };
    const auto net = reinterpret_cast<void* (*)()>(fn("SteamAPI_SteamNetworkingMessages_SteamAPI_v002"));
    const auto user = reinterpret_cast<void* (*)()>(fn("SteamAPI_SteamUser_v021"));
    const auto id = reinterpret_cast<uint64_t (*)(void*)>(fn("SteamAPI_ISteamUser_GetSteamID"));
    gSend = reinterpret_cast<SendFn>(fn("SteamAPI_ISteamNetworkingMessages_SendMessageToUser"));
    gReceive = reinterpret_cast<ReceiveFn>(fn("SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel"));
    gRelease = reinterpret_cast<ReleaseFn>(fn("SteamAPI_SteamNetworkingMessage_t_Release"));
    if (net && user && id && gSend && gReceive && gRelease) {
        void* u = user();
        self_ = u ? id(u) : 0;
        net_ = self_ ? net() : nullptr;
    }
    if (!net_) Log::line(tr("Steam の通信を使えないので、カラーと曲の共有はしません"));
    return net_ != nullptr;
}

uint64_t SteamNet::selfId() { return ready() ? self_ : 0; }

bool SteamNet::send(uint64_t to, const std::string& bytes) {
    if (!ready() || bytes.size() > kMaxMessage) return false;
    Identity who;
    who.id = to;
    return gSend(net_, &who, bytes.data(), static_cast<uint32_t>(bytes.size()), kReliable, kChannel) == 1;
}

bool SteamNet::receive(uint64_t* from, std::string* bytes) {
    if (!ready()) return false;
    Message* m = nullptr;
    if (gReceive(net_, kChannel, &m, 1) != 1 || !m) return false;
    *from = m->peer.type == 16 ? m->peer.id : 0;
    bytes->clear();
    if (m->data && m->size > 0 && m->size <= kMaxMessage) bytes->assign(static_cast<const char*>(m->data), static_cast<size_t>(m->size));
    gRelease(m);
    return true;
}

std::string SteamNet::nameOf(uint64_t id) {
    if (!friendsTried_) {
        friendsTried_ = true;
        const HMODULE m = GetModuleHandleW(L"steam_api64.dll");
        const auto friends = m ? reinterpret_cast<void* (*)()>(GetProcAddress(m, "SteamAPI_SteamFriends_v017")) : nullptr;
        gName = m ? reinterpret_cast<NameFn>(GetProcAddress(m, "SteamAPI_ISteamFriends_GetFriendPersonaName")) : nullptr;
        friends_ = friends && gName ? friends() : nullptr;
    }
    const char* s = friends_ ? gName(friends_, id) : nullptr;
    return !s || std::strcmp(s, "[unknown]") == 0 ? "" : s;
}

}  // namespace p4im::win
