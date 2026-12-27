#include "controller.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <utility>
#include <cstdio>
#include <cstring>

namespace p4im {

static uint32_t colorFrom(const Ini& ini, const std::string& key, uint32_t def) {
    std::string s = ini.get("colors", key);
    if (s.empty()) return def;
    auto v = parseInt("0x" + s);
    return v ? static_cast<uint32_t>(*v) : def;
}

Settings Settings::fromIni(const Ini& ini, std::vector<std::string>* w) {
    Settings s;
    auto& m = s.gate.modes;
    m.training = ini.getIntList("mode", "training");
    m.replay = ini.getIntList("mode", "replay");
    m.offlineVersus = ini.getIntList("mode", "offline_versus");
    m.offlineOther = ini.getIntList("mode", "offline_other");
    m.online = ini.getIntList("mode", "online");
    m.menu = ini.getIntList("mode", "menu");
    for (auto c : m.conflicts())
        if (w) w->push_back(trf("[mode] の値 {0} が二つ以上の一覧に入っています（不明として扱います）", c));
    std::string err;
    auto allowed = parseOverlayAllowed(ini.get("mode", "overlay_allowed", "training,replay,offline_versus"), &err);
    if (!err.empty()) {
        if (w) w->push_back(trf("[mode] overlay_allowed: {0}（トレーニングのみにします）", err));
        allowed = {ModeCategory::Training};
    }
    s.gate.overlayAllowed = allowed;
    s.gate.debounceFrames = static_cast<int>(ini.getInt("mode", "debounce_frames", 30));

    auto& p = s.proj;
    p.posScale = ini.getDouble("hitbox", "pos_scale", 1);
    p.boxScale = ini.getDouble("hitbox", "box_scale", 1);
    p.pixelsPerUnit = ini.getDouble("hitbox", "pixels_per_unit", 1);
    p.baseWidth = ini.getDouble("hitbox", "base_width", 1920);
    p.groundY = ini.getDouble("hitbox", "ground_y", 0.85);
    p.offsetX = ini.getDouble("hitbox", "offset_x", 0);
    p.offsetY = ini.getDouble("hitbox", "offset_y", 0);
    p.boxYDown = ini.getBool("hitbox", "box_y_down", false);
    p.flipWhenFacingLeft = ini.getBool("hitbox", "flip_when_facing_left", true);
    p.boxesFaceLeft = ini.getBool("hitbox", "boxes_face_left", false);
    auto& bf = s.boxes;
    bf.hurt = ini.getBool("hitbox", "show_hurt", true);
    bf.hit = ini.getBool("hitbox", "show_hit", true);
    bf.push = ini.getBool("hitbox", "show_push", true);
    bf.throwRange = ini.getBool("hitbox", "show_throw", bf.push);  // v18 までは show_push が両方の設定だった
    bf.origin = ini.getBool("hitbox", "show_origin", true);
    bf.side[0] = ini.getBool("hitbox", "show_1p", true);
    bf.side[1] = ini.getBool("hitbox", "show_2p", true);
    p.cameraYFollows = ini.getBool("hitbox", "camera_y_follows", true);

    s.colors.hurt = colorFrom(ini, "hurt_fill", s.colors.hurt);
    s.colors.hurtEdge = colorFrom(ini, "hurt_edge", s.colors.hurtEdge);
    s.colors.hit = colorFrom(ini, "hit_fill", s.colors.hit);
    s.colors.hitEdge = colorFrom(ini, "hit_edge", s.colors.hitEdge);
    s.colors.origin = colorFrom(ini, "origin", s.colors.origin);
    s.colors.invuln = colorFrom(ini, "invuln_fill", s.colors.invuln);
    s.colors.invulnEdge = colorFrom(ini, "invuln_edge", s.colors.invulnEdge);
    s.colors.point = colorFrom(ini, "point_fill", s.colors.point);
    s.colors.pointEdge = colorFrom(ini, "point_edge", s.colors.pointEdge);
    s.colors.push = colorFrom(ini, "push_fill", s.colors.push);
    s.colors.pushEdge = colorFrom(ini, "push_edge", s.colors.pushEdge);
    s.colors.part = colorFrom(ini, "part_fill", s.colors.part);
    s.colors.partEdge = colorFrom(ini, "part_edge", s.colors.partEdge);
    s.colors.pushInv = colorFrom(ini, "push_invuln_edge", s.colors.pushInv);
    s.colors.throwFill = colorFrom(ini, "throw_fill", s.colors.throwFill);
    s.colors.throwEdge = colorFrom(ini, "throw_edge", s.colors.throwEdge);
    s.colors.line = static_cast<int>(std::clamp<int64_t>(ini.getInt("hitbox", "line", s.colors.line), 1, 10));
    s.colors.fill = static_cast<int>(std::clamp<int64_t>(ini.getInt("hitbox", "fill", s.colors.fill), 0, 200));

    s.netHz = ini.getDouble("net", "sample_hz", 10);
    if (s.netHz <= 0 || s.netHz > 60) s.netHz = 10;
    s.netHistorySec = ini.getDouble("net", "history_sec", 60);
    s.online = OnlineConfig::fromIni(ini, w);
    s.calibStepPx = ini.getDouble("hitbox", "calib_step_px", 2);
    s.calibStepScale = ini.getDouble("hitbox", "calib_step_scale", 0.01);
    s.dummy = DummyConfig::fromIni(ini, w);
    s.scene = SceneConfig::fromIni(ini);
    s.tools = ToolsConfig::fromIni(ini, w);
    s.input = InputLogConfig::fromIni(ini, w);
    s.replay = ReplayConfig::fromIni(ini, w);
    s.color = ColorConfig::fromIni(ini, w);
    const std::string vs = ini.get("graphics", "vsync");
    s.update.check = ini.getBool("update", "check", true);
    s.update.skip = trim(ini.get("update", "skip"));
    s.graphics.vsync = vs == "on" ? 1 : vs == "off" ? 0 : -1;
    return s;
}

Controller::Controller(Settings s, GameLayout layout)
    : s_(std::move(s)), reader_(std::move(layout)), gate_(s_.gate),
      net_(s_.netHistorySec), online_(s_.online), flow_(s_.online), meter_(120), scene_(s_.scene), dummyOn_(s_.dummy.startOn) { view_.netGraph = s_.online.graph; rank_.setPick(RankPick::parse(s_.online.rankPick)); }

void Controller::tick(const IMemory& mem, double now, double sw, double sh, IMemoryWriter* writer) {
    // 1) 判定は読まずに、モードや戦績などだけ読む
    frame_ = reader_.read(mem, false);
    online_.tick(mem, now, net_, s_.netHz);
    flow_.tick(mem, now, online_.clock(), pressed_);
    stages_.mark(N_("ゲームの値を読む"));

    GateInputs gi;
    gi.modeRaw = frame_.modeRaw;
    gi.onlineFlagConfigured = frame_.onlineFlagConfigured;
    gi.onlineFlag = frame_.onlineFlag;
    gi.netValueLooksActive = online_.connected();
    perm_ = gate_.update(gi);

    // 対戦カードのスキップ（書き込みの条件は SceneControl が自分で確かめる）
    scene_.tick(mem, writer, pressed_);
    const bool pressed = std::exchange(pressed_, false);
    quickReady_ = scene_.quickReady(mem, perm_);
    if (scene_.menuOpen() && !(scene_.quick() ? quickReady_ : perm_.trainingWrites && scene_.inBattle(mem))) scene_.closeMenu();
    // 場面が変わったら閉じる（対戦が始まったのに操作を取られたまま、にならないように）
    if (toolsOpen_ && (!canOpenTools() || perm_.category != toolsCat_ || online_.battle() != toolsBattle_)) closeTools();
    tickUpdate(mem);
    tickBgmList(mem);
    ownerSide_ = 0;
    if (perm_.category == ModeCategory::Training && s_.tools.ownerSide.valid)
        if (auto a = resolve(s_.tools.ownerSide, mem)) ownerSide_ = readAs<int32_t>(mem, *a).value_or(0) == 1 ? 1 : 0;
    tickTools(mem, writer);
    tickHud(mem, writer);
    stages_.mark(N_("場面とツール"));
    tickShare(mem, now, writer);
    login_.tick(mem, s_.online.match, s_.online.autoLogin && s_.tools.enabled, scene_.atMainMenu(mem, perm_), now);
    tickRank(mem, now, pressed, writer);
    joins_.tick(mem, s_.online.session, s_.online.joinNotice && s_.tools.enabled && online_.playerMatch(), now);
    mods_.tick(mem, s_.online.session, s_.online.match, s_.online.roomMods && s_.tools.enabled && s_.online.configured(), now, roomNet_, share_.connected() ? online_.link().other : 0);
    joins_.mark([&](uint64_t id) { return mods_.has(id); });
    stages_.mark(N_("共有と部屋"));
    tickColors(mem, writer);
    stages_.mark(N_("自作カラー"));
    tickOnlineBgm(now);
    tickKeepBgm();

    // 2) 試合の始まり（両キャラが読めるようになった瞬間）
    const bool both = frame_.players[0].valid && frame_.players[1].valid;
    if (both && !inMatch_) {
        net_.startMatch();
        meter_.clear();
        damage_.reset();
        lastFrameCounter_.reset();
        combo_.reset();
        inputLog_.clear();
        for (auto& st : states_) st.clear();  // 前の試合の状態は使えない
        clearReplay();
    }
    inMatch_ = both;

    rects_.clear();
    origins_.clear();
    if (!perm_.overlay) { clearReplay(); dummyAbandon(); menu_.close(); stillTicks_ = 0; return; }  // ここから先はオフラインで確定しているときだけ

    // 3) 判定まで読む
    frame_ = reader_.read(mem, true);
    if (!frame_.players[0].valid || !frame_.players[1].valid) { clearReplay(); dummyAbandon(); stillTicks_ = 0; return; }

    // ゲームのフレームが進んだときだけメーターを進める
    bool advanced = true;
    if (frame_.frameCounter) {
        advanced = !lastFrameCounter_ || *frame_.frameCounter != *lastFrameCounter_;
        lastFrameCounter_ = frame_.frameCounter;
    }
    stillTicks_ = advanced ? 0 : stillTicks_ + 1;
    if (advanced && !anyMenuOpen()) scene_.closeMenu();  // 試合が進んだら、選びかけの内容は忘れる
    if (advanced) tickQuick(mem, writer);
    if (advanced) {
        meter_.push(frame_.players[0].frame, frame_.players[1].frame);
        const auto& taker = frame_.players[ownerSide_ ? 0 : 1];
        damage_.push(taker.hp, taker.frame.actionable);
        for (int p : {0, 1})  // 食らっている側の補正。コンボが終わっても直前の値を残す
            if (frame_.players[p].frame.hitstun && frame_.players[p].combo) { combo_ = frame_.players[p].combo; comboTaker_ = p; comboAwake_ = frame_.players[p].awake; }
    }
    if (advanced && s_.input.show && s_.input.configured())
        if (auto o = InputLog::read(mem, frame_.players[ownerSide_ ? 2 - s_.input.player : s_.input.player - 1].base, s_.input)) inputLog_.push(*o);
    tickDummy(mem, advanced, writer);
    tickReplay(mem, advanced, writer);

    if (view_.hitboxes && frame_.camera) {
        for (int p = 0; p < 2; ++p) {
            auto r = projectBoxes(frame_.players[p].snap, p, *frame_.camera, s_.proj, sw, sh);
            rects_.insert(rects_.end(), r.begin(), r.end());
            float ox, oy;
            projectPoint(frame_.players[p].snap.posX * s_.proj.posScale,
                         frame_.players[p].snap.posY * s_.proj.posScale, *frame_.camera, s_.proj, sw, sh, &ox, &oy);
            if (s_.boxes.origin && s_.boxes.side[p]) origins_.push_back({ox, oy});
        }
        for (auto& e : frame_.entities) {
            auto r = projectBoxes(e, e.owner, *frame_.camera, s_.proj, sw, sh);
            rects_.insert(rects_.end(), r.begin(), r.end());
        }
        rects_.erase(std::remove_if(rects_.begin(), rects_.end(), [&](const ScreenRect& r) { return !s_.boxes.shows(r); }), rects_.end());
        rects_ = clipToScreen(rects_, sw, sh);
        layerBoxes(rects_);
    }
}

bool Controller::dummyStartPlay(const IMemory& mem, IMemoryWriter* writer, int slot, bool force) {
    const auto& c = s_.dummy;
    auto stAddr = resolve(c.playState, mem), slAddr = resolve(c.playSlot, mem);
    if (!stAddr || !slAddr) return false;
    auto cur = readAs<int32_t>(mem, *stAddr);
    if (!cur) return false;
    bool ok = false;
    for (auto v : c.startFrom) ok |= (v == *cur);
    if (!ok) { dummyLast_ = tr("録画中などのため再生しませんでした"); return false; }
    (void)force;
    int32_t slotIndex = slot - 1, play = static_cast<int32_t>(c.playValue);
    return writer->write(*slAddr, &slotIndex, 4) && writer->write(*stAddr, &play, 4);
}

bool Controller::dummyStartMash(const IMemory& mem, IMemoryWriter* writer, const std::string& cmd, bool facingRight) {
    const auto& c = s_.dummy;
    auto cycle = parseDummyCommand(cmd, nullptr);
    auto data = resolve(c.recordData, mem);
    if (!cycle || !data) return false;
    const uint64_t slotAddr = *data + static_cast<uint64_t>(c.recordStride) * static_cast<uint64_t>(c.commandSlot - 1);
    const size_t bytes = 20 + 2 * static_cast<size_t>(c.recordFrames);
    if (dummyBackup_.empty() || dummyBackupAddr_ != slotAddr) {
        std::vector<uint8_t> b(bytes);
        if (!mem.read(slotAddr, b.data(), bytes)) return false;
        dummyBackup_ = std::move(b);
        dummyBackupAddr_ = slotAddr;
    }
    auto frames = buildCommandFrames(*cycle, facingRight, static_cast<size_t>(c.recordFrames - 1));
    std::vector<uint8_t> buf(20 + 2 * frames.size());
    std::memcpy(buf.data(), dummyBackup_.data(), 16);  // 先頭 16 バイトは元のまま、+16 がフレーム数
    int32_t n = static_cast<int32_t>(frames.size());
    std::memcpy(buf.data() + 16, &n, 4);
    std::memcpy(buf.data() + 20, frames.data(), 2 * frames.size());
    if (!writer->writeBulk(slotAddr, buf.data(), buf.size())) return false;
    if (!dummyStartPlay(mem, writer, c.commandSlot, true)) return false;
    dummyMashLive_ = true;
    return true;
}

void Controller::dummyStopMash(const IMemory& mem, IMemoryWriter* writer) {
    const auto& c = s_.dummy;
    if (dummyMashLive_) {
        auto stAddr = resolve(c.playState, mem);
        if (stAddr) {
            auto cur = readAs<int32_t>(mem, *stAddr);
            int32_t zero = 0;
            if (cur && *cur == static_cast<int32_t>(c.playValue)) writer->write(*stAddr, &zero, 4);
        }
        dummyMashLive_ = false;
    }
    if (!dummyBackup_.empty()) {
        writer->writeBulk(dummyBackupAddr_, dummyBackup_.data(), dummyBackup_.size());
        dummyBackup_.clear();
    }
}

void Controller::tickDummy(const IMemory& mem, bool advanced, IMemoryWriter* writer) {
    if (const auto& d = frame_.players[dummyIndex()]; d.valid) s_.dummy.shadow = d.shadow;
    const auto& c = s_.dummy;
    // トレーニングで確定していて、オンで、設定がそろっているときだけ
    const bool canWrite = perm_.trainingWrites && perm_.category == ModeCategory::Training && writer;
    if (dummyRestart_ && canWrite) {  // メニューで設定が変わった: 流している入力を止めてやり直す
        dummyStopMash(mem, writer);
        dummyAbandon();
    }
    if (canWrite) dummyRestart_ = false;
    if (!dummyOn_ || !c.configured() || !canWrite) {
        if (canWrite && (dummyMashLive_ || !dummyBackup_.empty())) dummyStopMash(mem, writer);
        dummyAbandon();
        return;
    }
    if (!advanced) return;
    const auto& ps = frame_.players[dummyIndex()];
    DummyObs o;
    o.valid = ps.valid && ps.frameFlagsKnown;
    o.actionable = ps.frame.actionable;
    o.hitstun = ps.frame.hitstun;
    o.blockstun = ps.frame.blockstun;
    o.facingRight = ps.snap.facingRight;
    bool nameKnown = false, commonAct = false, burst = false;
    if (o.valid && c.stateNameOffset >= 0) {
        char name[33] = {};
        if (mem.read(ps.base + static_cast<uint64_t>(c.stateNameOffset), name, 32)) {
            std::string n(name);
            nameKnown = !n.empty();
            commonAct = n.compare(0, 6, "CmnAct") == 0;
            burst = n.compare(0, 3, "Cmn") == 0 && (n.find("Burst") != std::string::npos || n.find("HeatUp") != std::string::npos);  // HeatUp = シャドウ暴走
            o.ukemi = n.compare(0, 11, "CmnActUkemi") == 0;
            o.falling = n.compare(0, 10, "CmnActDown") == 0 && n.find("Sleep") == std::string::npos && n.find("GetUp") == std::string::npos;
            o.thrown = commonAct && n.find("LockWait") != std::string::npos;
            o.jumping = n.compare(0, 12, "CmnActJumpEx") == 0;
            if (n == "CmnActSurinuke") commonAct = false;  // クイックエスケープ。技と同じに扱う
            o.threwOff = commonAct && n.find("LockReject") != std::string::npos;
            o.rising = o.ukemi || n.find("GetUp") != std::string::npos;
            for (auto& pre : c.wakeupPrefixes)
                if (!pre.empty() && n.compare(0, pre.size(), pre) == 0) o.wakeupState = true;
        }
    }
    o.burstState = burst;
    o.burstReady = !o.valid || !c.usesBurst() || c.burstReady(mem, ps.base, o.hitstun);
    for (auto& f : c.burstReversal) o.reversal |= o.valid && f.test(mem, ps.base).value_or(false);
    o.newHit = ps.hp && dummyHp_ && *ps.hp < *dummyHp_;
    dummyHp_ = ps.hp;
    o.moveStarted = nameKnown && !commonAct && !o.actionable && !o.hitstun && !o.blockstun && !o.wakeupState;

    DummyOrder ord = dummyDir_.step(o, c, rng_);
    const std::string ev = dummyEventName(ord.event);
    auto moveText = [&](const std::string& cmd) {
        const std::string name = dummyMoveName(cmd, c.shadow);
        return name.empty() ? cmd : name;
    };
    switch (ord.kind) {
        case DummyOrder::PlaySlot:
            if (dummyStartPlay(mem, writer, ord.slot, false)) {
                ++dummyFired_;
                dummyLast_ = trf("{0} → メモリー{1}", ev, ord.slot);
            }
            break;
        case DummyOrder::StartMash:
            if (dummyStartMash(mem, writer, ord.command, ord.facingRight)) {
                dummyMashText_ = ev + " → " + moveText(ord.command);
                dummyLast_ = trf("{0}（入力中）", dummyMashText_);
            } else {
                dummyDir_.reset();
                dummyStopMash(mem, writer);
            }
            break;
        case DummyOrder::StopMash:
            dummyStopMash(mem, writer);
            if (ord.fired) {
                ++dummyFired_;
                dummyLast_ = dummyMashText_;
            } else if (!dummyMashText_.empty()) {
                dummyLast_ = trf("{0}（出せませんでした）", dummyMashText_);
            }
            break;
        case DummyOrder::Skipped:
            dummyLast_ = ord.command.empty() ? trf("{0}：今回は出さない（確率）", ev) : trf("{0}（出せませんでした）", ev + " → " + moveText(ord.command));
            break;
        default: break;
    }
    // 連続入力の途中でゲームが再生を止めたら（被弾など）、もう一度始める
    if (dummyDir_.mashing() && dummyMashLive_ && ord.kind == DummyOrder::None) {
        auto stAddr = resolve(c.playState, mem);
        auto cur = stAddr ? readAs<int32_t>(mem, *stAddr) : std::nullopt;
        if (cur && *cur != static_cast<int32_t>(c.playValue)) dummyStartPlay(mem, writer, c.commandSlot, true);
    }
}

bool Controller::onMenuKey(MenuKey k) {
    if (!menu_.open()) return false;
    bool wasOn = dummyOn_;
    if (menu_.handle(k, s_.dummy, dummyOn_)) menuChanged(wasOn);
    return true;
}

void Controller::menuChanged(bool wasOn) {
    dummyRestart_ = true;
    if (wasOn == dummyOn_) pendingIni_ = DummyMenu::iniValues(s_.dummy);
    message_ = dummyOn_ ? tr("ダミーの行動: オン") : tr("ダミーの行動: オフ");
}

void Controller::onMenuPad(uint32_t gameBits) {
    if (menu_.capture(gameBits, s_.dummy)) menuChanged(dummyOn_);
}

void Controller::openDummyMenu() {
    bool dummy = false;
    updateOpen_ = false;
    rank_.close();
    scene_.hideMenu();
    closeTools();
    lastMenu_ = Menu::Dummy;
    if (!menu_.open()) menu_.handle(MenuKey::Toggle, s_.dummy, dummy);
}

void Controller::toggleCharMenu(const IMemory& mem) {
    if (rematch_.open()) return;
    if (scene_.menuOpen()) { scene_.closeMenu(); return; }
    if (rank_.running()) return;
    if (rank_.atRankMenu()) {  // ランクマッチのメニューでは、登録するキャラの画面
        if (rank_.open()) { rank_.close(); return; }
        openRank();
        lastMenu_ = Menu::Chara;
        return;
    }
    menu_.close();
    rank_.close();
    updateOpen_ = false;
    closeTools();
    std::vector<std::pair<int, std::string>> files;
    if (bgmUsable_) {
        music_.refresh();
        for (int id : music_.ids()) files.push_back({id, music_.title(id)});
    }
    scene_.setFiles(std::move(files), bgmUsable_ ? trainSong() : -1);
    if (scene_.openMenu(mem, perm_)) lastMenu_ = Menu::Chara;
    else message_ = scene_.message();
}

void Controller::switchMenu(const IMemory& mem) {
    if (updateOpen_) return;
    if (rank_.open()) { openTools(mem); return; }
    if (toolsOpen_ && (editor_.open() || padPage_ || colorPage_ || hitPage_ || trainPage_)) {  // 下のページからは、ツールの画面に戻る
        editor_.cancel();
        padPage_ = colorPage_ = hitPage_ = trainPage_ = false;
        padAssign_ = -1;
        return;
    }
    // 閉じていれば最後に使ったもの、開いていれば次のもの。開けないものは飛ばす
    int m = static_cast<int>(scene_.menuOpen() ? Menu::Chara : menu_.open() ? Menu::Dummy : toolsOpen_ ? Menu::Tools : lastMenu_);
    if (anyMenuOpen()) m = (m + 1) % 3;
    for (int i = 0; i < 3; ++i, m = (m + 1) % 3) {
        if (m == static_cast<int>(Menu::Dummy) && canOpenDummyMenu() && !perm_.replayWrites) { if (!menu_.open()) openDummyMenu(); return; }
        if (m == static_cast<int>(Menu::Tools) && canOpenTools()) { if (!toolsOpen_) openTools(mem); return; }
        if (m == static_cast<int>(Menu::Chara) && (perm_.trainingWrites || quickReady_ || rank_.atRankMenu())) {
            if (!scene_.menuOpen()) toggleCharMenu(mem);
            if (scene_.menuOpen() || rank_.open()) return;
        }
    }
}

void Controller::releaseDummy(const IMemory& mem, IMemoryWriter* writer) {
    if (perm_.trainingWrites && writer && (dummyMashLive_ || !dummyBackup_.empty())) dummyStopMash(mem, writer);
    dummyAbandon();
}

void Controller::onCharKey(MenuKey k, const IMemory& mem, IMemoryWriter* writer) {
    if (!scene_.onKey(k) || !writer) return;
    // 借りている録画スロットを元に戻してから読み直す
    releaseDummy(mem, writer);
    const bool ok = scene_.apply(mem, *writer, perm_);
    quickSide_ = ok && scene_.quick() && scene_.side() == 1;
    quickWait_ = 0;
    message_ = scene_.message();
    if (!ok || !bgmUsable_) return;
    setTrainSong(scene_.bgm());  // 取り込んだ曲なら、読み直しが終わって試合が動き出してから鳴らす
    keepDue_ = true;
    keepFrames_ = -kReloadFrames;  // 読み直しが始まる前に鳴らさない
    keepGone_ = 0;
}

// トレーニングの内容を覚える。直接始めたときに選んだ「2P 側」は、試合が動き出してから切り替える
void Controller::tickQuick(const IMemory& mem, IMemoryWriter* writer) {
    if (!perm_.trainingWrites) return;
    if (quickSide_) {
        if (++quickWait_ < 30) return;
        quickSide_ = false;
        refreshSlots(mem);
        if (!ownerSide_) swapSide(mem, writer);
    }
    if (++quickScan_ % 120 != 0) return;
    for (auto& [k, v] : scene_.remember(mem, ownerSide_)) pendingToolIni_.push_back({"scene", k, v});
}

void Controller::onAction(Action a) {
    auto& p = s_.proj;
    switch (a) {
        case Action::TogglePanel: view_.panel = !view_.panel; break;
        case Action::ToggleHitboxes: view_.hitboxes = !view_.hitboxes; break;
        case Action::ToggleFrameMeter: view_.frameMeter = !view_.frameMeter; break;
        case Action::ToggleNet: {  // 対戦中は 全部 → グラフなし → 出さない の順。メニューやロビーでは入・切
            const View was = view_;
            if (!online_.battle()) view_.net = !view_.net;
            else if (!view_.net) view_.net = view_.netGraph = true;
            else if (view_.netGraph) view_.netGraph = false;
            else view_.net = false;
            if (view_.netGraph != was.netGraph) pendingToolIni_.push_back({"online", "graph", view_.netGraph ? "true" : "false"});
            break;
        }
        case Action::ToggleDamage: view_.damage = !view_.damage; break;
        case Action::ResetDamage: damage_.reset(); message_ = tr("ダメージ表示をリセットしました"); break;
        case Action::ToggleDummy:
            if (!s_.dummy.configured()) { message_ = tr("ダミーの行動は未設定です（[dummy] play_state / play_slot）"); break; }
            if (!menu_.open() && !perm_.overlay) { message_ = tr("ダミーの行動の設定はトレーニングで開けます"); break; }
            if (menu_.open()) menu_.close();
            else openDummyMenu();
            break;
        case Action::ToggleTools: case Action::SaveState: case Action::LoadState: break;  // メモリが要るので onToolAction で扱う
        case Action::TogglePause: setPaused(!paused_); break;
        case Action::StepFrame: stepOnce(); break;
        case Action::CalibToggle:
            if (!perm_.overlay) { message_ = tr("合わせ込みはオフラインで判定が出ているときだけ使えます"); break; }
            view_.calibrating = !view_.calibrating;
            message_ = view_.calibrating ? tr("判定の位置合わせ：矢印・PageUp/Down で調整、F9 で保存（calibrate_save のキー）") : tr("位置合わせを終了");
            break;
        default:
            if (!view_.calibrating || !perm_.overlay) break;
            if (a == Action::CalibLeft) p.offsetX -= s_.calibStepPx;
            if (a == Action::CalibRight) p.offsetX += s_.calibStepPx;
            if (a == Action::CalibUp) p.offsetY -= s_.calibStepPx;
            if (a == Action::CalibDown) p.offsetY += s_.calibStepPx;
            if (a == Action::CalibScaleUp) p.pixelsPerUnit *= (1 + s_.calibStepScale);
            if (a == Action::CalibScaleDown) p.pixelsPerUnit /= (1 + s_.calibStepScale);
            if (a == Action::CalibFlipX) p.boxesFaceLeft = !p.boxesFaceLeft;
            if (a == Action::CalibFlipY) p.boxYDown = !p.boxYDown;
            if (a == Action::CalibSave) message_ = tr("位置合わせの値を p4u2im.ini に保存します");
            break;
    }
}

std::vector<std::pair<std::string, std::string>> Controller::projectionIniValues() const {
    char buf[64];
    std::vector<std::pair<std::string, std::string>> v;
    auto num = [&](double d) { std::snprintf(buf, sizeof buf, "%.6g", d); return std::string(buf); };
    v.push_back({"pixels_per_unit", num(s_.proj.pixelsPerUnit)});
    v.push_back({"offset_x", num(s_.proj.offsetX)});
    v.push_back({"offset_y", num(s_.proj.offsetY)});
    v.push_back({"boxes_face_left", s_.proj.boxesFaceLeft ? "true" : "false"});
    v.push_back({"box_y_down", s_.proj.boxYDown ? "true" : "false"});
    return v;
}

const char* frameKindLetter(FrameKind k) {
    switch (k) {
        case FrameKind::Idle: return "-";
        case FrameKind::Startup: return "S";
        case FrameKind::Active: return "A";
        case FrameKind::Recovery: return "R";
        case FrameKind::Busy: return "B";
        case FrameKind::Hitstun: return "H";
        case FrameKind::Blockstun: return "G";
    }
    return "?";
}

// 回線と戦績は、オフラインで遊んでいる間（トレーニング・リプレイ・対戦）は出さない
bool Controller::onlineView() const {
    switch (perm_.category) {
        case ModeCategory::Training: case ModeCategory::Replay: case ModeCategory::OfflineVersus: case ModeCategory::OfflineOther: return online_.connected() && view_.net;
        default: return view_.net;
    }
}

UiWindow Controller::panelWindow() const {
    using Tone = UiRow::Tone;
    UiWindow w;
    char buf[160];
    auto stat = [&](const char* label, std::string value, Tone tone = Tone::Normal, std::string sub = "") -> UiRow& {
        UiRow r;
        r.label = label;
        r.value = std::move(value);
        r.sub = std::move(sub);
        r.tone = tone;
        w.rows.push_back(r);
        return w.rows.back();
    };
    auto note = [&](std::string s, Tone tone = Tone::Dim) {
        UiRow r;
        r.kind = UiRow::Kind::Text;
        r.label = std::move(s);
        r.tone = tone;
        w.rows.push_back(r);
    };
    w.title = "P4U2 Improvement Mod";
    w.caption = categoryName(perm_.category);
    if (frame_.modeRaw) w.caption = trf("{0}（{1}）", w.caption, *frame_.modeRaw);
    if (!perm_.overlay) stat(tr("判定表示"), tr("停止中"), Tone::Warn, perm_.reason);
    if (perm_.overlay && view_.hitboxes && !frame_.camera) note(tr("カメラが読めないため判定は描けません（[camera]）"), Tone::Warn);

    if (onlineView()) {
        if (online_.battle()) {
            online_.addPanelRows(w, net_);
            if (share_.connected()) stat(tr("共有"), tr("相手も同じ mod です"), Tone::Good, peerColorText());
            if (delay_.failed()) stat(tr("入力遅延"), "3 F", Tone::Warn, tr("そろわなかったので 3F"));
            else if (delay_.agreed()) stat(tr("入力遅延"), std::to_string(delayFrames(delay_.locked() && delay_.current() ? delay_.current() : delay_.agreed())) + " F", Tone::Good, tr("2 人とも同じ"));
            if (train_.failed()) stat(tr("個別設定"), tr("ゲームのまま"), Tone::Warn, tr("相手とそろいませんでした"));
            else if (trainGameOff_) stat(tr("個別設定"), tr("通常"), Tone::Warn, tr("ゲーム側の設定"));
            else if (train_.used()) stat(tr("個別設定"), tr("選んだ値"), Tone::Good, tr("2 人とも使っています"));
            for (const char* h : trainHints_) note(tr(h), Tone::Warn);
        }
        else if (mods_.inRoom() && mods_.others()) {
            const int n = static_cast<int>(mods_.names().size());
            stat(tr("同じ mod の人"), trf("{0} / {1} 人", n, mods_.others()), n ? Tone::Good : Tone::Dim, tr("自分を除く"));
            for (auto& name : mods_.names()) note("・" + (name.empty() ? std::string(tr("（名前が分かりません）")) : name), Tone::Good);
        }
        else if (!online_.loaded() && s_.online.configured()) note(tr("オンラインに入ると、段位・カラーと回線が出ます"));
    }
    if (perm_.overlay) {
        if (perm_.category == ModeCategory::Training && perm_.trainingWrites && s_.tools.practiceDelay) stat(tr("入力遅延"), std::to_string(s_.tools.practiceDelay) + " F", Tone::Good, tr("トレーニングだけ"));
        if (view_.frameMeter) {
            if (!frame_.players[0].frameFlagsKnown) {
                stat(tr("フレーム"), tr("未設定"), Tone::Dim, "[players] actionable");
            } else {
                std::string sub;
                if (auto m = meter_.lastMove(0)) sub = trf("発生 {0} / 持続 {1} / 硬直 {2}", m->startup, m->active, m->recovery);
                auto a = meter_.advantage();
                if (a) std::snprintf(buf, sizeof buf, "%+d", *a);
                stat(tr("フレーム差"), a ? buf : "--", !a ? Tone::Dim : *a > 0 ? Tone::Good : *a < 0 ? Tone::Warn : Tone::Normal, sub);
            }
        }
        if (view_.damage && reader_.layout().players.hp.valid) {
            stat(tr("ダメージ"), std::to_string(damage_.comboDamage()), damage_.comboDamage() > 0 ? Tone::Accent : Tone::Normal,
                 trf("{0} ヒット / 前回 {1} / 一撃 {2} / 最大 {3}", damage_.hitsInCombo(), damage_.lastComboDamage(), damage_.lastHitDamage(), damage_.bestComboDamage()));
            const auto &r1 = frame_.players[0].comboRate, &r2 = frame_.players[1].comboRate;
            if (!combo_ && r1 && r2) stat(tr("コンボ補正"), "--", Tone::Dim, trf("コンボレート 1P {0}% / 2P {1}%", *r1, *r2));
            if (combo_) {
                const bool now = frame_.players[comboTaker_].frame.hitstun;
                std::string sub = now ? tr("次の攻撃のダメージ") : tr("直前のコンボの最後");
                // 攻撃している側の固有値。補正率とは別に掛かるので、掛け算の形で並べる
                if (const auto& own = frame_.players[1 - comboTaker_].comboRate) sub = trf("× コンボレート {0}%", *own) + (now ? "" : " / " + sub);
                const auto& C = reader_.layout().combo;
                std::string more;
                auto times = [&](const char* text, double rate) { std::snprintf(buf, sizeof buf, "%g", rate); more += trf(text, buf) + " "; };
                if (C.shadowRate > 0 && frame_.players[1 - comboTaker_].shadow) times(N_("× シャドウ {0}%"), C.shadowRate);
                if (C.awakeRate > 0 && comboAwake_) times(N_("× 相手が覚醒 {0}%"), C.awakeRate);
                sub = more + sub;
                if (combo_->stun >= 1000) sub = trf("{0} / のけぞりなし（つながらない）", sub);
                else if (combo_->stun > 0) sub = trf("{0} / のけぞり -{1}F", sub, combo_->stun);
                stat(tr("コンボ補正"), std::to_string(combo_->rate) + "%", now ? Tone::Accent : Tone::Normal, sub);
            }
        }
        if (s_.input.show && s_.input.configured()) inputLog_.addRows(w);
        if (view_.calibrating) {
            auto num = [&](const char* f, double v) { std::snprintf(buf, sizeof buf, f, v); return std::string(buf); };
            stat(tr("位置合わせ"), trf("倍率 {0}", num("%.4g", s_.proj.pixelsPerUnit)), Tone::Accent,
                 trf("ずれ X {0} Y {1} / データの向き {2} / 縦向き {3}", num("%.1f", s_.proj.offsetX), num("%.1f", s_.proj.offsetY),
                     s_.proj.boxesFaceLeft ? tr("左") : tr("右"), s_.proj.boxYDown ? tr("下") : tr("上")));
        }
    }
    if (s_.dummy.configured() && dummyOn_) {
        stat(tr("ダミー"), tr("オン"), Tone::Good, !perm_.trainingWrites ? tr("トレーニング以外では止まります") : dummyLast_.empty() ? "" : trf("直前: {0}", dummyLast_));
        note(trf("起き上がり {0} / ガード後 {1} / くらい後 {2}", s_.dummy.wakeup.describe(s_.dummy.shadow), s_.dummy.guard.describe(s_.dummy.shadow), s_.dummy.hit.describe(s_.dummy.shadow)));
    }
    if (replayTaking_)
        stat(tr("リプレイ"), trf("{0} を操作中", s_.replay.side ? "2P" : "1P"), Tone::Accent, holdTicks_ > 0 ? tr("まもなく始まります") : tr("SELECT でツールを開く"));
    if (paused_) stat(tr("時間"), tr("一時停止中"), Tone::Accent, tr("コマ送りで 1F ずつ進みます"));
    if (!message_.empty()) note(message_, Tone::Accent);
    return w;
}

}  // namespace p4im
