#include "input.hpp"

#include <windows.h>

#include "../core/config.hpp"

namespace p4im::win {

int vkFromName(const std::string& raw) {
    std::string n = lower(trim(raw));
    if (n.empty() || n == "none") return 0;
    if (n.size() >= 2 && n[0] == 'f') {
        auto v = parseInt(n.substr(1));
        if (v && *v >= 1 && *v <= 24) return VK_F1 + static_cast<int>(*v) - 1;
    }
    if (n.size() == 1 && n[0] >= 'a' && n[0] <= 'z') return 'A' + (n[0] - 'a');
    if (n.size() == 1 && n[0] >= '0' && n[0] <= '9') return n[0];
    if (n.rfind("numpad", 0) == 0 && n.size() == 7 && n[6] >= '0' && n[6] <= '9') return VK_NUMPAD0 + (n[6] - '0');
    struct { const char* name; int vk; } table[] = {
        {"left", VK_LEFT}, {"right", VK_RIGHT}, {"up", VK_UP}, {"down", VK_DOWN},
        {"pageup", VK_PRIOR}, {"pagedown", VK_NEXT}, {"home", VK_HOME}, {"end", VK_END},
        {"insert", VK_INSERT}, {"delete", VK_DELETE}, {"pause", VK_PAUSE}, {"scrolllock", VK_SCROLL},
        {"tab", VK_TAB}, {"space", VK_SPACE},
    };
    for (auto& t : table) if (n == t.name) return t.vk;
    if (auto v = parseInt(n)) return static_cast<int>(*v);  // 数字で直接（0x70 など）
    return 0;
}

static bool gameIsForeground() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

void Hotkeys::bind(int id, int vk) {
    keys_.push_back({id, vk, vk != 0 && (GetAsyncKeyState(vk) & 0x8000) != 0});
}

bool Hotkeys::held(int id) const {
    for (auto& k : keys_) if (k.id == id && k.down) return true;
    return false;
}

std::vector<int> Hotkeys::poll() {
    std::vector<int> fired;
    const bool fg = gameIsForeground() && !(GetAsyncKeyState(VK_MENU) & 0x8000);  // Alt+Tab などでは動かさない
    for (auto& k : keys_) {
        if (k.vk == 0) continue;
        const bool down = fg && (GetAsyncKeyState(k.vk) & 0x8000) != 0;
        if (down && !k.down) fired.push_back(k.id);
        k.down = down;
    }
    return fired;
}

}  // namespace p4im::win
