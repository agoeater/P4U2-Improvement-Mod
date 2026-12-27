// ツール: 一時停止とコマ送り、セーブステート、録画の保存・読み込み・編集、パッドの割り当て、再起動。
// 画面（SELECT で切り替えるメニューの 3 つ目）と、その中身。
#include <algorithm>
#include <cstdio>
#include <functional>

#include "controller.hpp"
#include "input_delay.hpp"
#include "i18n.hpp"
#include "version.hpp"

namespace p4im {

const char* const kPadActionKeys[kPadActions] = {"pad_save_state", "pad_load_state", "pad_pause", "pad_step"};
static const char* const kPadActionNames[kPadActions] = {N_("状態を保存"), N_("状態を読み込む"), N_("一時停止"), N_("コマ送り")};
static constexpr uint32_t kPadUse = 0x3FFF00F;  // 方向と、ボタン設定のあとの A〜SELECT

std::string padComboText(uint32_t bits) {
    static constexpr struct { int bit; const char* name; } kN[] = {
        {0, "↑"}, {2, "↓"}, {3, "←"}, {1, "→"}, {25, "SELECT"}, {24, "START"}, {22, N_("記録")}, {23, N_("再生")}, {12, "A"},
        {13, "B"}, {14, "C"}, {15, "D"}, {16, "AC"}, {17, "BD"}, {18, "AB"}, {19, "CD"}, {20, "ABC"}, {21, "ACD"}};
    std::string s;
    for (auto& n : kN) if (bits & (1u << n.bit)) s += (s.empty() ? "" : " + ") + std::string(tr(n.name));
    return s.empty() ? tr("なし") : s;
}

ToolsConfig ToolsConfig::fromIni(const Ini& ini, std::vector<std::string>* w) {
    ToolsConfig c;
    c.enabled = ini.getBool("tools", "enabled", true);
    auto addr = [&](const char* key, AddrExpr& out) {
        const std::string s = ini.get("tools", key);
        if (s.empty()) return;
        out = AddrExpr::parse(s);
        if (!out.valid && w) w->push_back(trf("[{0}] {1} のアドレス式が読めません", "tools", key));
    };
    addr("pause_flag", c.pauseFlag);
    addr("state_manager", c.stateManager);
    addr("model_slots", c.modelSlots);
    addr("model_pool", c.modelPool);
    addr("pad_slots", c.padSlots);
    addr("owner_side", c.ownerSide);
    addr("hud_flag", c.hudFlag);
    c.frameStop = ini.getBool("tools", "frame_stop", true);
    c.practiceDelay = std::clamp(static_cast<int>(ini.getInt("tools", "practice_delay", 0)), 0, kPracticeDelayMax);
    c.bgmLive = ini.getBool("tools", "bgm_live", false);
    c.trainBgm = unescapeName(ini.get("tools", "training_bgm_file"));
    for (auto& t : splitList(ini.get("tools", "bgm_owned")))
        if (!t.empty() && t.size() < 5 && t.find_first_not_of("0123456789") == std::string::npos) c.bgmOwned.push_back(std::stoi(t));
    for (int i = 0; i < kPadActions; ++i) c.pads[i] = static_cast<uint32_t>(ini.getInt("keys", kPadActionKeys[i], 0)) & kPadUse;
    return c;
}

// ---------------------------------------------------------------- 一時停止とコマ送り

void Controller::setPaused(bool on) {
    if (on && !s_.tools.pauseFlag.valid) { toolMessage(tr("一時停止は未設定です（[tools] pause_flag）")); return; }
    if (on && !timeAllowed()) { toolMessage(tr("一時停止はトレーニングとリプレイで使えます")); return; }
    paused_ = on;
    steps_ = 0;
    toolMessage(on ? tr("一時停止しました") : tr("再開しました"));
}

void Controller::stepOnce() {
    if (!paused_) setPaused(true);  // 動いているときは、まず止める
    else ++steps_;
}

void Controller::tickTools(const IMemory& mem, IMemoryWriter* writer) {
    const bool both = frame_.players[0].valid && frame_.players[1].valid;
    if ((paused_ || holdTicks_ > 0) && (!timeAllowed() || !both)) { paused_ = false; steps_ = holdTicks_ = 0; }
    // キーかボタンを押し続けたら、続けて送る
    const int held = std::max(stepHeld_, padStepHeld_);
    if (paused_ && held > 20 && held % 4 == 0 && steps_ == 0) ++steps_;
    if (writer && s_.tools.pauseFlag.valid) {
        int32_t want = 0;
        if (paused_) {
            want = 1;
            if (steps_ > 0) { want = 0; --steps_; }  // 1 フレームだけ止めるのをやめる
        }
        if (holdTicks_ > 0) { --holdTicks_; want = 1; }  // リプレイの操作を始める前の、構えるための時間
        // 自分が書いた印だけを扱う（止めていないときは触らない）
        if ((want || pauseWritten_) && pauseWritten_ != want) {
            auto a = resolve(s_.tools.pauseFlag, mem);
            if (a && writer->write(*a, &want, 4)) pauseWritten_ = want;
        }
        if (want == 0 && !paused_ && pauseWritten_ == 0) pauseWritten_.reset();
    }
    if (toolsOpen_) refreshSlots(mem);
}

void Controller::releasePause(const IMemory& mem, IMemoryWriter* writer) {
    paused_ = false;
    steps_ = holdTicks_ = 0;
    if (!writer || !pauseWritten_) return;
    const int32_t zero = 0;
    if (auto a = resolve(s_.tools.pauseFlag, mem)) writer->write(*a, &zero, 4);
    pauseWritten_.reset();
}

// ---------------------------------------------------------------- 体力ゲージなどを隠す

void Controller::tickHud(const IMemory& mem, IMemoryWriter* writer) {
    if (!writer || !s_.tools.enabled || !s_.tools.hudFlag.valid) return;
    // ゲームのポーズ中は、ポーズの画面まで消えてしまうので戻す（mod の一時停止なら隠したまま）
    const bool want = hideHud_ && timeAllowed() && (!gameFrozen() || paused_ || holdTicks_ > 0);
    if (!want && !hudWritten_) return;  // 自分が付けた印だけを扱う
    auto a = resolve(s_.tools.hudFlag, mem);
    auto v = a ? readAs<uint32_t>(mem, *a) : std::nullopt;
    if (!v) return;
    const uint32_t n = want ? *v | 1u : *v & ~1u;
    if (n == *v || writer->write(*a, &n, 4)) hudWritten_ = want;
}

void Controller::releaseHud(const IMemory& mem, IMemoryWriter* writer) {
    hideHud_ = false;
    tickHud(mem, writer);
}

// ---------------------------------------------------------------- セーブステート

std::vector<uint8_t> Controller::matchIdentity(const IMemory& mem) const {
    std::vector<uint8_t> id(12);
    auto info = resolve(s_.scene.info, mem);  // 1P・2P のキャラとステージ
    if (!info || !mem.read(*info + 0x454, id.data(), 4) || !mem.read(*info + 0x47C, id.data() + 4, 4) ||
        !mem.read(*info + 0x4A8, id.data() + 8, 4)) return {};
    return id;
}

StateModels Controller::stateModels(const IMemory& mem) const {
    return {resolve(s_.tools.modelSlots, mem).value_or(0), resolve(s_.tools.modelPool, mem).value_or(0)};
}

void Controller::saveState(const IMemory& mem, IMemoryWriter* writer) {
    if (perm_.replayWrites) { replayStart(mem, writer); return; }  // リプレイでは「ここから操作」
    auto mgr = resolve(s_.tools.stateManager, mem);
    if (!s_.tools.enabled || !mgr) { toolMessage(tr("セーブステートは未設定です（[tools] state_manager）")); return; }
    if (!statesUsable_) { toolMessage(tr("この環境ではセーブステートを使えません")); return; }
    if (!perm_.trainingWrites) { toolMessage(tr("セーブステートはトレーニングで使えます")); return; }
    if (!frame_.players[0].valid || !frame_.players[1].valid) { toolMessage(tr("試合が始まっていません")); return; }
    const auto r = captureState(mem, *mgr, matchIdentity(mem), states_[stateSlot_], nullptr, nullptr, stateModels(mem));
    const std::string n = std::to_string(stateSlot_ + 1);
    toolMessage(r == StateResult::Ok ? trf("状態 {0} に保存しました", n)
                : r == StateResult::NoList ? tr("保存する範囲の一覧が読めません") : tr("状態を保存できませんでした"));
}

void Controller::loadState(const IMemory& mem, IMemoryWriter* writer) {
    if (perm_.replayWrites) { replayRetry(mem, writer); return; }  // リプレイでは「やり直し」
    auto mgr = resolve(s_.tools.stateManager, mem);
    if (!s_.tools.enabled || !mgr || !writer) { toolMessage(tr("セーブステートは未設定です（[tools] state_manager）")); return; }
    if (!perm_.trainingWrites) { toolMessage(tr("セーブステートはトレーニングで使えます")); return; }
    const std::string n = std::to_string(stateSlot_ + 1);
    if (!states_[stateSlot_].filled()) { toolMessage(trf("状態 {0} は空です", n)); return; }
    releaseDummy(mem, writer);  // ダミーに流している入力は止める
    switch (restoreState(mem, *writer, *mgr, matchIdentity(mem), states_[stateSlot_], stateModels(mem))) {
        case StateResult::Ok: replayNote_ = "state restore: training"; afterStateLoaded(); toolMessage(trf("状態 {0} を読み込みました", n)); break;
        case StateResult::Changed: states_[stateSlot_].clear(); toolMessage(trf("試合が変わったので、状態 {0} は使えません", n)); break;
        case StateResult::CannotWrite: toolMessage(tr("書き込めない場所があるので、読み込みませんでした")); break;
        case StateResult::ModelGone: toolMessage(tr("3D の演出が出ている場面には戻せません")); break;
        default: toolMessage(tr("状態を読み込めませんでした")); break;
    }
}

void Controller::afterStateLoaded() {
    hudWritten_ = true;  // 保存したときの印が一緒に戻るので、次のフレームで今の設定に合わせる
    meter_.clear();
    damage_.reset();
    combo_.reset();
    inputLog_.clear();
    lastFrameCounter_.reset();
    dummyDir_.reset();
}

// ---------------------------------------------------------------- 録画

void Controller::refreshSlots(const IMemory& mem) {
    for (int i = 0; i < 5; ++i) {
        slotFrames_[i] = -1;
        auto a = resolve(s_.dummy.recordData, mem);
        if (!a) continue;
        auto n = readAs<int32_t>(mem, *a + static_cast<uint64_t>(s_.dummy.recordStride) * static_cast<uint64_t>(i) + 16);
        if (n && *n >= 0 && *n <= s_.dummy.recordFrames) slotFrames_[i] = *n;
    }
    auto p = resolve(s_.tools.padSlots, mem);
    for (int i = 0; i < 2; ++i) padSlots_[i] = p ? readAs<int32_t>(mem, *p + 4 * static_cast<uint64_t>(i)) : std::nullopt;
}

void Controller::writeSlot(const IMemory& mem, IMemoryWriter* writer, const InputFrames& f, const std::string& done) {
    if (!perm_.trainingWrites || !writer) { toolMessage(tr("録画の書き込みはトレーニングで使えます")); return; }
    releaseDummy(mem, writer);  // 借りているメモリーを先に戻す（あとから戻すと、今書いたものが消える）
    toolMessage(writeRecordSlot(mem, *writer, s_.dummy, recSlot_, f) ? done : tr("メモリーに書き込めませんでした"));
}

// ---------------------------------------------------------------- 画面

void Controller::openTools(const IMemory& mem) {
    scene_.hideMenu();
    rank_.close();
    menu_.close();
    lastMenu_ = Menu::Tools;
    updateOpen_ = false;
    toolsOpen_ = true;
    toolMsg_.clear();
    library_.refresh();
    refreshSlots(mem);
    toolsCat_ = perm_.category;
    toolsBattle_ = online_.battle();
    if (perm_.trainingWrites) bgmList_ = scene_.bgmList(mem);
    else bgmList_ = s_.tools.bgmOwned;
    music_.refresh();
    bgmList_.insert(bgmList_.end(), music_.ids().begin(), music_.ids().end());
    const int cur = perm_.trainingWrites && keepBgm_ >= 0 ? keepBgm_ : scene_.currentBgm(mem);
    if (std::find(bgmList_.begin(), bgmList_.end(), bgmPick_) == bgmList_.end() || perm_.trainingWrites)
        bgmPick_ = std::find(bgmList_.begin(), bgmList_.end(), cur) != bgmList_.end() ? cur : bgmList_.empty() ? -1 : bgmList_.front();
}

void Controller::setTrainSong(int id) {
    keepBgm_ = isMusicFile(id) ? id : -1;
    keepTried_ = true;
    const std::string name = keepBgm_ >= 0 ? music_.name(id) : "";
    if (name == s_.tools.trainBgm) return;
    s_.tools.trainBgm = name;
    pendingToolIni_.push_back({"tools", "training_bgm_file", escapeName(name)});
}

void Controller::playBgmPick() {
    bgmRequest_ = bgmPick_;
    keepDue_ = false;
    if (perm_.trainingWrites) setTrainSong(bgmPick_);
    toolMessage(tr("曲を読み込んでいます"));
}

void Controller::musicAdded(const IMemory&, const std::vector<std::string>& names, bool failed) {
    music_.refresh();
    bgmList_.erase(std::remove_if(bgmList_.begin(), bgmList_.end(), isMusicFile), bgmList_.end());
    bgmList_.insert(bgmList_.end(), music_.ids().begin(), music_.ids().end());
    const int id = names.empty() ? -1 : music_.find(names.front());
    if (id >= 0) {
        bgmPick_ = id;
        if (bgmUsable_ && perm_.sound) playBgmPick();
        else toolMessage(tr("曲を追加しました"));
    }
    if (failed) toolMessage(tr("追加できない曲がありました"));
    else if (names.empty()) toolMsg_.clear();
}

// 持っている曲の一覧は、キャラ選択を開くまで空。見えたら覚えておき、次の起動からはメニューでもすぐ選べるようにする
void Controller::tickBgmList(const IMemory& mem) {
    if (!perm_.sound || !s_.scene.select.valid || ++bgmScan_ % 120 != 0) return;
    auto v = scene_.ownedBgm(mem);
    if (v.size() < 2 || v == s_.tools.bgmOwned) return;
    std::string t;
    for (int id : v) t += (t.empty() ? "" : ", ") + std::to_string(id);
    scene_.setBgmOwned(v);
    s_.tools.bgmOwned = std::move(v);
    pendingToolIni_.push_back({"tools", "bgm_owned", t});
}

void Controller::swapSide(const IMemory& mem, IMemoryWriter* writer) {
    auto p = resolve(s_.tools.padSlots, mem);
    if (!p || !writer || !perm_.trainingWrites || !padSlots_[0] || !padSlots_[1]) return;
    // パッドの番号だけでなく「自分が動かす側」も切り替える（片方だけだと、手元のパッドがダミー扱いになって動かない）
    auto o = resolve(s_.tools.ownerSide, mem);
    if (!o) return;
    releaseDummy(mem, writer);
    const int32_t v[2] = {*padSlots_[1], *padSlots_[0]}, side = ownerSide_ ? 0 : 1;
    const bool ok = writer->write(*p, v, 8) && writer->write(*o, &side, 4);
    if (ok) { ownerSide_ = side; damage_.reset(); inputLog_.clear(); }
    toolMessage(!ok ? tr("切り替えられませんでした") : side ? tr("2P 側を操作します") : tr("1P 側を操作します"));
}

void Controller::requestRestart(const IMemory& mem, IMemoryWriter* writer) {
    releasePause(mem, writer);
    releaseDummy(mem, writer);
    releaseHud(mem, writer);
    restart_ = true;
    closeTools();
    updateOpen_ = false;
}

PerfInfo Controller::perfInfo() const {
    PerfInfo i;
    i.clock = online_.clock();
    if (online_.battle()) {
        i.scene = online_.playerMatch() ? tr("プレイヤーマッチ") : tr("ランクマッチ");
        i.delay = delay_.agreed() ? delayFrames(delay_.agreed()) : 3;  // 約束が無ければゲームの標準
        i.net = net_.matchStats();
    } else {
        i.scene = categoryName(perm_.category);
        if (perm_.category == ModeCategory::Training) i.delay = s_.tools.practiceDelay;
    }
    return i;
}

void Controller::closeTools() {
    toolsOpen_ = padPage_ = colorPage_ = hitPage_ = trainPage_ = restartArmed_ = false;
    padAssign_ = -1;
    editor_.cancel();
}

std::vector<Controller::ToolRow> Controller::toolRows() const {
    using Kind = UiRow::Kind;
    using Tone = UiRow::Tone;
    std::vector<ToolRow> out;
    auto section = [&](const char* s) { UiRow r; r.kind = Kind::Section; r.label = s; out.push_back({Tool::None, r}); };
    auto field = [&](Tool id, const char* label, std::string value, bool enabled = true, std::string sub = "") -> UiRow& {
        UiRow r;
        r.kind = Kind::Field;
        r.label = label;
        r.value = std::move(value);
        r.sub = std::move(sub);
        r.enabled = enabled;
        out.push_back({id, r});
        return out.back().row;
    };
    auto onOff = [&](Tool id, const char* label, bool on, bool enabled = true) {
        UiRow& r = field(id, label, on ? tr("オン") : tr("オフ"), enabled);
        r.tone = on ? Tone::Good : Tone::Dim;
    };
    auto pads = [&](int i) { return s_.tools.pads[i] ? padComboText(s_.tools.pads[i]) : std::string(); };
    if (padPage_) {
        section(tr("アケコン・パッドの割り当て"));
        for (int i = 0; i < kPadActions; ++i) {
            const bool now = padAssign_ == i;
            UiRow& r = field(static_cast<Tool>(static_cast<int>(Tool::Pad0) + i), tr(kPadActionNames[i]),
                             padComboText(now ? padUnion_ : s_.tools.pads[i]), true, now ? tr("入力中") : "");
            r.tone = now ? Tone::Accent : s_.tools.pads[i] ? Tone::Normal : Tone::Dim;
        }
        UiRow n;
        n.kind = Kind::Text;
        n.tone = Tone::Dim;
        n.label = tr("同時に押した組み合わせで登録します。ゲームの操作にも効くので、試合で使わないものを選んでください");
        out.push_back({Tool::None, n});
        return out;
    }
    if (colorPage_) return colorRows();
    if (hitPage_) {
        const auto& b = s_.boxes;
        const auto& c = s_.colors;
        const bool on = view_.hitboxes;
        onOff(Tool::HitAll, tr("判定の表示"), on);
        out.back().row.sub = tr("全部まとめて");
        auto kind = [&](Tool id, const char* label, bool v, uint32_t color) {
            onOff(id, label, v, on);
            out.back().row.swatches = {on && v ? color | 0xFF000000 : 0xFF3A3F4A};
        };
        section(tr("種類"));
        kind(Tool::HitHurt, tr("喰らい判定"), b.hurt, c.hurtEdge);
        kind(Tool::HitHit, tr("攻撃判定"), b.hit, c.hitEdge);
        kind(Tool::HitPush, tr("押し合い判定"), b.push, c.pushEdge);
        kind(Tool::HitThrow, tr("投げ間合い"), b.throwRange, c.throwEdge);
        kind(Tool::HitOrigin, tr("足元の十字"), b.origin, c.origin);
        section(tr("キャラ"));
        onOff(Tool::HitSide1, "1P", b.side[0], on);
        onOff(Tool::HitSide2, "2P", b.side[1], on);
        section(tr("見た目"));
        field(Tool::HitLine, tr("枠の太さ"), std::to_string(c.line), on);
        field(Tool::HitFill, tr("塗りの濃さ"), std::to_string(c.fill) + "%", on);
        return out;
    }
    if (trainPage_) {
        onOff(Tool::TrainOn, tr("値を選ぶ"), s_.online.trainSet);
        out.back().row.sub = trainStatus();
        section(tr("自分のキャラの値"));
        const auto& charas = trainCharas();
        field(Tool::TrainChara, tr("キャラクター"), charaName(charas[static_cast<size_t>(trainChara_)]), true, std::to_string(trainChara_ + 1) + "/" + std::to_string(charas.size()));
        for (int i = 0; i < static_cast<int>(kTrainItems); ++i) {
            const auto& it = trainItems()[static_cast<size_t>(i)];
            if (it.chara != charas[static_cast<size_t>(trainChara_)]) continue;
            const uint8_t v = s_.online.trainValues[static_cast<size_t>(i)];
            field(static_cast<Tool>(static_cast<int>(Tool::TrainItem0) + i), tr(it.name), v == kTrainGame ? tr("ゲームのまま") : trainLabel(i, v), true,
                  v == kTrainGame ? trainLabel(i, it.game) : "").tone = v == kTrainGame ? Tone::Dim : Tone::Good;
        }
        UiRow b;
        b.kind = Kind::Button;
        b.label = tr("全部ゲームのままに戻す");
        out.push_back({Tool::TrainReset, b});
        for (const char* t : {N_("2 人だけの部屋で、2 人ともオンのときに使えます。自分のキャラの値は自分、相手のキャラの値は相手が選びます"),
                              N_("ゲームのトレーニング設定で「キャラクター個別設定」も有効にしてください。変えた値は、次のキャラ選択から使います")}) {
            UiRow n;
            n.kind = Kind::Text;
            n.tone = Tone::Dim;
            n.label = tr(t);
            out.push_back({Tool::None, n});
        }
        return out;
    }
    const bool training = perm_.trainingWrites, rec = training && s_.dummy.recordData.valid;
    if (s_.tools.pauseFlag.valid && perm_.overlay) {
        section(tr("時間"));
        onOff(Tool::Pause, tr("一時停止"), paused_, timeAllowed());
        out.back().row.sub = pads(2);
        field(Tool::Step, tr("コマ送り"), tr("1F 進める"), timeAllowed(), pads(3));
        if (perm_.category == ModeCategory::Training) {
            const int d = s_.tools.practiceDelay;
            field(Tool::PracticeDelay, tr("入力遅延の練習"), d ? std::to_string(d) + " F" : tr("なし"), training, tr("オンラインの標準は 3F")).tone = d ? Tone::Good : Tone::Dim;
        }
    }
    if (perm_.replayWrites && s_.replay.configured()) {
        section(tr("リプレイ"));
        const bool ok = replayAllowed();
        const std::string span = !marks_.empty() ? trf("{0} 秒ぶん", (marks_.back().frame - marks_.front().frame) / 60 + 1)
                                                 : replayFailed_ ? tr("この場面では使えません") : "";
        field(Tool::ReplaySeek, tr("巻き戻し"), tr("← 戻る / → 進む"), ok && !marks_.empty(), span);
        field(Tool::ReplaySide, tr("操作する側"), s_.replay.side ? "2P" : "1P", ok && !replayTaking_);
        field(Tool::ReplayTake, tr("操作"), replayTaking_ ? tr("やめて元のリプレイに戻す") : tr("ここから操作する"), ok, pads(0));
        field(Tool::ReplayRetry, tr("やり直し"), tr("操作を始めたところに戻す"), ok && replayPoint_.has_value(), pads(1));
    }
    if (s_.tools.stateManager.valid && perm_.overlay && !perm_.replayWrites) {
        section(tr("状態の保存（セーブステート）"));
        const bool full = states_[stateSlot_].filled();
        field(Tool::StateSlot, tr("番号"), std::to_string(stateSlot_ + 1), training, full ? tr("保存済み") : tr("空"));
        field(Tool::StateSave, tr("保存"), tr("今の状況を保存する"), training, pads(0));
        field(Tool::StateLoad, tr("読み込み"), tr("保存したところに戻す"), training && full, pads(1));
    }
    if (s_.dummy.recordData.valid && perm_.overlay && !perm_.replayWrites) {
        section(tr("ダミーの録画"));
        const int n = slotFrames_[recSlot_ - 1];
        const bool has = rec && n > 0;
        field(Tool::RecSlot, tr("メモリー"), std::to_string(recSlot_), rec, n > 0 ? std::to_string(n) + "F" : tr("空"));
        field(Tool::RecSave, tr("保存"), tr("ファイルに残す"), has);
        const auto& names = library_.names();
        const int count = static_cast<int>(names.size());
        field(Tool::RecFile, tr("ファイル"), count ? names[static_cast<size_t>(std::min(recFile_, count - 1))] : tr("まだありません"), rec && count > 0,
              count ? std::to_string(std::min(recFile_, count - 1) + 1) + "/" + std::to_string(count) : "");
        field(Tool::RecLoad, tr("読み込み"), trf("メモリー {0} に入れる", recSlot_), rec && count > 0);
        field(Tool::RecMirror, tr("左右"), tr("入れ替える"), has);
        field(Tool::RecEdit, tr("編集"), tr("1F ずつ直す"), has);
    }
    if (s_.online.configured()) {
        using M = OnlineConfig::ShareMode;
        section(tr("オンライン"));
        field(Tool::ShareMode, tr("共有"), s_.online.share == M::All ? tr("カラーと曲") : s_.online.share == M::Color ? tr("カラーだけ") : tr("しない"), true,
              share_.connected() ? tr("相手も同じ mod です") : tr("同じ mod の相手と"));
        field(Tool::CardSkip, tr("対戦カード"), s_.online.cardSkip ? tr("飛ばす") : tr("そのまま"), true, share_.peerCard() ? tr("相手もオンです") : tr("2 人ともオンのとき")).tone = s_.online.cardSkip ? Tone::Good : Tone::Dim;
        const int want = s_.online.inputDelay, theirs = delay_.peerWant();
        auto& delayRow = field(Tool::InputDelay, tr("入力遅延"), want ? std::to_string(delayFrames(want)) + " F" : tr("ゲームのまま（3F）"), true,
              delay_.failed() ? tr("そろわなかったので 3F") : delay_.agreed() ? trf("この試合は {0}F", delayFrames(delay_.agreed())) : theirs ? trf("相手は {0}F", delayFrames(theirs)) : tr("2 人とも選んだとき。大きいほう"));
        delayRow.tone = want ? Tone::Good : Tone::Dim;
        delayRow.note = tr("目安: ping 60ms ごとに 1F");
        field(Tool::Rematch, tr("再戦"), s_.online.rematch ? tr("試合のあとに選ぶ") : tr("使わない"), true, share_.peerRematch() ? tr("相手もオンです") : tr("2 人ともオンのとき")).tone = s_.online.rematch ? Tone::Good : Tone::Dim;
        field(Tool::Train, tr("トレーニングの個別設定"), s_.online.trainSet ? tr("値を選ぶ") : tr("ゲームのまま"), true, s_.online.trainSet ? trainStatus() : tr("決定で値を選ぶ")).tone = s_.online.trainSet ? Tone::Good : Tone::Dim;
        const auto login = login_.state();
        field(Tool::AutoLogin, tr("自動ログイン"), s_.online.autoLogin ? tr("する") : tr("しない"), true,
              !s_.online.autoLogin ? tr("起動したとき") : login == p4im::AutoLogin::State::Asked ? tr("ログイン中…") : login == p4im::AutoLogin::State::Failed ? tr("ログインできませんでした")
              : login == p4im::AutoLogin::State::Done ? tr("ログイン済み") : tr("メインメニューで")).tone = s_.online.autoLogin ? Tone::Good : Tone::Dim;
        if (s_.online.rankState.valid)
            field(Tool::RankEntry, tr("ランクマにエントリー"), s_.online.rankEntry ? tr("起動したとき") : tr("自動ではしない"), true,
                  rank_.known() ? netCharName(netCharOf(rank_.pick().c.chara, rank_.pick().c.shadow)) : tr("決定でキャラを選ぶ")).tone = s_.online.rankEntry ? Tone::Good : Tone::Dim;
        field(Tool::JoinNotice, tr("入室のお知らせ"), s_.online.joinNotice ? tr("出す") : tr("出さない"), true, tr("プレマの対戦中")).tone = s_.online.joinNotice ? Tone::Good : Tone::Dim;
        const std::string mods = roomModNames();
        field(Tool::RoomMods, tr("同じ mod の人"), s_.online.roomMods ? tr("出す") : tr("出さない"), true,
              !mods.empty() ? mods : mods_.inRoom() && mods_.others() ? tr("この部屋にはいません") : tr("プレマの部屋で")).tone = s_.online.roomMods ? Tone::Good : Tone::Dim;
        if (bgmUsable_) {
            const auto list = onlineSongs();
            const auto it = std::find(list.begin(), list.end(), onlineSong());
            field(Tool::OnlineBgm, tr("対戦中の曲"), list.empty() ? tr("キャラ選択を一度開くと選べます") : it == list.end() ? tr("ゲームのまま") : songTitle(*it), !list.empty(),
                  list.empty() ? "" : std::to_string(it == list.end() ? 0 : it - list.begin() + 1) + "/" + std::to_string(list.size()));
        }
    }
    section(tr("表示・そのほか"));
    if (perm_.overlay) {
    onOff(Tool::ShowHit, tr("判定"), view_.hitboxes);
    out.back().row.sub = tr("決定で種類を選ぶ");
    onOff(Tool::ShowMeter, tr("フレーム"), view_.frameMeter);
    if (view_.frameMeter) out.back().row.sub = s_.tools.frameStop ? tr("動きが終わると止まる") : tr("流し続ける");
    onOff(Tool::ShowDamage, tr("ダメージ"), view_.damage);
    if (s_.input.configured()) onOff(Tool::ShowInput, tr("入力の受付"), s_.input.show);
    }
    if (s_.tools.hudFlag.valid && timeAllowed()) field(Tool::Hud, tr("体力ゲージ"), hideHud_ ? tr("隠す") : tr("出す"), timeAllowed()).tone = hideHud_ ? Tone::Dim : Tone::Good;
    if (bgmUsable_ && !perm_.sound) {
        if (!online_.battle()) field(Tool::Bgm, tr("曲"), tr("今の場面では変えられません"), false);  // 対戦中は下の「対戦中の曲」で変える
    } else if (bgmUsable_ && bgmList_.empty()) {
        field(Tool::Bgm, tr("曲"), tr("キャラ選択を一度開くと選べます"), false);
    } else if (bgmUsable_) {
        const auto it = std::find(bgmList_.begin(), bgmList_.end(), bgmPick_);
        field(Tool::Bgm, tr("曲"), songTitle(bgmPick_), true, std::to_string(it - bgmList_.begin() + 1) + "/" + std::to_string(bgmList_.size()));
    }
    if (bgmUsable_) field(Tool::MusicAdd, tr("曲を追加"), tr("ファイルを選ぶ"), true, "mp3, m4a, wav");
    if (s_.color.configured()) field(Tool::ColorPage, tr("カラー"), tr("色を編集する"));
    if (padSlots_[0] && padSlots_[1] && s_.tools.ownerSide.valid && perm_.overlay && !perm_.replayWrites)
        field(Tool::PadSwap, tr("操作する側"), ownerSide_ ? "2P" : "1P", training);
    field(Tool::PadPage, tr("ボタン"), tr("アケコンの割り当て"));
    field(Tool::Vsync, tr("垂直同期"), s_.graphics.vsync < 0 ? tr("ゲームのまま") : s_.graphics.vsync ? tr("入") : tr("切"), true, tr("次の起動から"));
    field(Tool::Language, tr("言語 / Language"), langName(lang()));
    if (!online_.battle()) {
        const auto st = update_.stage;
        const std::string v = "v" + update_.info.version;
        field(Tool::Update, tr("アップデート"), st == UpdateStage::Found ? trf("{0} が出ています", v)
              : st == UpdateStage::Latest ? tr("最新です") : tr("確認する"), true, "v" P4IM_VERSION).tone = st == UpdateStage::Found ? Tone::Accent : Tone::Normal;
    }
    UiRow b;
    b.kind = Kind::Button;
    b.label = restartArmed_ ? tr("もう一度押すと、ゲームを閉じて起動し直します") : tr("ゲームを再起動");
    out.push_back({Tool::Restart, b});
    return out;
}

std::string Controller::trainStatus() const {
    if (train_.failed()) return tr("そろわなかったので、ゲームのまま");
    if (train_.used()) return tr("この試合で使っています");
    if (train_.agreed()) return tr("相手と決まりました");
    return train_.peerOn() ? tr("相手もオンです") : tr("2 人ともオンのとき");
}

static std::vector<size_t> selectable(size_t n, const std::function<bool(size_t)>& ok) {
    std::vector<size_t> v;
    for (size_t i = 0; i < n; ++i) if (ok(i)) v.push_back(i);
    return v;
}

UiWindow Controller::toolsWindow() const {
    if (editor_.open()) return editor_.window();
    UiWindow w;
    w.title = padPage_ ? tr("ボタンの割り当て") : colorPage_ ? tr("カラー編集") : hitPage_ ? tr("判定") : trainPage_ ? tr("トレーニングの個別設定") : tr("ツール");
    w.caption = !toolMsg_.empty() || padPage_ || colorPage_ || hitPage_ || trainPage_ ? toolMsg_ : "v" P4IM_VERSION;
    w.atRight = (colorPage_ && !padPage_ && !picking()) || hitPage_;  // キャラを見ながら変えられるように、右に寄せる
    if (colorPage_ && !padPage_ && picking()) {
        w.preview.chara = pickChara_;
        w.preview.color = pickColor_;
        w.preview.persona = charaHasPersona(pickChara_) ? pickColor_ : -1;
        w.preview.title = charaName(pickChara_);
        w.preview.tag = std::to_string(pickColor_ + 1);
    }
    auto rows = toolRows();
    const auto sel = selectable(rows.size(), [&](size_t i) { return rows[i].id != Tool::None; });
    const int at = std::clamp(padPage_ ? padRow_ : colorPage_ ? colorRow_ : hitPage_ ? hitRow_ : trainPage_ ? trainRow_ : toolRow_, 0, static_cast<int>(sel.size()) - 1);
    if (!sel.empty()) rows[sel[static_cast<size_t>(at)]].row.selected = true;
    for (auto& r : rows) w.rows.push_back(std::move(r.row));
    if (padAssign_ >= 0) w.hints = {{tr("ボタン"), tr("同時に押して離す")}, {"Esc", tr("やめる")}};
    else if (padPage_) w.hints = {{"↑↓", tr("選ぶ")}, {"A / Enter", tr("登録する")}, {"←→", tr("消す")}, {"B / Esc", tr("戻る")}};
    else if (colorPage_) w.hints = {{"↑↓", tr("選ぶ")}, {"←→", tr("変える")}, {tr("LB・RB / 7・9"), tr("大きく変える")}, {"B / Esc", tr("戻る")}};
    else if (trainPage_) w.hints = {{"↑↓", tr("選ぶ")}, {"←→", tr("変える")}, {tr("LB・RB / 7・9"), tr("大きく変える")}, {"B / Esc", tr("戻る")}};
    else if (hitPage_) w.hints = {{"↑↓", tr("選ぶ")}, {"←→", tr("変える")}, {"B / Esc", tr("戻る")}};
    else {
        w.hints = {{"↑↓", tr("選ぶ")}, {"←→", tr("変える")}, {"A / Enter", tr("決定")}, {"B / Esc", tr("閉じる")}};
        if (perm_.trainingWrites) w.hints.push_back({"SELECT", tr("キャラ・ステージへ")});
    }
    return w;
}

void Controller::onToolKey(MenuKey k, const IMemory& mem, IMemoryWriter* writer) {
    if (!toolsOpen_) return;
    if (editor_.open()) {
        const bool dirty = editor_.onKey(k);
        if (dirty) {
            writeSlot(mem, writer, editor_.frames(), trf("メモリー{0} に書き込みました", recSlot_));
            refreshSlots(mem);
        }
        return;
    }
    if (padAssign_ >= 0) {
        if (k == MenuKey::Backspace || k == MenuKey::K0) padAssign_ = -1;
        return;
    }
    const auto rows = toolRows();
    const auto sel = selectable(rows.size(), [&](size_t i) { return rows[i].id != Tool::None; });
    const int n = static_cast<int>(sel.size());
    if (n == 0) return;
    int& row = padPage_ ? padRow_ : colorPage_ ? colorRow_ : hitPage_ ? hitRow_ : trainPage_ ? trainRow_ : toolRow_;
    row = std::clamp(row, 0, n - 1);
    const Tool id = rows[sel[static_cast<size_t>(row)]].id;
    const bool enabled = rows[sel[static_cast<size_t>(row)]].row.enabled;
    if (k != MenuKey::K5 && k != MenuKey::Enter) restartArmed_ = false;
    switch (k) {
        case MenuKey::K8: case MenuKey::Up: row = (row + n - 1) % n; break;
        case MenuKey::K2: case MenuKey::Down: row = (row + 1) % n; break;
        case MenuKey::K0: case MenuKey::Backspace:
            if (padPage_) padPage_ = false;
            else if (colorPage_) colorPage_ = false;
            else if (hitPage_) hitPage_ = false;
            else if (trainPage_) trainPage_ = false;
            else closeTools();
            break;
        case MenuKey::K4: case MenuKey::Left: if (enabled) toolAct(id, -1, mem, writer); break;
        case MenuKey::K6: case MenuKey::Right: if (enabled) toolAct(id, +1, mem, writer); break;
        case MenuKey::K7: if (enabled) toolAct(id, -10, mem, writer); break;
        case MenuKey::K9: if (enabled) toolAct(id, +10, mem, writer); break;
        case MenuKey::K5: case MenuKey::Enter: if (enabled) toolAct(id, 0, mem, writer); break;
        default: break;
    }
}

void Controller::toolAct(Tool id, int dir, const IMemory& mem, IMemoryWriter* writer) {
    const bool press = dir == 0;
    if (colorPage_) { colorAct(id, dir, mem); return; }
    auto cycle = [&](int v, int n) { return ((v + (press ? 1 : dir)) % n + n) % n; };
    auto flip = [&](bool& v, const char* key) { v = !v; pendingToolIni_.push_back({"hitbox", key, v ? "true" : "false"}); };
    if (const int item = static_cast<int>(id) - static_cast<int>(Tool::TrainItem0); item >= 0) {
        // ゲームのまま → 通常 → 1 … の順。大きく動かすときは端で止める
        auto& v = s_.online.trainValues[static_cast<size_t>(item)];
        const int max = trainItems()[static_cast<size_t>(item)].max, at = v == kTrainGame ? 0 : v + 1;
        const int to = std::abs(dir) > 1 ? std::clamp(at + dir, 0, max + 1) : cycle(at, max + 2);
        v = to ? static_cast<uint8_t>(to - 1) : kTrainGame;
        pendingToolIni_.push_back({"online", "train_values", trainToText(s_.online.trainValues)});
        return;
    }
    switch (id) {
        case Tool::Train:  // 左右で入・切、決定で値を選ぶ画面
            if (press) { trainPage_ = true; trainRow_ = 0; toolMsg_.clear(); break; }
            [[fallthrough]];
        case Tool::TrainOn:
            s_.online.trainSet = !s_.online.trainSet;
            pendingToolIni_.push_back({"online", "train_set", s_.online.trainSet ? "true" : "false"});
            break;
        case Tool::TrainChara: trainChara_ = cycle(trainChara_, static_cast<int>(trainCharas().size())); break;
        case Tool::TrainReset:
            if (!press) break;
            s_.online.trainValues = trainNone();
            pendingToolIni_.push_back({"online", "train_values", ""});
            break;
        case Tool::Pause: setPaused(!paused_); break;
        case Tool::Step: if (press || dir == 1) stepOnce(); break;
        case Tool::PracticeDelay:
            s_.tools.practiceDelay = cycle(s_.tools.practiceDelay, kPracticeDelayMax + 1);
            pendingToolIni_.push_back({"tools", "practice_delay", std::to_string(s_.tools.practiceDelay)});
            break;
        case Tool::StateSlot: stateSlot_ = cycle(stateSlot_, kStates); break;
        case Tool::StateSave: if (press) saveState(mem, writer); break;
        case Tool::StateLoad: if (press) loadState(mem, writer); break;
        case Tool::RecSlot: recSlot_ = cycle(recSlot_ - 1, 5) + 1; break;
        case Tool::RecSave: {
            if (!press) break;
            releaseDummy(mem, writer);
            auto f = readRecordSlot(mem, s_.dummy, recSlot_);
            auto info = resolve(s_.scene.info, mem);
            auto ch = info ? readAs<int32_t>(mem, *info + (dummyIndex() == 0 ? 0x454 : 0x47C)) : std::nullopt;
            auto name = f ? library_.save(*f, ch && *ch >= 0 && *ch < kCharaCount ? charaName(*ch) : tr("録画")) : std::nullopt;
            if (name) recFile_ = 0;
            toolMessage(name ? tr("保存しました") : tr("ファイルに保存できませんでした"));
            break;
        }
        case Tool::RecFile:
            if (!library_.names().empty()) recFile_ = cycle(std::min(recFile_, static_cast<int>(library_.names().size()) - 1), static_cast<int>(library_.names().size()));
            break;
        case Tool::RecLoad: {
            if (!press || library_.names().empty()) break;
            std::string err;
            const auto& name = library_.names()[static_cast<size_t>(std::min(recFile_, static_cast<int>(library_.names().size()) - 1))];
            auto f = library_.load(name, static_cast<size_t>(s_.dummy.recordFrames), &err);
            if (f) writeSlot(mem, writer, *f, trf("メモリー{0} に読み込みました", recSlot_));
            else toolMessage(err);
            break;
        }
        case Tool::RecMirror:
        case Tool::RecEdit: {
            if (!press) break;
            releaseDummy(mem, writer);
            auto f = readRecordSlot(mem, s_.dummy, recSlot_);
            if (!f || f->empty()) { toolMessage(trf("メモリー{0} は空です", recSlot_)); break; }
            if (id == Tool::RecEdit) editor_.start(*f, recSlot_, s_.dummy.recordFrames);
            else writeSlot(mem, writer, mirrorFrames(*f), trf("メモリー{0} の左右を入れ替えました", recSlot_));
            break;
        }
        case Tool::ShowHit:  // 左右で入・切、決定で種類を選ぶ画面
            if (press) { hitPage_ = true; hitRow_ = 0; toolMsg_.clear(); }
            else view_.hitboxes = !view_.hitboxes;
            break;
        case Tool::HitAll: view_.hitboxes = !view_.hitboxes; break;
        case Tool::HitHurt: flip(s_.boxes.hurt, "show_hurt"); break;
        case Tool::HitHit: flip(s_.boxes.hit, "show_hit"); break;
        case Tool::HitPush: {
            const bool range = s_.boxes.throwRange;
            flip(s_.boxes.push, "show_push");
            pendingToolIni_.push_back({"hitbox", "show_throw", range ? "true" : "false"});  // 書いていないと show_push につられるので、一緒に残す
            break;
        }
        case Tool::HitThrow: flip(s_.boxes.throwRange, "show_throw"); break;
        case Tool::HitOrigin: flip(s_.boxes.origin, "show_origin"); break;
        case Tool::HitSide1: flip(s_.boxes.side[0], "show_1p"); break;
        case Tool::HitSide2: flip(s_.boxes.side[1], "show_2p"); break;
        case Tool::HitLine:  // 決定では、端まで行ったら最初に戻る
            s_.colors.line = press ? s_.colors.line % 10 + 1 : std::clamp(s_.colors.line + dir, 1, 10);
            pendingToolIni_.push_back({"hitbox", "line", std::to_string(s_.colors.line)});
            break;
        case Tool::HitFill:
            s_.colors.fill = press ? (s_.colors.fill / 20 * 20 + 20) % 220 : std::clamp((s_.colors.fill / 20 + dir) * 20, 0, 200);
            pendingToolIni_.push_back({"hitbox", "fill", std::to_string(s_.colors.fill)});
            break;
        case Tool::ShowMeter: {  // オフ → 動きが終わると止まる → 流し続ける
            const int now = !view_.frameMeter ? 0 : s_.tools.frameStop ? 1 : 2, to = cycle(now, 3);
            view_.frameMeter = to != 0;
            if (!to || s_.tools.frameStop == (to == 1)) break;
            s_.tools.frameStop = to == 1;
            pendingToolIni_.push_back({"tools", "frame_stop", s_.tools.frameStop ? "true" : "false"});
            break;
        }
        case Tool::ShowDamage: view_.damage = !view_.damage; break;
        case Tool::ShowInput:
            s_.input.show = !s_.input.show;
            inputLog_.clear();
            pendingToolIni_.push_back({"input", "show", s_.input.show ? "true" : "false"});
            break;
        case Tool::ReplaySeek: replaySeek(mem, writer, press ? -1 : dir < -1 ? -5 : dir > 1 ? 5 : dir); break;
        case Tool::ReplaySide:
            s_.replay.side ^= 1;
            replayPoint_.reset();
            pendingToolIni_.push_back({"replay", "side", s_.replay.side ? "2" : "1"});
            break;
        case Tool::ReplayTake: if (press) replayStart(mem, writer); break;
        case Tool::ReplayRetry: if (press) replayRetry(mem, writer); break;
        case Tool::PadSwap: swapSide(mem, writer); break;
        case Tool::Hud: hideHud_ = !hideHud_; break;
        case Tool::ColorPage: if (press) { colorPage_ = true; colorRow_ = 0; toolMsg_.clear(); palettes_.refresh(); openColors(mem); } break;
        case Tool::Vsync:
            s_.graphics.vsync = (s_.graphics.vsync + 1 + (dir < 0 ? 2 : 1)) % 3 - 1;
            pendingToolIni_.push_back({"graphics", "vsync", s_.graphics.vsync < 0 ? "game" : s_.graphics.vsync ? "on" : "off"});
            break;
        case Tool::Bgm: {
            if (bgmList_.empty() || !perm_.sound || !writer) break;
            if (press) { playBgmPick(); break; }
            const int n = static_cast<int>(bgmList_.size());
            const int at = static_cast<int>(std::find(bgmList_.begin(), bgmList_.end(), bgmPick_) - bgmList_.begin());
            bgmPick_ = bgmList_[static_cast<size_t>(((at + dir) % n + n) % n)];
            break;
        }
        case Tool::ShareMode: {
            const int v = cycle(2 - static_cast<int>(s_.online.share), 3);  // カラーと曲 → カラーだけ → しない
            s_.online.share = static_cast<OnlineConfig::ShareMode>(2 - v);
            pendingToolIni_.push_back({"online", "share", v == 0 ? "all" : v == 1 ? "color" : "off"});
            break;
        }
        case Tool::CardSkip:
            s_.online.cardSkip = !s_.online.cardSkip;
            pendingToolIni_.push_back({"online", "card_skip", s_.online.cardSkip ? "true" : "false"});
            break;
        case Tool::InputDelay:
            // ゲームのまま → 0F → 1F … 6F の順
            s_.online.inputDelay = delayCode(cycle(s_.online.inputDelay ? delayFrames(s_.online.inputDelay) + 1 : 0, kDelayMax + 2) - 1);
            pendingToolIni_.push_back({"online", "input_delay", std::to_string(s_.online.inputDelay ? delayFrames(s_.online.inputDelay) : -1)});
            break;
        case Tool::Rematch:
            s_.online.rematch = !s_.online.rematch;
            pendingToolIni_.push_back({"online", "rematch", s_.online.rematch ? "true" : "false"});
            break;
        case Tool::RankEntry:  // 左右で自動の入・切、決定で内容の画面
            if (press) {
                openRank();
                break;
            }
            s_.online.rankEntry = !s_.online.rankEntry;
            pendingToolIni_.push_back({"online", "rank_entry", s_.online.rankEntry ? "true" : "false"});
            if (s_.online.rankEntry && !s_.online.autoLogin) {
                s_.online.autoLogin = true;
                pendingToolIni_.push_back({"online", "auto_login", "true"});
            }
            break;
        case Tool::AutoLogin:
            s_.online.autoLogin = !s_.online.autoLogin;
            pendingToolIni_.push_back({"online", "auto_login", s_.online.autoLogin ? "true" : "false"});
            if (!s_.online.autoLogin && s_.online.rankEntry) {  // ログインしなければ、エントリーもできない
                s_.online.rankEntry = false;
                pendingToolIni_.push_back({"online", "rank_entry", "false"});
            }
            break;
        case Tool::JoinNotice:
            s_.online.joinNotice = !s_.online.joinNotice;
            pendingToolIni_.push_back({"online", "join_notice", s_.online.joinNotice ? "true" : "false"});
            break;
        case Tool::RoomMods:
            s_.online.roomMods = !s_.online.roomMods;
            pendingToolIni_.push_back({"online", "room_mods", s_.online.roomMods ? "true" : "false"});
            break;
        case Tool::OnlineBgm: {
            const auto list = onlineSongs();
            if (list.empty()) break;
            const auto it = std::find(list.begin(), list.end(), onlineSong());
            const int at = cycle(it == list.end() ? 0 : static_cast<int>(it - list.begin()) + 1, static_cast<int>(list.size()) + 1);
            const int song = at ? list[static_cast<size_t>(at - 1)] : -1;
            s_.online.bgm = isMusicFile(song) ? -1 : song;
            s_.online.bgmFile = music_.name(song);
            pendingToolIni_.push_back({"online", "bgm", std::to_string(s_.online.bgm)});
            pendingToolIni_.push_back({"online", "bgm_file", escapeName(s_.online.bgmFile)});
            break;
        }
        case Tool::MusicAdd:
            if (press) { musicPick_ = true; toolMessage(tr("開いた画面で、曲のファイルを選んでください")); }
            break;
        case Tool::Language:
            setLang(static_cast<Lang>(cycle(static_cast<int>(lang()), kLangs)));
            pendingToolIni_.push_back({"general", "language", langCode(lang())});
            message_.clear();
            toolMsg_.clear();
            dummyLast_.clear();
            break;
        case Tool::PadPage: if (press) { padPage_ = true; padRow_ = 0; } break;
        case Tool::Restart:
            if (!press) break;
            if (!restartArmed_) { restartArmed_ = true; break; }
            requestRestart(mem, writer);
            break;
        case Tool::Update: if (press) openUpdate(false); break;
        case Tool::Pad0: case Tool::Pad1: case Tool::Pad2: case Tool::Pad3: {
            const int i = static_cast<int>(id) - static_cast<int>(Tool::Pad0);
            if (press) { padAssign_ = i; padUnion_ = 0; padArmed_ = false; }
            else if (s_.tools.pads[i]) { s_.tools.pads[i] = 0; pendingToolIni_.push_back({"keys", kPadActionKeys[i], "0"}); }
            break;
        }
        default: break;
    }

}

void Controller::onToolAction(Action a, const IMemory& mem, IMemoryWriter* writer) {
    if (a == Action::SaveState) saveState(mem, writer);
    if (a == Action::LoadState) loadState(mem, writer);
    if (a == Action::ToggleTools) {
        if (toolsOpen_) closeTools();
        else if (rematch_.open()) return;  // 再戦を選んでいる間は重ねない
        else if (canOpenTools()) openTools(mem);
        else toolMessage(tr("ツールは無効です（[tools] enabled）"));
    }
}

void Controller::onPad(uint32_t g, const IMemory& mem, IMemoryWriter* writer) {
    g &= kPadUse;
    const uint32_t prev = padBits_;
    padBits_ = g;
    if (editor_.capturing()) { editor_.capture(g); return; }
    if (padAssign_ >= 0) {  // 押した組み合わせを登録する（登録を始めたボタンが離れてから）
        if (!padArmed_) { padArmed_ = g == 0; return; }
        padUnion_ |= g;
        if (g == 0 && padUnion_) {
            s_.tools.pads[padAssign_] = padUnion_;
            char buf[16];
            std::snprintf(buf, sizeof buf, "0x%X", padUnion_);
            pendingToolIni_.push_back({"keys", kPadActionKeys[padAssign_], buf});
            padAssign_ = -1;
        }
        return;
    }
    padStepHeld_ = 0;
    if (anyMenuOpen() || prev == ~0u) return;
    for (int i = 0; i < kPadActions; ++i) {
        const uint32_t m = s_.tools.pads[i];
        if (!m || (g & m) != m) continue;
        if (i == 3) padStepHeld_ = ++padStepCount_;
        if ((prev & m) == m) continue;
        if (i == 0) saveState(mem, writer);
        else if (i == 1) loadState(mem, writer);
        else if (i == 2) setPaused(!paused_);
        else { padStepCount_ = 0; stepOnce(); }
    }
}

}  // namespace p4im
