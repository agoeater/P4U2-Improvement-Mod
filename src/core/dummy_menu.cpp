#include "dummy_menu.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <cstdlib>

namespace p4im {

const std::vector<std::string>& DummyMenu::presets() {
    static const std::vector<std::string> v = {
        "", "S1", "S2", "S3", "S4", "S5",
        "5A", "5B", "5C", "5D", "2A", "2B", "2C", "2D",
        "AB", "2AB", "CD", "AC", "2AC", "BD", kReversalBurst, "ACD",  // 名前で出る（dummyMoveName）
        "236A", "236B", "236C", "236D", "214A", "214B", "214C", "214D",
        "623A", "623B", "623C", "623D", "22A", "22B", "22C", "22D",
        "236236C", "236236D", "214214C", "214214D", "6AB",
    };
    return v;
}

std::string menuActionLabel(const std::string& v, bool shadow) {
    if (v.empty()) return tr("なし");
    if (v.size() == 2 && v[0] == 'S') return trf("メモリー{0}", v[1]);
    const std::string name = dummyMoveName(v, shadow);
    return name.empty() ? v : name;
}

TriggerView TriggerView::from(const DummyTrigger& t) {
    TriggerView tv;
    std::vector<std::pair<std::string, int>> items;
    std::vector<std::pair<std::string, int>> sl, cm;
    for (auto& [s, w] : t.slots) sl.push_back({"S" + std::to_string(s), w});
    for (auto& [c, w] : t.commands) cm.push_back({c, w});
    if (t.commandsFirst) { items = cm; items.insert(items.end(), sl.begin(), sl.end()); }
    else { items = sl; items.insert(items.end(), cm.begin(), cm.end()); }
    if (!items.empty()) tv.a = items[0].first;
    if (items.size() > 1) {
        tv.b = items[1].first;
        int tot = items[0].second + items[1].second;
        tv.ratioA = tot > 0 ? (items[0].second * 100 + tot / 2) / tot : 50;
        tv.ratioA = std::clamp(tv.ratioA, 10, 90);
    }
    return tv;
}

void TriggerView::apply(DummyTrigger& t) const {
    t.slots.clear();
    t.commands.clear();
    auto isSlot = [](const std::string& v) { return v.size() == 2 && v[0] == 'S'; };
    t.commandsFirst = !a.empty() && !isSlot(a);
    auto add = [&](const std::string& v, int w) {
        if (v.empty() || w <= 0) return;
        if (v.size() == 2 && v[0] == 'S') t.slots.push_back({v[1] - '0', w});
        else t.commands.push_back({v, w});
    };
    if (!a.empty() && !b.empty() && a != b) {
        add(a, ratioA);
        add(b, 100 - ratioA);
    } else {
        add(a.empty() ? b : a, 1);
    }
}

static DummyTrigger& trig(DummyConfig& c, int i) { return i == 0 ? c.wakeup : i == 1 ? c.guard : c.hit; }
static const DummyTrigger& trig(const DummyConfig& c, int i) { return i == 0 ? c.wakeup : i == 1 ? c.guard : c.hit; }
static const char* kTrigName[3] = {N_("起き上がり"), N_("ガード後"), N_("くらい後")};
static const char* kTrigKey[3] = {"wakeup", "guard", "hit"};

bool DummyMenu::adjust(int dir, DummyConfig& cfg, bool& dummyOn) {
    if (row_ == 0) { dummyOn = !dummyOn; return true; }
    int ti = (row_ - 1) / kFields, field = (row_ - 1) % kFields;
    DummyTrigger& t = trig(cfg, ti);
    TriggerView tv = TriggerView::from(t);
    if (field == 0 || field == 1) {
        std::string& v = field == 0 ? tv.a : tv.b;
        const auto& p = presets();
        auto it = std::find(p.begin(), p.end(), v);
        int idx = it == p.end() ? 0 : static_cast<int>(it - p.begin());
        int n = static_cast<int>(p.size());
        idx = ((idx + dir) % n + n) % n;
        v = p[idx];
        if (field == 0 && v.empty() && !tv.b.empty()) { /* a を「なし」にすると b だけが残る */ }
        tv.apply(t);
    } else if (field == 2) {
        if (tv.a.empty() || tv.b.empty()) return false;
        tv.ratioA = std::clamp(tv.ratioA + dir * 10, 10, 90);
        tv.apply(t);
    } else if (field == 3) {
        t.chance = std::clamp(t.chance + dir * 10, 0, 100);
    } else {
        int& d = field == 4 ? t.delay : t.delayRandom;
        d = std::clamp(d + dir, 0, 120);
    }
    return true;
}

bool DummyMenu::resetRow(DummyConfig& cfg) {
    auto clear = [](DummyTrigger& t) {
        const bool had = !t.slots.empty() || !t.commands.empty();
        t.slots.clear();
        t.commands.clear();
        return had;
    };
    if (row_ == 0) {
        bool any = false;
        for (int i = 0; i < 3; ++i) any |= clear(trig(cfg, i));
        return any;
    }
    const int field = (row_ - 1) % kFields;
    DummyTrigger& t = trig(cfg, (row_ - 1) / kFields);
    if (field <= 2) {
        TriggerView tv = TriggerView::from(t);
        if (field == 2) {
            if (tv.a.empty() || tv.b.empty() || tv.ratioA == 50) return false;
            tv.ratioA = 50;
        } else {
            std::string& v = field == 0 ? tv.a : tv.b;
            if (v.empty()) return false;
            v.clear();
        }
        tv.apply(t);
        return true;
    }
    int& v = field == 3 ? t.chance : field == 4 ? t.delay : t.delayRandom;
    const int def = field == 3 ? 100 : 0;
    if (v == def) return false;
    v = def;
    return true;
}

void DummyMenu::addButton(char ch) {
    const size_t at = std::min(buf_.find_first_of("ABCD"), buf_.size());
    if (buf_.find(ch) != std::string::npos) return;
    buf_ += ch;
    std::sort(buf_.begin() + static_cast<std::ptrdiff_t>(at), buf_.end());
}

bool DummyMenu::commit(DummyConfig& cfg) {
    if (buf_.empty() || !parseDummyCommand(buf_, nullptr)) return false;  // 正しいコマンドになるまで決定しない
    DummyTrigger& t = trig(cfg, (row_ - 1) / kFields);
    TriggerView tv = TriggerView::from(t);
    ((row_ - 1) % kFields == 0 ? tv.a : tv.b) = buf_;
    tv.apply(t);
    editing_ = false;
    return true;
}

// ゲームの入力の方向（上 1・右 2・下 4・左 8）をテンキーの数字にする
static int padDir(uint32_t g) {
    const int x = ((g >> 1) & 1) - ((g >> 3) & 1), y = (g & 1) - ((g >> 2) & 1);
    return 5 + x + 3 * y;
}

bool DummyMenu::capture(uint32_t g, DummyConfig& cfg) {
    // 12 番のビットからの並び（ゲームのボタン設定の項目の順）
    static const char* const kButtons[10] = {"A", "B", "C", "D", "AC", "BD", "AB", "CD", "ABC", "ACD"};
    constexpr uint32_t kAny = 0x3FF000, kSelect = 0x2000000;
    if (!editing_) return false;
    const uint32_t prev = padPrev_, edge = g & ~prev;
    padPrev_ = g;
    if (prev == ~0u) return false;
    if (edge & kSelect) {
        if (buf_.empty()) editing_ = false;
        buf_.clear();
        pressing_ = false;
        return false;
    }
    const int dir = padDir(g);
    if (dir != 5 && dir != padDir(prev) && buf_.size() < 16 && buf_.find_first_of("ABCD") == std::string::npos)
        buf_ += static_cast<char>('0' + dir);
    for (int i = 0; i < 10; ++i) {
        if (!(edge & (0x1000u << i))) continue;
        pressing_ = true;
        for (const char* p = kButtons[i]; *p; ++p) addButton(*p);
    }
    if (!pressing_ || (g & kAny)) return false;
    pressing_ = false;
    return commit(cfg);  // 全部離した
}

bool DummyMenu::handle(MenuKey k, DummyConfig& cfg, bool& dummyOn) {
    if (k == MenuKey::Toggle) {
        if (open_) close();
        else { open_ = true; editing_ = false; }
        return false;
    }
    if (!open_) return false;
    if (editing_) {
        switch (k) {
            case MenuKey::K0: editing_ = false; return false;  // やめる
            case MenuKey::Dot: case MenuKey::Backspace:
                if (buf_.empty()) editing_ = false;  // 消すものが無ければやめる
                else buf_.pop_back();
                return false;
            case MenuKey::BtnA: case MenuKey::BtnB: case MenuKey::BtnC: case MenuKey::BtnD:
                addButton(static_cast<char>('A' + (static_cast<int>(k) - static_cast<int>(MenuKey::BtnA))));
                return false;
            case MenuKey::Enter: return commit(cfg);
            default: {
                int d = static_cast<int>(k) - static_cast<int>(MenuKey::K0);
                if (d >= 1 && d <= 9) {
                    // ボタンのあとに方向は書けない
                    bool hasBtn = buf_.find_first_of("ABCD") != std::string::npos;
                    if (!hasBtn && buf_.size() < 16) buf_ += static_cast<char>('0' + d);
                }
                return false;
            }
        }
    }
    switch (k) {
        case MenuKey::K8: case MenuKey::Up: row_ = (row_ + rowCount() - 1) % rowCount(); return false;
        case MenuKey::K2: case MenuKey::Down: row_ = (row_ + 1) % rowCount(); return false;
        case MenuKey::K4: case MenuKey::Left: return adjust(-1, cfg, dummyOn);
        case MenuKey::K6: case MenuKey::Right: return adjust(+1, cfg, dummyOn);
        case MenuKey::K7: return adjust(-10, cfg, dummyOn);
        case MenuKey::K9: return adjust(+10, cfg, dummyOn);
        case MenuKey::K0: close(); return false;
        case MenuKey::Backspace: return resetRow(cfg);
        case MenuKey::K5: case MenuKey::Enter: {
            if (row_ == 0) { dummyOn = !dummyOn; return true; }
            int field = (row_ - 1) % kFields;
            if (field == 0 || field == 1) {
                if (!cfg.commandsUsable()) return false;
                editing_ = true;
                pressing_ = false;
                padPrev_ = ~0u;
                buf_.clear();
            }
            return false;
        }
        default: return false;
    }
}

UiWindow DummyMenu::window(const DummyConfig& cfg, bool dummyOn) const {
    UiWindow w;
    w.title = tr("ダミーの行動");
    w.caption = tr("変えるとすぐ保存されます");
    int r = 0;
    auto field = [&](const char* label, std::string value, int percent = -1, bool enabled = true) -> UiRow& {
        UiRow f;
        f.kind = UiRow::Kind::Field;
        f.label = label;
        f.value = std::move(value);
        f.percent = percent;
        f.enabled = enabled;
        f.selected = r++ == row_;
        w.rows.push_back(f);
        return w.rows.back();
    };
    {
        UiRow& f = field(tr("ダミーの行動"), dummyOn ? tr("オン") : tr("オフ"));
        f.tone = dummyOn ? UiRow::Tone::Good : UiRow::Tone::Dim;
        if (!dummyOn) f.sub = tr("今は動きません");
    }
    for (int ti = 0; ti < 3; ++ti) {
        const DummyTrigger& t = trig(cfg, ti);
        const TriggerView tv = TriggerView::from(t);
        UiRow s;
        s.kind = UiRow::Kind::Section;
        s.label = tr(kTrigName[ti]);
        w.rows.push_back(s);
        auto action = [&](const char* label, const std::string& v) {
            const bool typing = editing_ && r == row_;
            UiRow& f = field(label, typing ? buf_ + "_" : menuActionLabel(v, cfg.shadow));
            if (!typing && !dummyMoveName(v).empty()) f.sub = v == kReversalBurst ? "ACD" : v;  // 名前の横に、小さくコマンドも出す
            if (typing) {
                f.tone = UiRow::Tone::Accent;
                f.sub = tr("入力中");
                f.note = tr("右向きのつもりで、技を出すように入れてください");
            }
        };
        action(tr("行動 1"), tv.a);
        action(tr("行動 2"), tv.b);
        if (!tv.a.empty() && !tv.b.empty())
            field(tr("割合"), std::to_string(tv.ratioA) + "% : " + std::to_string(100 - tv.ratioA) + "%", tv.ratioA);
        else
            field(tr("割合"), tr("行動 2 を選ぶと使えます"), -1, false);
        const bool onlyReversal = t.slots.empty() && t.commands.size() == 1 && t.commands[0].first == kReversalBurst;
        field(tr("出す確率"), std::to_string(t.chance) + "%", t.chance);
        field(tr("遅らせる"), std::to_string(t.delay) + "F").sub =
            onlyReversal ? (ti == 0 ? tr("起き始めから") : ti == 1 ? tr("ガードしてから") : t.delay == 0 && t.delayRandom == 0 ? tr("食らった瞬間") : tr("食らってから")) : t.delay == 0 && t.delayRandom == 0 ? tr("リバーサル") : "";
        UiRow& rd = field(tr("ばらつき"), t.delayRandom == 0 ? tr("なし") : trf("＋0～{0}F", t.delayRandom));
        if (t.delayRandom > 0) rd.sub = trf("{0}～{1}F", t.delay, t.delay + t.delayRandom);
    }
    if (!cfg.commandsUsable()) {
        UiRow n;
        n.kind = UiRow::Kind::Text;
        n.tone = UiRow::Tone::Warn;
        n.label = tr("record_data が未設定のため、コマンドは選べません（メモリーだけ）");
        w.rows.push_back(n);
    }
    if (editing_) {
        w.hints = {{tr("レバー / テンキー"), tr("方向")}, {tr("ボタン / A B C D キー"), "A B C D"}, {tr("離す / Enter"), tr("決定")}};
        if (buf_.empty()) w.hints.push_back({"SELECT / Esc", tr("やめる")});
        else { w.hints.push_back({"SELECT / Backspace", tr("消す")}); w.hints.push_back({"Esc", tr("やめる")}); }
    } else
        w.hints = {{"↑↓", tr("選ぶ")}, {"←→", tr("変える")}, {"A / Enter", tr("技を入力・切り替え")}, {"B / Backspace", row_ == 0 ? tr("全部なしにする") : (row_ - 1) % kFields < 2 ? tr("なしにする") : tr("初期値に戻す")},
                   {"START / Esc", tr("閉じる")}, {tr("C・D / テンキー7・9"), tr("大きく変える")}, {"SELECT", tr("キャラ・ステージへ")}};
    return w;
}

std::vector<std::pair<std::string, std::string>> DummyMenu::iniValues(const DummyConfig& cfg) {
    std::vector<std::pair<std::string, std::string>> out;
    for (int ti = 0; ti < 3; ++ti) {
        const DummyTrigger& t = trig(cfg, ti);
        std::string slots, cmds;
        for (auto& [s, w] : t.slots) slots += (slots.empty() ? "" : ", ") + std::to_string(s) + ":" + std::to_string(w);
        for (auto& [c, w] : t.commands) cmds += (cmds.empty() ? "" : ", ") + c + ":" + std::to_string(w);
        std::string k = kTrigKey[ti];
        out.push_back({k + "_slots", slots});
        out.push_back({k + "_commands", cmds});
        out.push_back({k + "_chance", std::to_string(t.chance)});
        out.push_back({k + "_delay", std::to_string(t.delay)});
        out.push_back({k + "_delay_random", std::to_string(t.delayRandom)});
    }
    if (cfg.oldBurst) out.push_back({"burst_chance", "0"});  // くらい後の行動に移した
    return out;
}

}  // namespace p4im
