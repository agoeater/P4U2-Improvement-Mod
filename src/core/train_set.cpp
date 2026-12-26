#include "train_set.hpp"

#include <algorithm>
#include <cstdlib>

#include "config.hpp"
#include "i18n.hpp"

namespace p4im {

namespace {
constexpr int kSceneSelect = 7, kSceneCard = 0xB, kSceneBattle = 0xC;
constexpr double kRepeat = 0.5, kSlow = 3;
constexpr int kStateRepeats = 20;
using L = std::vector<const char*>;
}  // namespace

uint32_t trainHash(const TrainValues& a, const TrainValues& b) {
    uint32_t h = 0x811C9DC5u;
    for (const auto* v : {&a, &b}) for (uint8_t x : *v) h = (h ^ x) * 0x01000193u;
    return h;
}

const std::vector<TrainItem>& trainItems() {
    static const L fast = {N_("高速回復")}, always = {N_("常に有効")}, fixed = {N_("固定")};
    static const std::vector<TrainItem> v = {
        {2, "chie_charge", N_("チャージレベル"), 3, 3, {"Lv1", "Lv2", "Lv3"}},
        {1, "yosuke_sukukaja", N_("スクカジャゲージ"), 1, 1, {N_("無限")}},
        {3, "yukiko_boost", N_("火炎ブースタ"), 9, 9, {}},
        {3, "yukiko_break", N_("火炎ガードキル"), 1, 1, fast},
        {6, "naoto_fate", N_("運命カウンター"), 1, 2, {N_("0 固定"), N_("Max 固定")}},
        {5, "teddie_item1", N_("初期アイテム 1"), 0, 17,
         {N_("量産型ブラフマン"), N_("胡椒博士NEO"), N_("重武装アグニ"), N_("物体X"), N_("風船爆弾"), N_("高速偵察型ディアウス"), N_("ドラム缶"), N_("バイクのキー"), N_("ロケット花火"),
          N_("ドライアイス"), N_("ドロン玉"), N_("隠密機動型ヴァルナ"), N_("マッスルドリンコ"), N_("風車"), N_("防衛型プリティヴィー"), N_("デンデン太鼓"), N_("天城屋の桶")}},
        {5, "teddie_fix1", N_("アイテムの固定 1"), 1, 1, fixed},
        {5, "teddie_item2", N_("初期アイテム 2"), 0, 17,
         {N_("ロケット花火"), N_("ドライアイス"), N_("ドロン玉"), N_("隠密機動型ヴァルナ"), N_("マッスルドリンコ"), N_("風車"), N_("防衛型プリティヴィー"), N_("デンデン太鼓"), N_("天城屋の桶"),
          N_("量産型ブラフマン"), N_("胡椒博士NEO"), N_("重武装アグニ"), N_("物体X"), N_("風船爆弾"), N_("高速偵察型ディアウス"), N_("ドラム缶"), N_("バイクのキー")}},
        {5, "teddie_fix2", N_("アイテムの固定 2"), 1, 1, fixed},
        {5, "teddie_sp", N_("何が出るクマSP"), 1, 1, fast},
        {8, "akihiko_thunder", N_("帯電アイコン"), 1, 1, always},
        {9, "aigis_orgia", N_("オルギアゲージ"), 1, 1, fast},
        {9, "aigis_ammo_max", N_("弾数の最大値"), 120, 120, {}},
        {9, "aigis_ammo", N_("弾数の回復"), 1, 1, fast},
        {11, "labrys_axe", N_("アックスレベル"), 5, 5, {N_("1 固定"), N_("2 固定"), N_("3 固定"), N_("4 固定"), N_("5 固定")}},
        {12, "slabrys_titanomachia", N_("ティタノマキア"), 1, 1, fast},
        {14, "junpei_score", N_("得点"), 55, 55, {}},
        {14, "junpei_count", N_("ボールカウンター"), 1, 1, {N_("フルカウント")}},
        {14, "junpei_cry", N_("勝利の雄たけび"), 1, 1, {N_("発動しない")}},
        {17, "rise_analyze", N_("アナライズ"), 1, 1, always},
        {17, "rise_tetrakarn", N_("テトラカーン"), 1, 1, fast},
        {17, "rise_field", N_("りせちーフィールド"), 1, 1, fast},
        {18, "koromaru_hp", N_("コロマルゲージ"), 1, 1, fast},
        {19, "adachi_heat_riser", N_("ヒートライザ"), 1, 1, always},
        {19, "adachi_mandala", N_("マガツマンダラ"), 1, 1, always},
        {21, "marie_weather", N_("お天気"), 1, 4, {N_("晴れ"), N_("曇り"), N_("雨"), N_("雪")}},
    };
    return v;
}

const std::vector<int>& trainCharas() {
    static const std::vector<int> v = [] {
        std::vector<int> c;
        for (auto& i : trainItems()) c.push_back(i.chara);
        std::sort(c.begin(), c.end());
        c.erase(std::unique(c.begin(), c.end()), c.end());
        return c;
    }();
    return v;
}

std::string trainLabel(int item, int value) {
    const auto& it = trainItems()[static_cast<size_t>(item)];
    if (value < 0 || value > it.max) return tr("ゲームのまま");
    if (value == 0) return tr("通常");
    return it.labels.empty() ? std::to_string(value) : tr(it.labels[static_cast<size_t>(value - 1)]);
}

TrainValues trainNone() {
    TrainValues v;
    v.fill(kTrainGame);
    return v;
}

TrainValues trainFromText(const std::string& s) {
    TrainValues v = trainNone();
    for (auto& part : splitList(s)) {
        const auto at = part.find(':');
        if (at == std::string::npos) continue;
        const std::string key = trim(part.substr(0, at)), num = trim(part.substr(at + 1));
        if (num.empty() || num.size() > 3 || num.find_first_not_of("0123456789") != std::string::npos) continue;
        const int n = std::atoi(num.c_str());
        for (size_t i = 0; i < v.size(); ++i)
            if (key == trainItems()[i].key && n <= trainItems()[i].max) v[i] = static_cast<uint8_t>(n);
    }
    return v;
}

std::string trainToText(const TrainValues& v) {
    std::string s;
    for (size_t i = 0; i < v.size(); ++i)
        if (v[i] != kTrainGame) s += (s.empty() ? "" : ", ") + std::string(trainItems()[i].key) + ":" + std::to_string(v[i]);
    return s;
}

void TrainSet::newMatch() {
    const uint8_t n = nonce_ == 255 ? 1 : static_cast<uint8_t>(nonce_ + 1);
    static int match = 0;  // 設定を読み直しても重ならないように、通しの番号にする
    *this = TrainSet{};
    nonce_ = n;
    out_.match = ++match;
}

void TrainSet::tick(const In& in, Share& share) {
    const bool battle = in.online && in.scene == kSceneBattle;
    TrainAsked asked = in.asked;
    if (!nonce_ || !in.online || (locked_ && !battle)) { newMatch(); asked = TrainAsked::No; }  // 前の試合の分は数えない
    if (!in.online) return;
    const size_t me = in.side ? 1 : 0;

    bool again = false;  // 相手が同じものを送り直した（まだ約束が成り立っていない）
    while (auto n = share.takeTrain()) {
        for (size_t i = 0; i < n->values.size(); ++i)
            if (n->values[i] > trainItems()[i].max) n->values[i] = kTrainGame;  // 範囲の外は受け取らない（ハッシュが合わなくなり、約束は成り立たない）
        again = *n == peer_;
        peer_ = *n;
    }
    while (const auto s = share.takeTrainState()) peerState_ = *s;

    // 選べるのはキャラ選択まで。そのあとは、合図が切れても変えない
    if (!locked_ && !battle && (in.scene == kSceneSelect || !mine_.nonce)) {
        const bool open = in.usable && in.on;
        mine_.nonce = open ? nonce_ : 0;
        mine_.values = open ? in.values : trainNone();
    }
    if (in.scene == kSceneSelect && asked == TrainAsked::No && in.hooked && mine_.nonce) early_ = true;
    mine_.seenNonce = peer_.nonce;
    mine_.seenHash = trainHash(peer_.values, peer_.values);
    if (!battle) out_.hook = mine_.nonce && peer_.nonce;

    if (state_ == TrainState::None || state_ == TrainState::Agreed) {
        agreed_ = mine_.nonce && peer_.nonce && peer_.seenNonce == mine_.nonce && peer_.seenHash == trainHash(mine_.values, mine_.values);
        state_ = agreed_ ? TrainState::Agreed : TrainState::None;
        if (agreed_) { out_.value[me] = mine_.values; out_.value[1 - me] = peer_.values; }
    }
    const uint32_t pact = trainHash(out_.value[0], out_.value[1]);
    const bool same = agreed_ && peerState_.nonce == peer_.nonce && peerState_.hash == pact;
    if (battle) locked_ = true;
    if (state_ == TrainState::None || state_ == TrainState::Agreed) {
        if (asked == TrainAsked::Chosen && out_.on) state_ = TrainState::Used;
        else if (asked != TrainAsked::No && (locked_ || in.scene == kSceneCard)) { state_ = TrainState::Unused; out_.on = false; }
        else out_.on = same && in.hooked && early_ && (in.scene == kSceneCard || battle) && (peerState_.state == TrainState::Agreed || peerState_.state == TrainState::Used);
    }
    // 片方だけが使えていない。もう食い違っているので、ゲームの値に戻す
    if (agreed_ && !failed_ && peerState_.nonce == peer_.nonce &&
        ((state_ == TrainState::Used && (peerState_.state == TrainState::Unused || peerState_.hash != pact)) || (state_ == TrainState::Unused && peerState_.state == TrainState::Used))) {
        failed_ = true;
        out_.on = false;
        if (state_ == TrainState::Used) state_ = TrainState::Unused;
    }

    if (!in.usable) return;
    // 値。相手がまだオンにしていなければ、ときどき
    if (!battle && (mine_.nonce || sent_.nonce) && (!(mine_ == sent_) || ((again || !agreed_) && in.now >= next_))) {
        share.postTrain(mine_);
        sent_ = mine_;
        next_ = in.now + (peer_.nonce ? kRepeat : kSlow);
    }
    // 決まった中身と、使えたかどうか
    if (agreed_) {
        // 差し込めていない側は「決まった」と言わない（相手だけが使い始めてしまう）
        const bool ready = state_ != TrainState::Agreed || (in.hooked && early_);
        const TrainStateNote s{mine_.nonce, pact, ready ? state_ : TrainState::None};
        const bool changed = !(s == sentState_);
        if (changed) repeats_ = 0;
        if (changed || (repeats_ < kStateRepeats && in.now >= nextState_)) {
            share.postTrainState(s);
            sentState_ = s;
            ++repeats_;
            nextState_ = in.now + kRepeat;
        }
    }
}

}  // namespace p4im
