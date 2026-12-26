#include "mode_gate.hpp"

#include <algorithm>

#include "config.hpp"
#include "i18n.hpp"

namespace p4im {

const char* categoryName(ModeCategory c) {
    switch (c) {
        case ModeCategory::Unknown: return tr("不明");
        case ModeCategory::Menu: return tr("メニュー");
        case ModeCategory::Training: return tr("トレーニング");
        case ModeCategory::Replay: return tr("リプレイ");
        case ModeCategory::OfflineVersus: return tr("オフライン対戦");
        case ModeCategory::OfflineOther: return tr("オフライン（その他）");
        case ModeCategory::Online: return tr("オンライン");
    }
    return tr("不明");
}

std::optional<ModeCategory> parseCategory(const std::string& s) {
    std::string t = lower(trim(s));
    if (t == "training") return ModeCategory::Training;
    if (t == "replay") return ModeCategory::Replay;
    if (t == "offline_versus" || t == "versus") return ModeCategory::OfflineVersus;
    if (t == "offline_other") return ModeCategory::OfflineOther;
    if (t == "online") return ModeCategory::Online;
    if (t == "menu") return ModeCategory::Menu;
    if (t == "unknown") return ModeCategory::Unknown;
    return std::nullopt;
}

static bool contains(const std::vector<int64_t>& v, int64_t x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

std::vector<int64_t> ModeMap::conflicts() const {
    std::vector<int64_t> all, dup;
    for (auto* list : {&training, &replay, &offlineVersus, &offlineOther, &online, &menu}) {
        std::vector<int64_t> uniq(*list);
        std::sort(uniq.begin(), uniq.end());
        uniq.erase(std::unique(uniq.begin(), uniq.end()), uniq.end());
        for (auto x : uniq) {
            if (contains(all, x) && !contains(dup, x)) dup.push_back(x);
            all.push_back(x);
        }
    }
    return dup;
}

ModeCategory ModeMap::classify(std::optional<int64_t> raw) const {
    if (!raw) return ModeCategory::Unknown;
    const int64_t v = *raw;
    int hits = 0;
    ModeCategory c = ModeCategory::Unknown;
    auto check = [&](const std::vector<int64_t>& list, ModeCategory cat) {
        if (contains(list, v)) { ++hits; c = cat; }
    };
    check(online, ModeCategory::Online);
    check(training, ModeCategory::Training);
    check(replay, ModeCategory::Replay);
    check(offlineVersus, ModeCategory::OfflineVersus);
    check(offlineOther, ModeCategory::OfflineOther);
    check(menu, ModeCategory::Menu);
    if (hits != 1) {
        // 二重登録。オンラインにも入っていればオンライン扱い、そうでなければ不明。
        if (contains(online, v)) return ModeCategory::Online;
        return ModeCategory::Unknown;
    }
    return c;
}

Gate::Gate(GateConfig cfg) : cfg_(std::move(cfg)) {
    // 念のため、許可リストから危ないカテゴリを取り除く
    auto& a = cfg_.overlayAllowed;
    a.erase(std::remove_if(a.begin(), a.end(), [](ModeCategory c) {
                return c == ModeCategory::Online || c == ModeCategory::Unknown || c == ModeCategory::Menu;
            }),
            a.end());
    if (cfg_.debounceFrames < 1) cfg_.debounceFrames = 1;
}

static bool isOfflinePlayCategory(ModeCategory c) {
    return c == ModeCategory::Training || c == ModeCategory::Replay ||
           c == ModeCategory::OfflineVersus || c == ModeCategory::OfflineOther;
}

Permissions Gate::update(const GateInputs& in) {
    Permissions p;
    p.category = cfg_.modes.classify(in.modeRaw);
    p.netMeter = true;

    bool onlineEvidence = false;
    std::string why;
    if (p.category == ModeCategory::Online) { onlineEvidence = true; why = tr("オンラインのモードです"); }
    if (in.onlineFlagConfigured) {
        if (!in.onlineFlag) { onlineEvidence = true; why = tr("オンラインの印が読めません"); }
        else if (*in.onlineFlag != 0) { onlineEvidence = true; why = tr("オンラインの印が立っています"); }
    }
    if (in.netValueLooksActive) { onlineEvidence = true; why = tr("オンラインの対戦につながっています"); }

    if (onlineEvidence) onlineSeen_ = true;

    if (p.category != lastCategory_) offlineStreak_ = 0;  // モードが変わったら数え直し
    lastCategory_ = p.category;

    if (!onlineEvidence && (isOfflinePlayCategory(p.category) || p.category == ModeCategory::Menu)) ++offlineStreak_;
    else offlineStreak_ = 0;

    onlineStreak_ = p.category == ModeCategory::Online ? onlineStreak_ + 1 : 0;
    p.cosmeticOnline = onlineStreak_ >= cfg_.debounceFrames;

    const bool confirmed = offlineStreak_ >= cfg_.debounceFrames;
    const bool allowedCat = std::find(cfg_.overlayAllowed.begin(), cfg_.overlayAllowed.end(),
                                      p.category) != cfg_.overlayAllowed.end();
    p.overlay = confirmed && allowedCat;
    p.cosmetic = confirmed && isOfflinePlayCategory(p.category);
    p.sound = confirmed;
    p.trainingWrites = confirmed && p.category == ModeCategory::Training;
    p.replayWrites = confirmed && allowedCat && p.category == ModeCategory::Replay;

    if (!p.overlay) {
        if (onlineEvidence) p.reason = why;
        else if (!in.modeRaw) p.reason = tr("モードの値が読めません（settings.ini の [mode] address を設定してください）");
        else if (p.category == ModeCategory::Unknown) p.reason = trf("モードの値が一覧にありません（値: {0}）", *in.modeRaw);
        else if (!allowedCat) p.reason = trf("{0}では表示しない設定です", categoryName(p.category));
        else p.reason = tr("確認中…");
    }
    return p;
}

std::vector<ModeCategory> parseOverlayAllowed(const std::string& csv, std::string* error) {
    std::vector<ModeCategory> out;
    for (auto& item : splitList(csv)) {
        auto c = parseCategory(item);
        if (!c) { if (error) *error = trf("知らないカテゴリ: {0}", item); return {}; }
        if (*c == ModeCategory::Online || *c == ModeCategory::Unknown || *c == ModeCategory::Menu) {
            if (error) *error = trf("オンライン・不明・メニューでは当たり判定を出せません: {0}", item);
            return {};
        }
        if (std::find(out.begin(), out.end(), *c) == out.end()) out.push_back(*c);
    }
    return out;
}

}  // namespace p4im
