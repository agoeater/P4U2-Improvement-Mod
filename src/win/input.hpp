#pragma once
#include <string>
#include <vector>

namespace p4im::win {

int vkFromName(const std::string& name);  // "F1" "LEFT" "PAGEUP" "A" など。知らない名前は 0

// ゲームの画面が手前にあるときだけ、押された瞬間を拾う
class Hotkeys {
public:
    void bind(int id, int vk);  // 押しっぱなしのキーは、一度離すまで数えない
    void clear() { keys_.clear(); }
    std::vector<int> poll();
    bool held(int id) const;  // 今押されているか（poll のあと）

private:
    struct K { int id; int vk; bool down; };
    std::vector<K> keys_;
};

}  // namespace p4im::win
