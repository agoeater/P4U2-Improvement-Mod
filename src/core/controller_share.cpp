// 同じ mod を入れている相手との、カラーと曲の共有（オンラインの対戦中だけ）と、オンラインで鳴らす曲。
// 2 人ともオンにしているときの、対戦カードのスキップも（相手との約束が要るので、ここで決める）。
#include <algorithm>

#include "controller.hpp"

namespace p4im {

namespace {
constexpr int kFightFrames = 60;     // 試合が動き始めてから、曲を替えるまでのフレーム数（ゲームが先に自分の曲を鳴らすため）
constexpr int kTries = 5, kKeepGone = 600;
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
    }
    return l;
}

void Controller::tickShare(const IMemory& mem, double now, IMemoryWriter* writer) {
    const bool looks = s_.online.share != OnlineConfig::ShareMode::Off;
    const bool want = (looks || s_.online.cardSkip) && shareNet_ && s_.tools.enabled;
    online_.wantLink(want);
    const auto& link = online_.link();
    // 札から読んだ自分の番号が Steam の言う自分の番号と同じときだけ。違えば、読んでいる場所が正しくない
    shareOk_ = want && perm_.cosmeticOnline && online_.battle() && link.other && link.self == shareNet_->selfId();
    if (!shareOk_) {
        share_.reset();
        myLook_.reset();
        shareTick_ = 0;
        cardReady_ = false;
        return;
    }
    if (++shareTick_ % 30 == 0) {
        myLook_ = lookOf(mem, link.side);
        if (myLook_->chara < 0) myLook_.reset();
    }
    // 対戦カード。自分の読み込みが終わったことを伝え、相手も終わっていたら自分の画面のカードを終える。
    // 相手も同じことをするので、ほぼ同時に抜ける。合図が届かなければ、ふつうに最後まで見る（先に抜けた側は試合の始めで待つだけ）
    const bool card = s_.online.cardSkip && writer && online_.duel();
    const bool ready = card && scene_.onlineCardReady(mem);
    cardReady_ = card && (ready || (cardReady_ && !scene_.onlineCardOver(mem)));
    share_.tick(now, *shareNet_, link.other, looks && myLook_ && colorsAllowed() ? &*myLook_ : nullptr,
                s_.online.share == OnlineConfig::ShareMode::All ? s_.online.bgm : -1, !card ? 0 : cardReady_ ? 2 : 1);
    if (ready && share_.cardSent() == 2 && share_.peerCard() == 2) scene_.endOnlineCard(mem, *writer);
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

// トレーニングでキャラやステージを変えると、ゲームは自分の曲を鳴らし直す。取り込んだ曲を鳴らしていたなら、また鳴らす
void Controller::tickKeepBgm(const IMemory& mem) {
    if (keepBgm_ < 0) return;
    if (!perm_.trainingWrites || !bgmUsable_) {
        if (++keepGone_ > kKeepGone) keepBgm_ = -1;
        keepFrames_ = 0;
        keepDue_ = true;
        return;
    }
    keepGone_ = 0;
    if (!frame_.players[0].valid || !frame_.players[1].valid) { keepDue_ = true; keepFrames_ = 0; return; }
    if (keepDue_ && ++keepFrames_ >= kFightFrames) {
        keepDue_ = false;
        if (scene_.currentBgm(mem) == keepBase_) bgmRequest_ = keepBgm_;
        else keepBgm_ = -1;  // キャラ変更の画面などで、ゲームの曲を選び直した
    }
}

}  // namespace p4im
