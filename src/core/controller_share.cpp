// 同じ mod を入れている相手との、カラーと曲の共有（オンラインの対戦中だけ）と、オンラインで鳴らす曲。
// 2 人ともオンにしているときの、対戦カードのスキップも（相手との約束が要るので、ここで決める）。
#include <algorithm>

#include "controller.hpp"
#include "i18n.hpp"

namespace p4im {

namespace {
constexpr uint64_t kPalBase = 0x48;  // 色の表の中の、元の色（controller_color.cpp と同じ）
constexpr int kFightFrames = 60;     // 試合が動き始めてから、曲を替えるまでのフレーム数（ゲームが先に自分の曲を鳴らすため）
constexpr int kTries = 5, kKeepGone = 600;
constexpr int kSceneBattle = 0xC, kHintDelay = 180;  // 始まってすぐは、まだ決まっていないことがあるので待つ
constexpr double kSettle = 1;        // 選ぶ手が止まってから替えるまでの秒数
}

const ShareLook* Controller::peerLook(const ColorPlace& p, int side) const {
    if (!shareOk_ || s_.online.share == OnlineConfig::ShareMode::Off || perm_.cosmetic || side == online_.link().side) return nullptr;
    const auto* l = share_.peerLook();
    if (!l || l->chara != p.chara) return nullptr;
    // ペルソナの色の番号は体と別に選べるので、体の番号だけを照らし合わせる
    if (p.slot != 1 && l->color != p.color) return nullptr;
    return l;
}

ShareLook Controller::lookOf(const IMemory& mem, int side) const {
    ShareLook l;
    for (int slot = 0; slot < kPaletteSlots; ++slot) {
        const auto place = colorPlace(mem, slot < 2 ? side * 2 + slot : 4 + side * 6 + slot - 2);
        if (!place) continue;
        if (slot == 0) { l.chara = place->chara; l.color = place->color; }
        const auto o = colorOrig_.find(place->orig);
        if (o != colorOrig_.end() && o->second.known && o->second.written != o->second.orig) l.pal[static_cast<size_t>(slot)] = o->second.written;
        // 相手のゲームには無い色（ファイルを差し替えて付けた色など）は、変えていなくても送る
        const auto& w = share_.peerWant();
        PaletteColors now;
        if (!l.pal[static_cast<size_t>(slot)] && w && w->chara == place->chara && w->color == l.color && (w->mask >> slot & 1) && mem.read(place->pal + kPalBase, now.data(), sizeof now))
            l.pal[static_cast<size_t>(slot)] = now;
    }
    return l;
}

void Controller::tickLookSums(const IMemory& mem, int side) {
    LookSums mine;
    LookWant want;
    const auto& theirs = share_.peerSums();
    for (int s : {side, 1 - side}) {
        int chara = -1, color = -1;
        for (int slot = 0; slot < kPaletteSlots; ++slot) {
            const auto place = colorPlace(mem, slot < 2 ? s * 2 + slot : 4 + s * 6 + slot - 2);
            if (slot == 0 && place) { chara = place->chara; color = place->color; }
            PaletteColors now;
            if (!place || chara < 0 || !mem.read(place->pal + kPalBase, now.data(), sizeof now)) continue;
            const size_t i = static_cast<size_t>(slot);
            if (s == side) { mine.sum[i] = paletteSum(now); continue; }
            if (!theirs || theirs->chara != chara || theirs->color != color || !theirs->sum[i]) continue;
            // 相手の色を重ねたあとなら、重ねる前の自分のゲームの色と比べる
            const auto o = colorOrig_.find(place->orig);
            if (o != colorOrig_.end() && o->second.known && now == o->second.written) now = o->second.orig;
            if (paletteSum(now) != theirs->sum[i]) want.mask = static_cast<uint16_t>(want.mask | 1 << slot);
        }
        if (s == side) { mine.chara = chara; mine.color = color; }
        else if (theirs && theirs->chara == chara && theirs->color == color) { want.chara = chara; want.color = color; }
    }
    share_.setSums(mine);
    share_.setWant(want);
}

// ランクマッチのエントリー。書くのはメインメニューだけ（rank_entry.hpp）
void Controller::tickRank(const IMemory& mem, double now, bool pressed, IMemoryWriter* writer) {
    p4im::RankEntry::In in;
    in.on = s_.online.rankEntry && s_.tools.enabled;
    in.loggedIn = login_.state() == AutoLogin::State::Done && login_.seconds() > 0;
    in.menu = s_.tools.enabled && scene_.atMainMenu(mem, perm_);
    in.scene = s_.tools.enabled && !online_.connected() && scene_.atMenuScene(mem);
    in.others = online_.roomMembers(mem) >= 2;
    in.busy = rematch_.open() || updateOpen_ || toolsOpen_ || menu_.open() || scene_.menuOpen();
    in.pressed = pressed;
    in.held = (padBits_ == ~0u ? 0 : padBits_) | keyBits_;
    in.now = now;
    rank_.setColors(scene_.colorsOwned());
    if (rank_.tick(mem, writer, {s_.online.match, s_.online.rankState, s_.scene.confirm, s_.scene.popup}, in))
        pendingToolIni_.push_back({"online", "rank_pick", rank_.pick().text()});
    if (rank_.open() && (online_.battle() || (perm_.category == ModeCategory::Online && !rank_.atRankMenu()))) rank_.close();  // 試合が始まったら閉じる
}

void Controller::openRank() {
    menu_.close();
    updateOpen_ = false;
    closeTools();
    if (s_.scene.last) rank_.setFirst(s_.scene.last->pick[0]);
    rank_.openPage(s_.online.rankEntry);
}

void Controller::onRankKey(MenuKey k) {
    using C = p4im::RankEntry::Change;
    const auto c = rank_.onKey(k);
    if (c == C::Pick) pendingToolIni_.push_back({"online", "rank_pick", rank_.pick().text()});
    if (c != C::Auto) return;
    s_.online.rankEntry = rank_.autoOn();
    pendingToolIni_.push_back({"online", "rank_entry", s_.online.rankEntry ? "true" : "false"});
    if (!s_.online.rankEntry || s_.online.autoLogin) return;
    s_.online.autoLogin = true;  // 先にログインが要る
    pendingToolIni_.push_back({"online", "auto_login", "true"});
}

void Controller::tickShare(const IMemory& mem, double now, IMemoryWriter* writer) {
    const bool looks = s_.online.share != OnlineConfig::ShareMode::Off;
    const bool want = (looks || s_.online.cardSkip || s_.online.inputDelay || s_.online.rematch || s_.online.trainSet || delay_.locked() || train_.busy()) && shareNet_ && s_.tools.enabled;
    online_.wantLink(want);
    const auto& link = online_.link();
    // 札から読んだ自分の番号が Steam の言う自分の番号と同じときだけ。違えば、読んでいる場所が正しくない
    shareOk_ = want && perm_.cosmeticOnline && online_.battle() && link.other && link.self == shareNet_->selfId();
    NetDelay::In di;
    di.online = online_.battle() && scene_.onlineMode(mem);
    di.usable = shareOk_ && writer && online_.duel() && share_.connected();
    di.scene = scene_.sceneNow(mem);
    di.want = s_.online.inputDelay;
    di.now = now;
    Rematch::In ri;
    ri.on = s_.online.rematch && shareNet_ && s_.tools.enabled;
    ri.usable = shareOk_ && online_.duel() && share_.connected();
    ri.busy = rank_.open() || updateOpen_ || toolsOpen_ || menu_.open() || scene_.menuOpen();
    ri.scene = di.scene;
    ri.peerSays = share_.peerRematch();
    ri.sent = share_.rematchSent();
    ri.peer = link.other;
    ri.held = (padBits_ == ~0u ? 0 : padBits_) | keyBits_;
    ri.now = now;
    rematch_.tick(mem, {s_.online.session, s_.online.match, s_.scene.select, s_.scene.confirm, s_.scene.popup}, ri);
    TrainSet::In ti;
    ti.online = online_.battle();
    ti.usable = shareOk_ && writer && online_.duel() && share_.connected();
    ti.scene = di.scene;
    ti.side = link.side;
    ti.on = s_.online.trainSet && s_.tools.enabled;
    ti.values = s_.online.trainValues;
    ti.hooked = trainHooked_;
    ti.asked = trainAsked_;
    ti.now = now;
    train_.tick(ti, share_);
    tickTrainHints(mem, di.scene);
    if (!shareOk_) {
        delay_.tick(mem, writer, s_.online.session, di, share_);  // 試合の途中で合図が切れても、決めた値は最後まで守る
        share_.reset();
        myLook_.reset();
        peerShown_ = peerBlocked_ = 0;
        shareTick_ = 0;
        cardReady_ = false;
        return;
    }
    if (++shareTick_ % 30 == 0) {
        if (looks && colorsAllowed()) tickLookSums(mem, link.side);
        myLook_ = lookOf(mem, link.side);
        if (myLook_->chara < 0) myLook_.reset();
    }
    delay_.tick(mem, writer, s_.online.session, di, share_);
    // 対戦カード。自分の読み込みが終わったことを伝え、相手も終わっていたら自分の画面のカードを終える。
    // 相手も同じことをするので、ほぼ同時に抜ける。合図が届かなければ、ふつうに最後まで見る（先に抜けた側は試合の始めで待つだけ）
    const bool card = s_.online.cardSkip && writer && online_.duel();
    const bool ready = card && scene_.onlineCardReady(mem);
    cardReady_ = card && (ready || (cardReady_ && !scene_.onlineCardOver(mem)));
    share_.tick(now, *shareNet_, link.other, looks && myLook_ && colorsAllowed() ? &*myLook_ : nullptr,
                s_.online.share == OnlineConfig::ShareMode::All ? s_.online.bgm : -1, !card ? 0 : cardReady_ ? 2 : 1, online_.duel() ? rematch_.says() : 0);
    if (ready && share_.cardSent() == 2 && share_.peerCard() == 2) scene_.endOnlineCard(mem, *writer);
}

// オンラインのトレーニングで値が効いていないとき、わけと次にすることを左上に出す（自分がオンにしているときだけ）
void Controller::tickTrainHints(const IMemory& mem, int scene) {
    trainHints_.clear();
    trainGameOff_ = false;
    const auto& link = online_.link();
    const auto info = resolve(s_.scene.info, mem);
    const auto at = resolve(s_.online.trainSetting, mem);
    const bool mine = s_.online.trainSet && s_.tools.enabled;
    if (!online_.training() || scene != kSceneBattle || !link.other || !info || !at || !mine) { trainTicks_ = 0; return; }
    if (trainTicks_ < kHintDelay) { ++trainTicks_; return; }
    if (train_.failed()) return;
    const int me = link.side;
    bool has[2] = {}, chosen[2] = {}, changed = false;  // 個別設定のあるキャラか / 値を選んであるか
    for (int side = 0; side < 2; ++side) {
        const int ch = readAs<int32_t>(mem, *info + 0x454 + 0x28 * static_cast<uint64_t>(side)).value_or(-1);
        for (size_t i = 0; i < kTrainItems; ++i) {
            if (trainItems()[i].chara != ch) continue;
            const uint8_t v = train_.out().value[side][i];
            has[side] = true;
            chosen[side] = chosen[side] || v != kTrainGame;
            changed = changed || (side == me && s_.online.trainValues[i] != v);
        }
    }
    if (!has[0] && !has[1]) return;
    if (!train_.used() && !train_.out().on) {
        trainHints_.push_back(N_("選んだ値は、この試合では使われません。2 人ともオンにして、キャラ選択からやり直してください"));
        return;
    }
    const int set = readAs<int32_t>(mem, *at).value_or(-1);
    trainGameOff_ = set == 0;
    if (set == 0) trainHints_.push_back(N_("ゲームのトレーニング設定で「キャラクター個別設定」を有効にして、仕切り直してください"));
    else if ((set == 2 && has[1]) || (set == 3 && has[0])) trainHints_.push_back(N_("ゲームの「キャラクター個別設定」が、片方の側だけ有効になっています"));
    if (changed) trainHints_.push_back(N_("変えた値は、次のキャラ選択から使います"));
    else if (has[me] && !chosen[me]) trainHints_.push_back(N_("自分のキャラの値が選ばれていません。TAB の「トレーニングの個別設定」で選べます"));
    if (has[1 - me] && !chosen[1 - me]) trainHints_.push_back(N_("相手が、まだ値を選んでいません"));
}

static int changed(const ShareLook& l) {
    return static_cast<int>(std::count_if(l.pal.begin(), l.pal.end(), [](const auto& p) { return p.has_value(); }));
}

std::string Controller::shareNote() const {
    if (!shareOk_ || !share_.connected() || !myLook_) return "";
    std::string s = trf("共有: 自分は {0} のカラー {1}（変えた色の表 {2}）", charaName(myLook_->chara), myLook_->color + 1, changed(*myLook_));
    if (const auto* l = share_.peerLook()) {
        s += " / " + trf("相手は {0} のカラー {1}（変えた色の表 {2}、画面に付いた数 {3}）", charaName(l->chara), l->color + 1, changed(*l), peerShown_);
        if (peerBlocked_) s += " / " + trf("書けなかった表 {0}", peerBlocked_);
    }
    auto song = [&](int id) { return id < 0 ? std::string(tr("なし")) : songTitle(id); };
    return s + " / " + trf("曲は自分 {0}・相手 {1}", song(onlineSong()), song(share_.peerBgm()));
}

std::string Controller::roomModNames() const {
    std::string s;
    for (auto& n : mods_.names()) s += (s.empty() ? "" : ", ") + (n.empty() ? std::string(tr("（名前が分かりません）")) : n);
    return s;
}

std::string Controller::peerColorText() const {
    const auto* l = share_.peerLook();
    return !l ? "" : !changed(*l) ? tr("相手はゲームの色のままです") : peerShown_ ? tr("相手のカラーを付けています") : tr("カラーを受け取りました");
}

void Controller::tickOnlineBgm(double now) {
    const bool both = frame_.players[0].valid && frame_.players[1].valid;
    if (!perm_.cosmeticOnline || !online_.battle() || !both || !bgmUsable_) {
        fightFrames_ = 0;
        fightCounter_.reset();
        bgmWant_ = bgmPlayed_ = -1;
        return;
    }
    if (!frame_.frameCounter || frame_.frameCounter != fightCounter_) ++fightFrames_;
    fightCounter_ = frame_.frameCounter;
    const auto& own = s_.tools.bgmOwned;
    auto usable = [&](int id) { return id >= 0 && std::find(own.begin(), own.end(), id) != own.end() ? id : -1; };  // 持っていない曲は鳴らさない
    const int chosen = onlineSong();
    const int mine = isMusicFile(chosen) ? chosen : usable(chosen);
    const int theirs = shareOk_ && s_.online.share == OnlineConfig::ShareMode::All ? usable(share_.peerBgm()) : -1;
    // 自分で取り込んだ曲は、自分のところでは必ずそれ。ゲームの曲を両方が選んでいたら 1P の曲（2 人とも同じ答えになる）
    const int pick = isMusicFile(mine) || theirs < 0 ? mine : mine < 0 ? theirs : online_.link().side == 0 ? mine : theirs;
    if (pick != bgmWant_) { bgmWant_ = pick; bgmSince_ = now; bgmTries_ = 0; }
    if (pick < 0 || pick == bgmPlayed_ || fightFrames_ < kFightFrames || now - bgmSince_ < kSettle) return;
    bgmPlayed_ = pick;
    bgmSince_ = now;
    bgmRequest_ = pick;
}

void Controller::bgmFailed() {
    keepBgm_ = -1;
    if (++bgmTries_ < kTries) bgmPlayed_ = -1;
}

std::vector<int> Controller::onlineSongs() const {
    auto v = s_.tools.bgmOwned;
    v.insert(v.end(), music_.ids().begin(), music_.ids().end());
    return v;
}

int Controller::onlineSong() const { return s_.online.bgmFile.empty() ? s_.online.bgm : music_.find(s_.online.bgmFile); }

// トレーニングでは、覚えてある取り込んだ曲を鳴らす。入ったときと、キャラやステージを変えて読み直したあと（ゲームが自分の曲を鳴らし直す）。
// ゲームの曲に戻すのは、ツールか HOME の画面で選び直したときだけ
void Controller::tickKeepBgm() {
    if (!perm_.trainingWrites || !bgmUsable_) {
        if (++keepGone_ > kKeepGone) { keepBgm_ = -1; keepTried_ = false; keepGone_ = kKeepGone; }
        keepFrames_ = 0;
        keepDue_ = true;
        return;
    }
    keepGone_ = 0;
    if (keepBgm_ < 0 && !keepTried_) { keepTried_ = keepDue_ = true; keepFrames_ = 0; keepBgm_ = trainSong(); }
    if (keepBgm_ < 0) return;
    if (!frame_.players[0].valid || !frame_.players[1].valid) { keepDue_ = true; keepFrames_ = 0; return; }
    if (keepDue_ && ++keepFrames_ >= kFightFrames) {
        keepDue_ = false;
        bgmRequest_ = keepBgm_;
    }
}

}  // namespace p4im
