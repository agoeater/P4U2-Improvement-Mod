#include "input_log.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <cstring>

namespace p4im {

InputLogConfig InputLogConfig::fromIni(const Ini& ini, std::vector<std::string>* w) {
    InputLogConfig c;
    c.player = ini.getInt("input", "player", 1) == 2 ? 2 : 1;
    c.show = ini.getBool("input", "show", true);
    c.buffers = ini.getInt("input", "buffers", -1);
    c.commands = ini.getInt("input", "commands", -1);
    c.side = ini.getInt("input", "side", -1);
    c.sideStride = ini.getInt("input", "side_stride", 0);
    c.stateName = ini.getInt("input", "state_name", -1);
    c.stateTime = ini.getInt("input", "state_time", -1);
    c.dirBase = static_cast<int>(ini.getInt("input", "direction_base", -1));
    c.dirStep = static_cast<int>(ini.getInt("input", "direction_step", 0));
    std::string s = ini.get("input", "names"), item;
    s += ' ';
    for (char ch : s) {
        if (ch != ' ' && ch != ',' && ch != '\t') { item += ch; continue; }
        if (item.empty()) continue;
        const auto at = item.find(':');
        const auto v = at == std::string::npos ? std::nullopt : parseInt(item.substr(at + 1));
        if (v && *v >= 0 && *v < 0x400) c.list.push_back({item.substr(0, at), static_cast<int>(*v)});
        else if (w) w->push_back(trf("[input] names の「{0}」が読めません（名前:番号）", item));
        item.clear();
    }
    return c;
}

std::optional<InputObs> InputLog::read(const IMemory& mem, uint64_t base, const InputLogConfig& c) {
    if (!base || !c.configured()) return std::nullopt;
    InputObs o;
    int32_t b[4];
    if (!mem.read(base + static_cast<uint64_t>(c.buffers), b, sizeof b)) return std::nullopt;
    for (int i = 0; i < 4; ++i) o.buffer[i] = b[i] > 0 && b[i] <= 60 ? b[i] : 0;
    uint64_t table = base + static_cast<uint64_t>(c.commands);
    if (c.side >= 0) {
        auto side = readAs<int32_t>(mem, base + static_cast<uint64_t>(c.side));
        if (side && *side == 1) table += static_cast<uint64_t>(c.sideStride);
    }
    int size = 1;
    for (auto& n : c.list) size = std::max(size, n.index + 1);
    if (c.dirBase >= 0) size = std::max(size, c.dirBase + c.dirStep * 8 + 1);
    std::vector<uint8_t> t(static_cast<size_t>(size));
    if (!mem.read(table, t.data(), t.size())) return std::nullopt;
    for (auto& n : c.list)
        if (t[static_cast<size_t>(n.index)]) { o.command = n.name; break; }
    if (c.dirBase >= 0)
        for (int d = 1; d <= 9; ++d)
            if (t[static_cast<size_t>(c.dirBase + c.dirStep * (d - 1))]) { o.dir = d; break; }
    char name[33] = {};
    if (!mem.read(base + static_cast<uint64_t>(c.stateName), name, 32)) return std::nullopt;
    o.state = name;
    if (c.stateTime >= 0) o.stateTime = readAs<int32_t>(mem, base + static_cast<uint64_t>(c.stateTime)).value_or(0);
    return o;
}

// 技ではない共通の動作（立ち・移動・くらいなど）。避け・バースト・投げ抜けは技と同じに数える
static bool isMove(const std::string& s) {
    if (s.empty()) return false;
    if (s.compare(0, 6, "CmnAct") != 0) return true;
    for (const char* k : {"Surinuke", "Burst", "LockReject", "HeatUp", "Ukemi"})
        if (s.find(k) != std::string::npos) return true;
    return false;
}

void InputLog::push(const InputObs& o) {
    if (!last_) { last_ = o; return; }
    const bool started = isMove(o.state) && (o.state != last_->state || o.stateTime < last_->stateTime);
    std::string pressed;
    for (int i = 0; i < 4; ++i)
        if (o.buffer[i] > last_->buffer[i]) pressed += static_cast<char>('A' + i);
    for (auto& e : entries_) if (e.result == Result::Waiting) ++e.age;
    if (!pressed.empty()) {
        // 1〜2F ずれた同時押しは、1 つの入力として扱う
        Entry* e = !entries_.empty() && entries_.front().result == Result::Waiting && entries_.front().age <= 2 ? &entries_.front() : nullptr;
        if (e && e->buttons.find(pressed) != std::string::npos) e = nullptr;
        if (!e) {
            entries_.push_front({});
            e = &entries_.front();
            e->dir = o.dir;
        }
        for (char ch : pressed) if (e->buttons.find(ch) == std::string::npos) e->buttons += ch;
        std::sort(e->buttons.begin(), e->buttons.end());
        if (entries_.size() > 6) entries_.pop_back();
    }
    bool first = true;
    for (auto& e : entries_) {
        if (e.result != Result::Waiting) continue;
        if (e.command.empty()) e.command = o.command;  // ボタンのあとに完成したコマンドも拾う
        if (started) {  // 技が出た: いちばん新しい入力のもの。前の入力は使われなかった
            e.result = first ? Result::Out : Result::Lost;
            e.waited = e.age;
            first = false;
            continue;
        }
        bool alive = false;  // 先行入力が残っているか（ヒットストップ中は減らない）
        for (char ch : e.buttons) alive |= o.buffer[ch - 'A'] > 0;
        e.idle = alive ? 0 : e.idle + 1;
        if (e.idle > 2) e.result = Result::Lost;
    }
    last_ = o;
}

void InputLog::addRows(UiWindow& w) const {
    UiRow r;
    r.label = tr("入力");
    if (entries_.empty()) {
        r.value = "--";
        r.tone = UiRow::Tone::Dim;
        w.rows.push_back(r);
        return;
    }
    auto result = [](const Entry& e) -> std::string {
        if (e.result == Result::Waiting) return tr("受付中");
        if (e.result == Result::Lost) return tr("出なかった");
        return e.waited > 0 ? trf("{0}F 後に出た", e.waited) : tr("すぐ出た");
    };
    const auto& e = entries_.front();
    r.value = e.text();
    r.sub = result(e);
    r.tone = e.result == Result::Out ? UiRow::Tone::Good : e.result == Result::Lost ? UiRow::Tone::Warn : UiRow::Tone::Accent;
    w.rows.push_back(r);
    std::string prev;
    for (size_t i = 1; i < entries_.size() && i <= 4; ++i) {
        const auto& p = entries_[i];
        prev += (prev.empty() ? "" : " / ") + p.text() + (p.result == Result::Lost ? " ×" : p.waited > 0 ? " " + std::to_string(p.waited) + "F" : "");
    }
    if (prev.empty()) return;
    UiRow n;
    n.kind = UiRow::Kind::Text;
    n.tone = UiRow::Tone::Dim;
    n.label = trf("その前: {0}", prev);
    w.rows.push_back(n);
}

}  // namespace p4im
