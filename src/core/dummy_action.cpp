#include "dummy_action.hpp"
#include "i18n.hpp"

#include <cstdio>

namespace p4im {

const char* dummyEventName(DummyEvent e) {
    switch (e) {
        case DummyEvent::Wakeup: return tr("起き上がり");
        case DummyEvent::Guard: return tr("ガード後");
        case DummyEvent::Hit: return tr("くらい後");
        case DummyEvent::Burst: return tr("即バースト");
        default: return "";
    }
}

std::string DummyTrigger::describe() const {
    if (slots.empty() && commands.empty()) return tr("なし");
    std::string s;
    bool many = slots.size() + commands.size() > 1;
    for (auto& [slot, wgt] : slots) {
        if (!s.empty()) s += " ";
        s += std::to_string(slot);
        if (many) s += ":" + std::to_string(wgt);
    }
    for (auto& [cmd, wgt] : commands) {
        if (!s.empty()) s += " ";
        s += cmd;
        if (many) s += ":" + std::to_string(wgt);
    }
    std::string when = std::to_string(chance) + "%";
    if (delayRandom > 0) when = trf("{0}・{1}～{2}F 後", when, delay, delay + delayRandom);
    else if (delay > 0) when = trf("{0}・{1}F 後", when, delay);
    return trf("{0}（{1}）", s, when);
}

std::vector<std::pair<int, int>> parseDummySlots(const std::string& text, std::string* err) {
    std::vector<std::pair<int, int>> out;
    for (auto& item : splitList(text, ',')) {
        std::string t = trim(item);
        if (t.empty()) continue;
        std::string a = t, b = "1";
        auto colon = t.find(':');
        if (colon != std::string::npos) { a = trim(t.substr(0, colon)); b = trim(t.substr(colon + 1)); }
        auto slot = parseInt(a), wgt = parseInt(b);
        if (!slot || *slot < 1 || *slot > 5 || !wgt || *wgt < 1 || *wgt > 1000) {
            if (err) *err = trf("スロットは 1〜5、重みは 1〜1000 で書いてください（{0}）", t);
            continue;
        }
        out.push_back({static_cast<int>(*slot), static_cast<int>(*wgt)});
    }
    return out;
}

std::optional<std::vector<uint16_t>> parseDummyCommand(const std::string& text, std::string* err) {
    std::string dirs, btns;
    for (char ch : text) {
        if (ch == ' ' || ch == '\t') continue;
        if (ch >= '1' && ch <= '9') {
            if (!btns.empty()) { if (err) *err = trf("方向はボタンより前に書いてください（{0}）", text); return std::nullopt; }
            dirs += ch;
        } else if ((ch >= 'A' && ch <= 'D') || (ch >= 'a' && ch <= 'd')) {
            btns += static_cast<char>(ch & ~0x20);
        } else {
            if (err) *err = trf("コマンドは 1〜9 の方向と A〜D のボタンで書いてください（{0}）", text);
            return std::nullopt;
        }
    }
    if (btns.empty()) { if (err) *err = trf("コマンドにはボタンが要ります（{0}）", text); return std::nullopt; }
    if (dirs.size() > 16) { if (err) *err = trf("コマンドが長すぎます（{0}）", text); return std::nullopt; }
    uint16_t b = 0;
    for (char ch : btns) b |= static_cast<uint16_t>(0x10 << (ch - 'A'));
    std::vector<uint16_t> out;
    for (char ch : dirs) out.push_back(static_cast<uint16_t>(ch - '0'));
    if (out.empty()) out.push_back(5);
    // ボタンを離しているフレーム。方向が 1 つだけの技（2A など）は方向を入れっぱなしにする。
    // ニュートラルに戻すと、動けるようになった瞬間がそこに当たったときに 5A になってしまう
    const uint16_t release = dirs.size() == 1 ? out.back() : uint16_t{5};
    out.back() |= b;
    out.push_back(release);
    return out;
}

std::vector<uint16_t> buildCommandFrames(const std::vector<uint16_t>& cycle, bool facingRight, size_t total) {
    static const uint16_t mirror[10] = {0, 3, 2, 1, 6, 5, 4, 9, 8, 7};
    std::vector<uint16_t> out;
    if (cycle.empty()) return out;
    out.reserve(total);
    for (size_t i = 0; i < total; ++i) {
        uint16_t v = cycle[i % cycle.size()];
        uint16_t d = v & 0x0F;
        if (!facingRight && d <= 9) v = static_cast<uint16_t>((v & 0xFFF0) | mirror[d]);
        out.push_back(v);
    }
    return out;
}

static DummyTrigger triggerFrom(const Ini& ini, const std::string& name, std::vector<std::string>* w) {
    DummyTrigger t;
    std::string err;
    t.slots = parseDummySlots(ini.get("dummy", name + "_slots"), &err);
    if (!err.empty() && w) w->push_back("[dummy] " + name + "_slots: " + err);
    for (auto& item : splitList(ini.get("dummy", name + "_commands"), ',')) {
        std::string s = trim(item), cmd = s, wt = "1";
        if (s.empty()) continue;
        auto colon = s.find(':');
        if (colon != std::string::npos) { cmd = trim(s.substr(0, colon)); wt = trim(s.substr(colon + 1)); }
        std::string cerr;
        auto parsed = parseDummyCommand(cmd, &cerr);
        auto wgt = parseInt(wt);
        if (!parsed) { if (w) w->push_back("[dummy] " + name + "_commands: " + cerr); continue; }
        if (!wgt || *wgt < 1 || *wgt > 1000) {
            if (w) w->push_back(trf("[dummy] {0}_commands: 重みは 1〜1000 です（{1}）", name, s));
            continue;
        }
        t.commands.push_back({cmd, static_cast<int>(*wgt)});
    }
    t.chance = static_cast<int>(ini.getInt("dummy", name + "_chance", 100));
    if (t.chance < 0 || t.chance > 100) {
        if (w) w->push_back(trf("[dummy] {0} は {1}〜{2} です", name + "_chance", 0, 100));
        t.chance = 100;
    }
    t.delay = static_cast<int>(ini.getInt("dummy", name + "_delay", 0));
    if (t.delay < 0 || t.delay > 120) {
        if (w) w->push_back(trf("[dummy] {0} は {1}〜{2} です", name + "_delay", 0, 120));
        t.delay = 0;
    }
    t.delayRandom = static_cast<int>(ini.getInt("dummy", name + "_delay_random", 0));
    if (t.delayRandom < 0 || t.delayRandom > 120) {
        if (w) w->push_back(trf("[dummy] {0} は {1}〜{2} です", name + "_delay_random", 0, 120));
        t.delayRandom = 0;
    }
    return t;
}

DummyConfig DummyConfig::fromIni(const Ini& ini, std::vector<std::string>* w) {
    DummyConfig c;
    c.startOn = ini.getBool("dummy", "start_on", false);
    c.player = static_cast<int>(ini.getInt("dummy", "player", 2));
    if (c.player != 1 && c.player != 2) {
        if (w) w->push_back(tr("[dummy] player は 1 か 2 です"));
        c.player = 2;
    }
    auto addr = [&](const char* key, AddrExpr& out) {
        std::string s = ini.get("dummy", key);
        if (s.empty()) return;
        out = AddrExpr::parse(s);
        if (!out.valid && w) w->push_back(trf("[{0}] {1} のアドレス式が読めません", "dummy", key));
    };
    addr("play_state", c.playState);
    addr("play_slot", c.playSlot);
    c.playValue = ini.getInt("dummy", "play_value", 3);
    if (ini.has("dummy", "start_from")) c.startFrom = ini.getIntList("dummy", "start_from");
    std::string sn = ini.get("dummy", "state_name");
    if (!sn.empty()) {
        auto v = parseInt(sn);
        if (v && *v >= 0 && *v < 0x100000) c.stateNameOffset = *v;
        else if (w) w->push_back(tr("[dummy] state_name はキャラのデータの中のオフセットです（例 0x20E0）"));
    }
    if (ini.has("dummy", "wakeup_states")) {
        c.wakeupPrefixes.clear();
        for (auto& s : splitList(ini.get("dummy", "wakeup_states"), ',')) {
            std::string t = trim(s);
            if (!t.empty()) c.wakeupPrefixes.push_back(t);
        }
    }
    c.wakeup = triggerFrom(ini, "wakeup", w);
    c.guard = triggerFrom(ini, "guard", w);
    c.hit = triggerFrom(ini, "hit", w);
    c.burst = static_cast<int>(ini.getInt("dummy", "burst_chance", 0));
    if (c.burst < 0 || c.burst > 100) {
        if (w) w->push_back(trf("[dummy] {0} は {1}〜{2} です", "burst_chance", 0, 100));
        c.burst = 0;
    }
    addr("burst_gauge", c.burstGauge);
    c.burstNeed = ini.getInt("dummy", "burst_need", 1000000);
    // "0x960:i32!=0" / "0x280->0x2B0D0:i32!=0"（ポインタの先）をカンマで並べる
    for (auto& item : splitList(ini.get("dummy", "burst_lock"), ',')) {
        std::string t = trim(item);
        if (t.empty()) continue;
        DummyConfig::Lock l;
        const size_t arrow = t.find("->");
        const auto via = arrow == std::string::npos ? std::optional<int64_t>(-1) : parseInt(trim(t.substr(0, arrow)));
        l.field = FieldSpec::parse(arrow == std::string::npos ? t : t.substr(arrow + 2));
        if (via && (arrow == std::string::npos || *via >= 0) && l.field.valid) { l.via = *via; c.burstLocks.push_back(l); }
        else if (w) w->push_back(trf("[{0}] {1} が読めません: {2}", "dummy", "burst_lock", t));
    }
    addr("record_data", c.recordData);
    c.recordStride = ini.getInt("dummy", "record_stride", 0x12D4);
    c.recordFrames = static_cast<int>(ini.getInt("dummy", "record_frames", 2400));
    c.commandSlot = static_cast<int>(ini.getInt("dummy", "command_slot", 5));
    if (c.recordFrames < 16 || c.recordFrames > 10000 || c.recordStride < 20 + 2 * c.recordFrames ||
        c.commandSlot < 1 || c.commandSlot > 5) {
        if (w) w->push_back(tr("[dummy] record_frames / record_stride / command_slot の値がおかしいため、コマンドは使いません"));
        c.recordData = AddrExpr{};
    }
    bool anyCmd = !c.wakeup.commands.empty() || !c.guard.commands.empty() || !c.hit.commands.empty() || c.burst > 0;
    if (anyCmd && !c.recordData.valid && w) w->push_back(tr("[dummy] コマンドと即バーストを使うには record_data が要ります"));
    return c;
}

bool DummyConfig::burstReady(const IMemory& mem, uint64_t chara) const {
    if (auto a = resolve(burstGauge, mem))
        if (auto v = readAs<int32_t>(mem, *a + 4 * static_cast<uint64_t>(player - 1)); v && *v < burstNeed) return false;
    for (auto& l : burstLocks) {
        uint64_t base = chara;
        if (l.via >= 0) {
            auto p = readAs<uint64_t>(mem, chara + static_cast<uint64_t>(l.via));
            if (!p || !*p) continue;
            base = *p;
        }
        if (l.field.test(mem, base).value_or(false)) return false;
    }
    return true;
}

void DummyWatcher::reset() {
    prevActionable_ = true;
    sawWake_ = sawHit_ = sawBlock_ = false;
    pending_ = DummyEvent::None;
    pendingFrames_ = 0;
}

DummyEvent DummyWatcher::step(const DummyObs& o, const DummyConfig& c) {
    if (!o.valid) { reset(); return DummyEvent::None; }
    DummyEvent fire = DummyEvent::None;

    if (pending_ != DummyEvent::None) {
        if (!o.actionable) {
            pending_ = DummyEvent::None;  // 待っている間にまた動けなくなった（取り消し）
        } else if (--pendingFrames_ <= 0) {
            fire = pending_;
            pending_ = DummyEvent::None;
        }
    }

    if (!o.actionable) {
        sawWake_ |= o.wakeupState;
        sawHit_ |= o.hitstun;
        sawBlock_ |= o.blockstun;
    } else if (!prevActionable_) {
        // 動けるようになった瞬間。直前に何があったかで場面を決める（ダウン ＞ のけぞり ＞ ガード）
        DummyEvent e = DummyEvent::None;
        if (sawWake_) e = DummyEvent::Wakeup;
        else if (sawHit_) e = DummyEvent::Hit;
        else if (sawBlock_) e = DummyEvent::Guard;
        sawWake_ = sawHit_ = sawBlock_ = false;
        const DummyTrigger* t = e == DummyEvent::Wakeup ? &c.wakeup : e == DummyEvent::Hit ? &c.hit
                              : e == DummyEvent::Guard ? &c.guard : nullptr;
        if (t && t->enabled()) {
            if (t->delay <= 0) fire = e;
            else { pending_ = e; pendingFrames_ = t->delay; }
        }
    }
    prevActionable_ = o.actionable;
    return fire;
}

std::optional<DummyChoice> pickDummyChoice(const DummyTrigger& t, std::mt19937& rng) {
    if (!t.enabled()) return std::nullopt;
    std::uniform_int_distribution<int> pct(1, 100);
    if (pct(rng) > t.chance) return std::nullopt;
    int total = 0;
    for (auto& s : t.slots) total += s.second;
    for (auto& s : t.commands) total += s.second;
    std::uniform_int_distribution<int> d(1, total);
    int r = d(rng);
    for (auto& s : t.slots) {
        r -= s.second;
        if (r <= 0) return DummyChoice{s.first, {}};
    }
    for (auto& s : t.commands) {
        r -= s.second;
        if (r <= 0) return DummyChoice{0, s.first};
    }
    return std::nullopt;
}

static const DummyTrigger* triggerOf(const DummyConfig& c, DummyEvent e) {
    switch (e) {
        case DummyEvent::Wakeup: return &c.wakeup;
        case DummyEvent::Hit: return &c.hit;
        case DummyEvent::Guard: return &c.guard;
        default: return nullptr;
    }
}

void DummyDirector::reset() {
    *this = DummyDirector{};
}

void DummyDirector::choose(const DummyTrigger* t, std::mt19937& rng) {
    choice_ = t && t->enabled() ? pickDummyChoice(*t, rng) : std::nullopt;
    delay_ = t ? t->delay : 0;
    if (t && t->delayRandom > 0) delay_ += std::uniform_int_distribution<int>(0, t->delayRandom)(rng);
}

DummyOrder DummyDirector::fire(const DummyChoice& ch, DummyEvent e, const DummyObs& o) {
    DummyOrder out;
    out.event = e;
    if (!ch.command.empty()) {
        mashing_ = true;
        mashCmd_ = ch.command;
        mashFacing_ = o.facingRight;
        mashEvent_ = e;
        afterStun_ = 0;
        out.kind = DummyOrder::StartMash;
        out.command = ch.command;
        out.facingRight = o.facingRight;
    } else {
        out.kind = DummyOrder::PlaySlot;
        out.slot = ch.slot;
    }
    return out;
}

// 投げられている間。C+D を含む入力（バーストの A+C+D など）は投げ抜けになってしまうので、流していたら止め、新しくは始めない。
// 投げが終わったら、普通の「食らった」として仕切り直す
DummyOrder DummyDirector::whileThrown() {
    DummyOrder out;
    const bool techs = bursting_ || (mashing_ && mashCmd_.find('C') != std::string::npos && mashCmd_.find('D') != std::string::npos);
    if (techs) {
        out.kind = DummyOrder::StopMash;
        out.event = bursting_ ? DummyEvent::Burst : mashEvent_;
    }
    if (techs || !mashing_) {
        clear();
        prevStun_ = sawHit_ = true;
    }
    return out;
}

DummyOrder DummyDirector::step(const DummyObs& o, const DummyConfig& c, std::mt19937& rng) {
    DummyOrder out;
    if (!o.valid) {
        bool m = mashing();
        reset();
        if (m) out.kind = DummyOrder::StopMash;
        return out;
    }
    if (o.actionable || o.ukemi) burstUsed_ = burstRolled_ = false;  // コンボが終わった
    if (o.thrown) return whileThrown();
    const bool stun = !o.actionable && (o.hitstun || o.blockstun || o.wakeupState);

    // 食らったら即バースト。のけぞりが始まった瞬間から A+C+D を入れ続け、バーストが出たら止める
    if (o.burstState) {
        const bool m = mashing();
        const DummyEvent e = bursting_ ? DummyEvent::Burst : mashEvent_;
        clear();
        burstUsed_ = true;
        if (m) { out.kind = DummyOrder::StopMash; out.event = e; out.fired = true; }
        return out;
    }
    const bool hurt = stun && o.hitstun && (!o.wakeupState || o.falling) && !o.threwOff;
    if (bursting_) {
        if (o.newHit) burstFrames_ = 0;
        if (hurt && o.burstReady && ++burstFrames_ <= c.burstWindow) return out;
        // 出せなかった（ゲージが無い、バーストできない攻撃など）。いったん「くらい後の行動」に任せて、
        // バーストできるようになるか、次の攻撃をもらったら、また試す
        bursting_ = false;
        burstGaveUp_ = o.burstReady;
        out.kind = DummyOrder::StopMash;
        out.event = DummyEvent::Burst;
        if (!stun && !o.moveStarted) {
            prevStun_ = sawHit_ = true;
            rolledFor_ = DummyEvent::Hit;
            choose(&c.hit, rng);
        }
        return out;
    }
    if (!stun) burstRolled_ = false;
    else if (hurt) {
        if (!burstRolled_) {  // 確率を決めるのは 1 コンボに 1 回
            burstRolled_ = true;
            burstGaveUp_ = false;
            burstWant_ = c.burst > 0 && c.commandsUsable() && std::uniform_int_distribution<int>(1, 100)(rng) <= c.burst;
        }
        if (o.newHit) burstGaveUp_ = false;
        if (burstWant_ && !burstUsed_ && !burstGaveUp_ && o.burstReady) {
            reset();  // ガード中などに流していた入力はやめて、バーストに切り替える
            burstRolled_ = burstWant_ = bursting_ = true;
            out.kind = DummyOrder::StartMash;
            out.event = DummyEvent::Burst;
            out.command = "ACD";
            out.facingRight = o.facingRight;
            return out;
        }
    }

    // 硬直が終わったあとの連続入力: 技が出たら止める。出ないまま時間が過ぎても止める
    if (mashing_ && afterStun_ >= 0) {
        ++afterStun_;
        if (o.moveStarted || stun || afterStun_ > 30) {
            out.kind = DummyOrder::StopMash;
            out.event = mashEvent_;
            out.fired = o.moveStarted;
            mashing_ = false;
            afterStun_ = -1;
            if (!stun) return out;
            // また硬直に入った: 止めたうえで、下で新しい硬直として扱う
            prevStun_ = false;
            rolledFor_ = DummyEvent::None;
        } else {
            return out;
        }
    }

    if (stun) {
        pending_ = DummyEvent::None;  // 待っている間にまた動けなくなった（取り消し）
        prevStun_ = true;
        sawWake_ |= o.wakeupState;
        sawHit_ |= o.hitstun;
        sawBlock_ |= o.blockstun;
        DummyEvent cur = sawWake_ ? DummyEvent::Wakeup : sawHit_ ? DummyEvent::Hit : DummyEvent::Guard;
        if (cur != rolledFor_) {
            rolledFor_ = cur;
            choose(triggerOf(c, cur), rng);
            bool wantMash = choice_ && !choice_->command.empty() && delay_ <= 0 && c.commandsUsable();
            if (wantMash) {
                bool wasMashing = mashing_;
                mashing_ = true;
                mashCmd_ = choice_->command;
                mashFacing_ = o.facingRight;
                mashEvent_ = cur;
                afterStun_ = -1;
                out.kind = DummyOrder::StartMash;
                out.event = cur;
                out.command = mashCmd_;
                out.facingRight = o.facingRight;
                (void)wasMashing;
                return out;
            }
            if (mashing_) {
                mashing_ = false;
                out.kind = DummyOrder::StopMash;
                out.event = mashEvent_;
                return out;
            }
        }
        if (mashing_ && o.facingRight != mashFacing_) {  // 向きが変わった: 左右を入れ替えて書き直す
            mashFacing_ = o.facingRight;
            out.kind = DummyOrder::StartMash;
            out.event = mashEvent_;
            out.command = mashCmd_;
            out.facingRight = o.facingRight;
        }
        return out;
    }

    if (prevStun_) {
        // 硬直が終わった（動けるようになった、または技が始まった）
        prevStun_ = false;
        sawWake_ = sawHit_ = sawBlock_ = false;
        DummyEvent e = rolledFor_;
        rolledFor_ = DummyEvent::None;
        auto ch = choice_;
        choice_.reset();
        if (mashing_) {
            if (o.moveStarted) {  // 1F 目に技が出た
                mashing_ = false;
                out.kind = DummyOrder::StopMash;
                out.event = e;
                out.fired = true;
                return out;
            }
            afterStun_ = 0;
            return out;
        }
        const DummyTrigger* t = triggerOf(c, e);
        if (!t || !t->enabled()) return out;
        if (!ch) { out.kind = DummyOrder::Skipped; out.event = e; return out; }
        if (!ch->command.empty() && !c.commandsUsable()) return out;
        if (delay_ <= 0) return fire(*ch, e, o);
        pending_ = e;
        pendingFrames_ = delay_;
        pendingChoice_ = ch;
        return out;
    }

    if (pending_ != DummyEvent::None && --pendingFrames_ <= 0) {
        DummyEvent e = pending_;
        pending_ = DummyEvent::None;
        if (pendingChoice_) return fire(*pendingChoice_, e, o);
    }
    return out;
}

std::optional<int> pickDummySlot(const DummyTrigger& t, std::mt19937& rng) {
    if (!t.enabled()) return std::nullopt;
    std::uniform_int_distribution<int> pct(1, 100);
    if (pct(rng) > t.chance) return std::nullopt;
    int total = 0;
    for (auto& s : t.slots) total += s.second;
    std::uniform_int_distribution<int> d(1, total);
    int r = d(rng);
    for (auto& s : t.slots) {
        r -= s.second;
        if (r <= 0) return s.first;
    }
    return t.slots.back().first;
}

}  // namespace p4im
