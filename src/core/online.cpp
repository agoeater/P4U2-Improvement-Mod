#include "online.hpp"

#include "music_files.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include "net_delay.hpp"
#include "scene_control.hpp"
#include "i18n.hpp"

namespace p4im {

namespace {
// 自分の戦績の中の位置
constexpr size_t kColor = 0x20, kPoint = 0x21, kGames = 0x22, kStreak = 0x2C, kRank = 0x34, kUps = 0x38, kDowns = 0x3A;
constexpr size_t kPerChar = 0x140, kOtherA = 0x64, kOtherB = 0x6C, kRankedGames = 0x7C, kRankedWins = 0xDC, kPsr = 0x174;
constexpr int kOpponents = 48;  // 相手キャラ別の欄の数
constexpr size_t kDataSize = kPerChar * (kNetChars - 1) + kPsr + 2;
constexpr size_t kSkipFrom = 0x3C, kSkipTo = 0x64;  // 段位と関係のない値（比べない）
// 部屋の情報の中の位置
constexpr uint64_t kSelfSlot = 0x18978, kSlots = 0x189B0, kFrameNow = 0x1839C, kFrameOn = 0x183CC, kPicks = 0x6A27, kPickStride = 0xF;
constexpr uint64_t kOppData = 0x189E8, kOppLoad = 0x68C0;  // 相手の戦績の写し（並びは自分の戦績と同じ）と、その読み込みの状態
constexpr int kOppLoaded = 4;
constexpr uint64_t kSlotId = 8, kSteamUser = 0x01100001;  // 番号の上の 32 ビット（ふつうの利用者）
constexpr uint64_t kSlotFlags = 0x38, kSlotRank = 0x65, kSlotColor = 0x66, kSlotResult = 0x68, kSlotPsr = 0x74;
// 対戦の状態の中の位置
constexpr uint64_t kMembers = 0x18468;  // 部屋にいる人数（部屋の情報の中）
constexpr int kKindPlayer = 1;
constexpr uint64_t kMatchKind = 0x240, kMatchOn = 0x2D4, kMatchRole = 0x2DC;

constexpr int kShadowOf[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 13, 14, 17, 18};  // 通信用の番号 22〜36
static_assert(kCharaCount + std::size(kShadowOf) == kNetChars);

constexpr const char* kRankName[] = {N_("初級"), N_("9級"), N_("8級"), N_("7級"), N_("6級"), N_("5級"), N_("4級"), N_("3級"), N_("2級"), N_("1級"), N_("初段"), N_("2段"), N_("3段"), N_("4段"),
                                     N_("5段"), N_("6段"), N_("7段"), N_("8段"), N_("9段"), N_("10段"), N_("11段"), N_("12段"), N_("師範代"), N_("師範"), N_("王者"), N_("神")};
constexpr int kRanks = static_cast<int>(std::size(kRankName));
constexpr int kUpNeed[kRanks] = {1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 4, 4, 4, 4, 4, 4, 4, 4, 4, 5, 6, 10, -1};
constexpr int kDownNeed[kRanks] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 3, 3, 4, 4, 4, 5, 5, 5, 4, 4, 4, 4, 3, 3, 3};
constexpr NetColor kColors[] = {{N_("未定"), 0xFFFFFFFF}, {N_("赤"), 0xFFFF4A4A}, {N_("橙"), 0xFFFF8A1E}, {N_("黄"), 0xFFFFE900}, {N_("黄緑"), 0xFF84EA1F},
                                {N_("緑"), 0xFF10B47C}, {N_("青"), 0xFF4C86FF}, {N_("水色"), 0xFF00D3FE}};
constexpr const char* kKindName[] = {N_("ランクマッチ"), N_("プレイヤーマッチ"), N_("そのほか")};
constexpr const char* kResultName[] = {N_("勝ち"), N_("負け"), N_("引き分け")};

template <typename T>
T at(const std::vector<uint8_t>& d, size_t off) {
    T v{};
    if (off + sizeof v <= d.size()) std::memcpy(&v, d.data() + off, sizeof v);
    return v;
}
size_t charAt(int c) { return kPerChar * static_cast<size_t>(c); }
RankState rankOf(const std::vector<uint8_t>& d) {
    return {std::clamp<int>(at<uint16_t>(d, kRank), 0, kRanks - 1), std::max<int>(0, at<int16_t>(d, kUps)), std::max<int>(0, at<int16_t>(d, kDowns))};
}
ColorState colorOf(const std::vector<uint8_t>& d) {
    if (at<uint8_t>(d, kPoint) == 0) return {};  // まだ一度も数えていない（ゲームも最初の試合で 4・50 にする）
    return {std::clamp<int>(at<uint8_t>(d, kColor), 1, 7), at<uint8_t>(d, kPoint), at<uint8_t>(d, kGames)};
}
struct Tally { int games = 0, wins = 0; };
Tally rankedOf(const std::vector<uint8_t>& d, int c) {
    Tally t;
    for (size_t k = 0; k < kOpponents; ++k) {
        t.games += at<uint16_t>(d, charAt(c) + kRankedGames + 2 * k);
        t.wins += at<uint16_t>(d, charAt(c) + kRankedWins + 2 * k);
    }
    return t;
}
Tally otherOf(const std::vector<uint8_t>& d, int c, size_t off) {
    return {static_cast<int>(at<uint32_t>(d, charAt(c) + off)), static_cast<int>(at<uint32_t>(d, charAt(c) + off + 4))};
}

// 段位の差で、この試合が昇格・降格に数えられるか
bool countsUp(int r, int o) { return r <= 9 || (r <= 21 ? std::abs(r - o) <= 2 : r <= 24 && o >= r); }
bool countsDown(int r, int o) { return r > 10 && (r <= 21 ? std::abs(r - o) <= 2 : o >= r - 2); }

std::string fmt(const char* f, double v) {
    char b[48];
    std::snprintf(b, sizeof b, f, v);
    return b;
}
std::string num(int v) { return std::to_string(v); }
std::string signedNum(int v) { return (v > 0 ? "+" : "") + std::to_string(v); }

std::string rankNext(const RankState& s) {
    const int up = winsToPromote(s), down = lossesToDemote(s);
    return (up > 0 ? trf("昇格まで あと {0} 連勝", up) : std::string(tr("一番上の段位"))) + (down > 0 ? " / " + trf("降格まで あと {0} 連敗", down) : "");
}
std::string colorNext(const ColorState& c) {
    if (c.games < kColorGames) return trf("あと {0} 戦で色が決まる", kColorGames - c.games);
    const int up = 60 - c.point, down = c.point - 40;
    if (c.color <= 1) return trf("同じ色の相手に あと {0} 敗で{1}", down, netColorName(c.color + 1));
    if (c.color >= 7) return trf("同じ色の相手に あと {0} 勝で{1}", up, netColorName(c.color - 1));
    return trf("同じ色の相手に あと {0} 勝で{1} / あと {2} 敗で{3}", up, netColorName(c.color - 1), down, netColorName(c.color + 1));
}
std::string colorText(const ColorState& c) { return trf("{0}（{1} ポイント）", netColorName(c.games < kColorGames ? 0 : c.color), c.point); }
uint32_t colorArgb(const ColorState& c) { return netColor(c.games < kColorGames ? 0 : c.color).argb; }

// 記録の読み込み用: どの言語で書かれた名前でも見分ける（途中で言語を変えても、前の記録を読めるように）
bool sameName(const std::string& v, const char* ja) {
    for (int i = 0; i < kLangs; ++i) if (v == trIn(static_cast<Lang>(i), ja)) return true;
    return false;
}
}  // namespace

std::string netCharName(int id) {
    if (id >= 0 && id < kCharaCount) return charaName(id);
    if (id >= kCharaCount && id < kNetChars) return trf("{0}（シャドウ）", charaName(kShadowOf[id - kCharaCount]));
    return "？";
}
const char* skillRankName(int rank) { return rank >= 0 && rank < kRanks ? tr(kRankName[rank]) : "？"; }
const NetColor& netColor(int color) { return kColors[color >= 1 && color <= 7 ? color : 0]; }
const char* netColorName(int color) { return tr(netColor(color).name); }

RankState rankAfter(RankState s, int opp, bool win) {
    if (opp >= kRanks) opp = 0;  // 相手の段位が分からないときの値（26）は、ゲームも一番下として扱う
    const bool up = countsUp(s.rank, opp), down = countsDown(s.rank, opp);
    if (win) {
        if (up || down) s.downs = 0;
        if (up) ++s.ups;
        if (kUpNeed[s.rank] > 0 && s.ups >= kUpNeed[s.rank]) return {s.rank + 1, 0, 0};
    } else {
        if (up || down) s.ups = 0;
        if (down) ++s.downs;
        if (kDownNeed[s.rank] > 0 && s.downs >= kDownNeed[s.rank]) return {s.rank - 1, 0, 0};
    }
    return s;
}
int winsToPromote(const RankState& s) { return kUpNeed[s.rank] < 0 ? -1 : std::max(1, kUpNeed[s.rank] - s.ups); }
int lossesToDemote(const RankState& s) { return kDownNeed[s.rank] < 0 ? -1 : std::max(1, kDownNeed[s.rank] - s.downs); }
double rankScore(const RankState& s) {
    double v = s.rank;
    if (kUpNeed[s.rank] > 0) v += static_cast<double>(s.ups) / kUpNeed[s.rank];
    if (kDownNeed[s.rank] > 0) v -= static_cast<double>(s.downs) / kDownNeed[s.rank];
    return v;
}

ColorState colorAfter(ColorState c, int opp, bool win) {
    c.games = std::min(255, c.games + 1);
    if (opp != c.color) return c;
    c.point += win ? 1 : -1;
    if (c.point >= 60) { if (c.color > 1) { --c.color; c.point = 50; } else c.point = 60; }
    else if (c.point <= 40) { if (c.color < 7) { ++c.color; c.point = 50; } else c.point = 40; }
    return c;
}
int colorScore(const ColorState& c) { return (7 - c.color) * 10 + c.point - 50; }

OnlineConfig OnlineConfig::fromIni(const Ini& ini, std::vector<std::string>* w) {
    OnlineConfig c;
    auto addr = [&](const char* key, AddrExpr& out) {
        const std::string s = ini.get("online", key);
        if (s.empty()) return;
        out = AddrExpr::parse(s);
        if (!out.valid && w) w->push_back(trf("[{0}] {1} のアドレス式が読めません", "online", key));
    };
    addr("data", c.data);
    addr("session", c.session);
    addr("match", c.match);
    addr("rank_state", c.rankState);
    addr("train_setting", c.trainSetting);
    addr("ping", c.ping);
    addr("pending", c.pending);
    addr("scene", c.scene);
    c.flow = ini.getBool("online", "flow_log", false);
    c.log = ini.getBool("online", "log", true);
    c.perfLog = ini.getBool("online", "perf_log", true);
    c.graph = ini.getBool("online", "graph", true);
    const std::string share = lower(trim(ini.get("online", "share", "all")));
    c.share = share == "off" ? ShareMode::Off : share == "color" ? ShareMode::Color : ShareMode::All;
    c.cardSkip = ini.getBool("online", "card_skip", false);
    if (const auto v = ini.getInt("online", "input_delay", -1); v >= 0 && v <= kDelayMax) c.inputDelay = delayCode(static_cast<int>(v));
    c.rematch = ini.getBool("online", "rematch", false);
    c.trainSet = ini.getBool("online", "train_set", false);
    c.trainValues = trainFromText(ini.get("online", "train_values"));
    c.joinNotice = ini.getBool("online", "join_notice", true);
    c.autoLogin = ini.getBool("online", "auto_login", false);
    c.rankEntry = ini.getBool("online", "rank_entry", false);
    c.rankPick = trim(ini.get("online", "rank_pick"));
    c.roomMods = ini.getBool("online", "room_mods", true);
    c.bgm = static_cast<int>(std::clamp<int64_t>(ini.getInt("online", "bgm", -1), -1, 0xFFF));
    c.bgmFile = unescapeName(ini.get("online", "bgm_file"));
    if (!c.bgmFile.empty()) c.bgm = -1;
    return c;
}

// ---------------------------------------------------------------- 記録（CSV）

std::string matchCsvHeader() {
    return tr("日時,種類,結果,自分のキャラ,相手のキャラ,段位（前）,連勝（前）,連敗（前）,段位（後）,連勝（後）,連敗（後）,カラー（前）,ポイント（前）,試合数（前）,カラー（後）,ポイント（後）,試合数（後）,PSR（前）,PSR（後）,相手の段位,相手のカラー,相手のPSR,平均ping,平均ロールバック");
}

std::string matchCsvLine(const MatchRecord& m) {
    std::string s = m.time.empty() ? "-" : m.time;
    auto add = [&](const std::string& v) { s += "," + v; };
    auto numOr = [&](int v) { add(v < 0 ? "-" : num(v)); };
    auto rank = [&](const RankState& r) { add(skillRankName(r.rank)); add(num(r.ups)); add(num(r.downs)); };
    auto color = [&](const ColorState& c) { add(netColorName(c.color)); add(num(c.point)); add(num(c.games)); };
    add(tr(kKindName[static_cast<int>(m.kind)]));
    add(tr(kResultName[static_cast<int>(m.result)]));
    add(netCharName(m.me));
    add(netCharName(m.opp));
    rank(m.rank0);
    rank(m.rank1);
    color(m.color0);
    color(m.color1);
    numOr(m.psr0);
    numOr(m.psr1);
    add(m.oppRank < 0 ? "-" : skillRankName(m.oppRank));
    add(m.oppColor < 0 ? "-" : netColorName(m.oppColor));
    numOr(m.oppPsr);
    add(m.ping < 0 ? "-" : fmt("%.0f", m.ping));
    add(m.rollback < 0 ? "-" : fmt("%.1f", m.rollback));
    return s;
}

std::optional<MatchRecord> parseMatchCsv(const std::string& line) {
    const auto f = splitList(line);
    if (f.size() != 24) return std::nullopt;
    bool ok = true;
    size_t i = 0;
    auto find = [&](int n, auto name) {  // 名前 → 番号（分からなければ -1）
        const std::string& v = f[i++];
        for (int k = 0; k < n; ++k) if (sameName(v, name(k))) return k;
        return -1;
    };
    auto need = [&](int v) { ok = ok && v >= 0; return v; };
    auto integer = [&] { const auto v = parseInt(f[i++]); return v ? static_cast<int>(*v) : -1; };
    auto real = [&] { const std::string& v = f[i++]; return v == "-" ? -1.0 : std::atof(v.c_str()); };
    auto rankName = [](int k) { return kRankName[k]; };
    auto colorName = [](int k) { return kColors[k].name; };
    auto rank = [&] { RankState r; r.rank = need(find(kRanks, rankName)); r.ups = need(integer()); r.downs = need(integer()); return r; };
    auto color = [&] { ColorState c; c.color = need(find(8, colorName)); c.point = need(integer()); c.games = need(integer()); return c; };
    MatchRecord m;
    m.time = f[i++];
    m.kind = static_cast<MatchRecord::Kind>(need(find(3, [](int k) { return kKindName[k]; })));
    m.result = static_cast<MatchRecord::Result>(need(find(3, [](int k) { return kResultName[k]; })));
    auto chara = [&] {
        const std::string& v = f[i++];
        const Lang now = lang();
        int hit = -1;
        for (int l = 0; l < kLangs && hit < 0; ++l) {  // 今の言語から順に
            setLang(static_cast<Lang>((static_cast<int>(now) + l) % kLangs));
            for (int k = 0; k < kNetChars && hit < 0; ++k) if (v == netCharName(k)) hit = k;
        }
        setLang(now);
        return hit;
    };
    m.me = chara();
    m.opp = chara();
    m.rank0 = rank();
    m.rank1 = rank();
    m.color0 = color();
    m.color1 = color();
    m.psr0 = integer();
    m.psr1 = integer();
    m.oppRank = find(kRanks, rankName);
    m.oppColor = find(8, colorName);
    m.oppPsr = integer();
    m.ping = real();
    m.rollback = real();
    return ok ? std::optional(m) : std::nullopt;
}

void OnlineInfo::loadLog(const std::string& csv) {
    log_.clear();
    for (auto& line : splitList(csv, '\n'))
        if (auto m = parseMatchCsv(line)) log_.push_back(*m);
    if (!log_.empty()) lastChar_ = log_.back().me;
}

// ---------------------------------------------------------------- 読み取り

void OnlineInfo::tick(const IMemory& mem, double now, NetMeter& net, double sampleHz) {
    if (!cfg_.configured()) return;
    readBattle(mem, now, net, sampleHz);
    if (now >= nextData_ || now < nextData_ - 1) {
        nextData_ = now + 0.25;
        readData(mem, net);
    }
}

int OnlineInfo::roomMembers(const IMemory& mem) const {
    const auto room = cfg_.session.valid ? resolve(cfg_.session, mem) : std::nullopt;
    return room ? readAs<uint8_t>(mem, *room + kMembers).value_or(0) : 0;
}

void OnlineInfo::readBattle(const IMemory& mem, double now, NetMeter& net, double sampleHz) {
    const bool was = battle_;
    battle_ = connected_ = player_ = duel_ = training_ = false;
    const Link before = link_;
    link_ = {};
    const auto match = resolve(cfg_.match, mem), room = resolve(cfg_.session, mem);
    if (!match || !room) return;
    connected_ = readAs<int32_t>(mem, *match + kMatchOn).value_or(0) != 0;
    battle_ = connected_ && readAs<int32_t>(mem, *match + kMatchRole).value_or(2) != 2;
    if (!battle_) return;
    training_ = readAs<int32_t>(mem, *match + kMatchRole).value_or(0) == 1;
    if (was && wantLink_) link_ = before;  // 札が一瞬読めなくても、試合の間は同じ相手
    if (!was) {
        net.startMatch();
        opp_ = {};
        ping_.reset();
        rbSum_ = rbPeak_ = 0;
        rbCount_ = 0;
        nextSample_ = now;
    }
    fought_ = true;
    const int kind = readAs<int32_t>(mem, *match + kMatchKind).value_or(-1);
    ranked_ = kind == 0;
    player_ = kind == kKindPlayer;
    duel_ = player_ && readAs<uint8_t>(mem, *room + kMembers).value_or(0) == 2;

    // 自分と相手の番号札。相手は、有効なものが読めた最後の値を持っておく（切断で消えることがある）
    if (const uint64_t self = readAs<uint64_t>(mem, *room + kSelfSlot).value_or(0)) {
        const uint32_t flags = readAs<uint32_t>(mem, self + kSlotFlags).value_or(0);
        const uint64_t side = flags & 1;
        const uint64_t other = readAs<uint64_t>(mem, *room + kSlots + (side ? 0 : 8)).value_or(0);
        if ((flags & 2) && other && (readAs<uint32_t>(mem, other + kSlotFlags).value_or(0) & 2)) {
            result_ = readAs<uint8_t>(mem, self + kSlotResult).value_or(2);
            opp_.valid = true;
            if (wantLink_) {
                const uint64_t a = readAs<uint64_t>(mem, self + kSlotId).value_or(0), b = readAs<uint64_t>(mem, other + kSlotId).value_or(0);
                if (a >> 32 == kSteamUser && b >> 32 == kSteamUser && a != b) link_ = {a, b, static_cast<int>(side)};
            }
            opp_.color = readAs<uint8_t>(mem, other + kSlotColor).value_or(0);
            const uint64_t pick = *room + kPicks + kPickStride * (side ? 0 : 1);
            opp_.chara = readAs<uint8_t>(mem, pick).value_or(255);
            if (opp_.chara >= kCharaCount) opp_.chara = -1;
            else if (readAs<uint8_t>(mem, pick + 2).value_or(0)) {
                const auto it = std::find(std::begin(kShadowOf), std::end(kShadowOf), opp_.chara);
                if (it != std::end(kShadowOf)) opp_.chara = kCharaCount + static_cast<int>(it - std::begin(kShadowOf));
            }
            // 段位と PSR: 番号札に入っているのはランクマッチだけ（ほかは 0 のまま）。ほかの対戦では、ゲームが受け取った相手の戦績を見る
            if (ranked_) {
                opp_.rank = readAs<uint8_t>(mem, other + kSlotRank).value_or(0);
                opp_.psr = readAs<uint16_t>(mem, other + kSlotPsr).value_or(0);
            } else {
                const uint64_t data = *room + kOppData, load = readAs<uint64_t>(mem, data + kOppLoad).value_or(0);
                const bool ready = load && readAs<int32_t>(mem, load + 8).value_or(0) == kOppLoaded;
                opp_.rank = ready ? readAs<uint16_t>(mem, data + kRank).value_or(0) : -1;
                opp_.psr = ready && opp_.chara >= 0 ? readAs<uint16_t>(mem, data + charAt(opp_.chara) + kPsr).value_or(0) : -1;
            }
        }
    }

    // 回線。ping はゲームが 3 秒ごとに測った値、ロールバックは「まだ相手の入力が届いていないフレーム数」を毎フレーム数える
    std::optional<double> rollback;
    if (const auto p = resolve(cfg_.ping, mem)) {
        const auto ms = readAs<int32_t>(mem, *p);
        ping_ = ms && *ms >= 0 && *ms < 10000 ? ms : std::nullopt;
        const auto rb = readAs<int32_t>(mem, *p + 4);
        if (ping_ && rb && *rb >= 0 && *rb <= 60) rollback = *rb;
    }
    if (const auto p = resolve(cfg_.pending, mem); p && readAs<int32_t>(mem, *room + kFrameOn).value_or(0) && !readAs<uint8_t>(mem, *p + 0x2D).value_or(1)) {
        const uint64_t list = readAs<uint64_t>(mem, *p).value_or(0);
        if (readAs<uint64_t>(mem, *p + 8).value_or(0) && list) {
            const uint64_t first = readAs<uint64_t>(mem, list).value_or(0);
            const int oldest = first ? readAs<int32_t>(mem, first + 0x1C).value_or(0) : 0;
            const int d = readAs<uint16_t>(mem, *room + kFrameNow).value_or(0) - oldest;
            if (oldest > 0 && d <= 60) rollback = std::max(0, d);
        }
    }
    if (rollback) {
        rbSum_ += *rollback;
        rbPeak_ = std::max(rbPeak_, *rollback);
        ++rbCount_;
    }
    if (now < nextSample_) return;
    nextSample_ = now + 1.0 / sampleHz;
    NetSample s;
    s.t = now;
    if (ping_) s.pingMs = *ping_;
    if (rbCount_) { s.rollback = rbSum_ / rbCount_; s.rollbackPeak = rbPeak_; }
    rbSum_ = rbPeak_ = 0;
    rbCount_ = 0;
    if (s.pingMs || s.rollback) net.add(s);
}

void OnlineInfo::readData(const IMemory& mem, const NetMeter& net) {
    const auto a = resolve(cfg_.data, mem);
    Data d(kDataSize);
    if (!a || !mem.read(*a, d.data(), d.size())) return;
    std::fill(d.begin(), d.begin() + kColor, uint8_t{0});
    std::fill(d.begin() + kSkipFrom, d.begin() + kSkipTo, uint8_t{0});
    if (std::all_of(d.begin(), d.end(), [](uint8_t b) { return b == 0; })) return;  // まだ読み込まれていない
    if (d == data_) { next_.clear(); return; }
    if (d != next_) { next_ = std::move(d); return; }
    const Data before = data_.empty() ? Data(kDataSize) : std::move(data_);
    data_ = std::move(next_);
    next_.clear();
    if (fought_) compare(before, data_, net);
}

// 戦績がちょうど 1 試合ぶん増えていたら、記録を 1 つ作る
void OnlineInfo::compare(const Data& a, const Data& b, const NetMeter& net) {
    MatchRecord m;
    int games = 0, wins = 0;
    for (int c = 0; c < kNetChars; ++c) {
        auto count = [&](MatchRecord::Kind k, Tally x, Tally y) {
            if (x.games == y.games && x.wins == y.wins) return;
            games += y.games - x.games;
            wins += y.wins - x.wins;
            m.kind = k;
            m.me = c;
        };
        count(MatchRecord::Kind::Ranked, rankedOf(a, c), rankedOf(b, c));
        count(MatchRecord::Kind::Player, otherOf(a, c, kOtherA), otherOf(b, c, kOtherA));
        count(MatchRecord::Kind::Other, otherOf(a, c, kOtherB), otherOf(b, c, kOtherB));
    }
    if (games != 1 || wins < 0 || wins > 1) return;
    fought_ = false;
    m.time = clock_;
    m.result = wins ? MatchRecord::Result::Win : result_ == 2 ? MatchRecord::Result::Draw : MatchRecord::Result::Lose;
    m.opp = opp_.chara;
    if (m.kind == MatchRecord::Kind::Ranked)
        for (int k = 0; k < kNetChars; ++k) {
            const size_t off = charAt(m.me) + kRankedGames + 2 * static_cast<size_t>(k);
            if (at<uint16_t>(a, off) != at<uint16_t>(b, off)) m.opp = k;
        }
    m.rank0 = rankOf(a);
    m.rank1 = rankOf(b);
    m.color0 = colorOf(a);
    m.color1 = colorOf(b);
    m.psr0 = at<uint16_t>(a, charAt(m.me) + kPsr);
    m.psr1 = at<uint16_t>(b, charAt(m.me) + kPsr);
    if (opp_.valid) {
        m.oppRank = opp_.rank < kRanks ? opp_.rank : -1;
        m.oppColor = opp_.color <= 7 ? opp_.color : -1;
        m.oppPsr = opp_.psr;
    }
    const auto st = net.matchStats();
    m.ping = st.pingAvg.value_or(-1);
    m.rollback = st.rollbackAvg.value_or(-1);
    lastChar_ = m.me;
    log_.push_back(m);
    if (cfg_.log) fresh_.push_back(m);
}

// ---------------------------------------------------------------- 画面

int OnlineInfo::shownChar() const {
    if (lastChar_ >= 0) return lastChar_;
    int best = -1, most = 0;
    for (int c = 0; c < kNetChars; ++c)
        if (const int n = rankedOf(data_, c).games; n > most) { most = n; best = c; }
    return best;
}

void OnlineInfo::addPanelRows(UiWindow& w, const NetMeter& net) const {
    using Tone = UiRow::Tone;
    auto stat = [&](const char* label, std::string value, std::string sub, Tone tone = Tone::Normal, uint32_t color = 0) {
        UiRow r;
        r.label = label;
        r.value = std::move(value);
        r.sub = std::move(sub);
        r.tone = tone;
        r.color = color;
        w.rows.push_back(std::move(r));
    };
    const auto st = net.matchStats();
    stat("ping", ping_ ? num(*ping_) + " ms" : "--", st.pingAvg ? trf("平均 {0} / 最小 {1} / 最大 {2} ms", fmt("%.0f", *st.pingAvg), fmt("%.0f", *st.pingMin), fmt("%.0f", *st.pingMax)) : tr("測定中"),
         !ping_ ? Tone::Dim : *ping_ <= 60 ? Tone::Good : *ping_ <= 120 ? Tone::Normal : Tone::Warn);
    if (st.rollbackAvg) {
        const double last = net.history().empty() ? 0 : net.history().back().rollback.value_or(0);
        stat(tr("ロールバック"), fmt("%.0f F", last), trf("平均 {0} / 最大 {1}", fmt("%.1f", *st.rollbackAvg), fmt("%.0f F", *st.rollbackMax)),
             last <= 3 ? Tone::Good : last <= 6 ? Tone::Normal : Tone::Warn);
    }
    if (loaded()) {
        const auto r = rankOf(data_);
        const auto c = colorOf(data_);
        stat(tr("段位"), skillRankName(r.rank), rankNext(r));
        stat(tr("カラー"), colorText(c), colorNext(c), Tone::Normal, colorArgb(c));
    }
    if (!opp_.valid) return;
    stat(tr("相手"), (opp_.rank < 0 ? "" : std::string(opp_.rank < kRanks ? skillRankName(opp_.rank) : tr("段位なし")) + " / ") + netColorName(opp_.color),
         opp_.psr < 0 ? "" : "PSR " + num(opp_.psr), Tone::Normal, netColor(opp_.color).argb);
    if (!loaded()) return;
    // この試合の結果でどう動くか（ゲームと同じ計算）
    auto what = [&](bool win) {
        std::vector<std::string> v;
        if (ranked_) {
            const auto a = rankOf(data_), b = rankAfter(a, opp_.rank, win);
            if (b.rank != a.rank) v.push_back(b.rank > a.rank ? trf("{0} に昇格", skillRankName(b.rank)) : trf("{0} に降格", skillRankName(b.rank)));
            else if (win && b.ups > a.ups) v.push_back(trf("昇格まで あと {0}", winsToPromote(b)));
            else if (!win && b.downs > a.downs) v.push_back(trf("降格まで あと {0}", lossesToDemote(b)));
        }
        const auto a = colorOf(data_), b = colorAfter(a, opp_.color, win);
        if (b.color != a.color) v.push_back(trf("カラーが{0}に", netColorName(b.color)));
        else if (b.point != a.point) v.push_back(trf("カラー {0}", signedNum(b.point - a.point)));
        std::string s = v.empty() ? tr("変化なし") : v[0];
        for (size_t i = 1; i < v.size(); ++i) s += tr("・") + v[i];
        return win ? trf("勝つと {0}", s) : trf("負けると {0}", s);
    };
    UiRow t;
    t.kind = UiRow::Kind::Text;
    t.tone = Tone::Accent;
    t.label = what(true) + " / " + what(false);
    w.rows.push_back(std::move(t));
}

OnlineCard OnlineInfo::card() const {
    OnlineCard k;
    const auto r = rankOf(data_);
    const auto c = colorOf(data_);
    k.rank = skillRankName(r.rank);
    k.rankSub = rankNext(r);
    k.color = colorText(c);
    k.colorSub = colorNext(c);
    k.colorArgb = colorArgb(c);
    if (const int me = shownChar(); me >= 0) {
        const auto t = rankedOf(data_, me);
        k.foot = netCharName(me) + "  PSR " + num(at<uint16_t>(data_, charAt(me) + kPsr));
        if (t.games > 0) k.foot += "  " + trf("ランクマ {0} 戦 {1} 勝（{2}%）", t.games, t.wins, fmt("%.0f", 100.0 * t.wins / t.games));
        if (const auto s = at<uint32_t>(data_, kStreak); s >= 2) k.foot += "  " + trf("{0} 連勝中", s);
    }
    // 推移: 記録の前と後の値を順につなぎ、最後に今の値を置く（mod なしで遊んだ分は 1 本の線になる）
    constexpr size_t kPoints = 40;
    auto push = [](std::vector<OnlineCard::Point>& v, double y, uint32_t argb, bool always) {
        if (always || v.empty() || v.back().y != y) v.push_back({y, argb});
    };
    const size_t from = log_.size() > kPoints ? log_.size() - kPoints : 0;
    for (size_t i = from; i < log_.size(); ++i) {
        const auto& m = log_[i];
        if (m.kind == MatchRecord::Kind::Ranked) {
            push(k.ranks, rankScore(m.rank0), 0, false);
            push(k.ranks, rankScore(m.rank1), 0, true);
        }
        push(k.colors, colorScore(m.color0), colorArgb(m.color0), false);
        push(k.colors, colorScore(m.color1), colorArgb(m.color1), true);
    }
    push(k.ranks, rankScore(r), 0, false);
    push(k.colors, colorScore(c), colorArgb(c), false);
    // 縦の範囲: 出ている線の全部と、今のすぐ上・すぐ下が必ず入るようにする
    auto scale = [](const std::vector<OnlineCard::Point>& v, double least, std::vector<OnlineCard::Tick> near, std::vector<OnlineCard::Tick> all) {
        OnlineCard::Scale s{1e9, -1e9, {}};
        for (auto& p : v) { s.lo = std::min(s.lo, p.y); s.hi = std::max(s.hi, p.y); }
        for (auto& t : near) { s.lo = std::min(s.lo, t.y); s.hi = std::max(s.hi, t.y); }
        const double extra = std::max(least - (s.hi - s.lo), least * 0.2) / 2;
        s.lo -= extra;
        s.hi += extra;
        s.ticks = near;
        for (auto& t : all)
            if (t.y >= s.lo && t.y <= s.hi && std::none_of(near.begin(), near.end(), [&](auto& n) { return n.y == t.y; })) s.ticks.push_back(t);
        return s;
    };
    std::vector<OnlineCard::Tick> near, all;
    auto rankTick = [](int n) { return OnlineCard::Tick{static_cast<double>(n), skillRankName(n), 0}; };
    for (int n : {r.rank, r.rank + 1, r.rank - 1}) if (n >= 0 && n < kRanks) near.push_back(rankTick(n));
    for (int n = 0; n < kRanks; ++n) all.push_back(rankTick(n));
    k.rankScale = scale(k.ranks, 2, near, all);
    near.clear();
    all.clear();
    auto colorTick = [](int n) { return OnlineCard::Tick{(7 - n) * 10.0, netColorName(n), netColor(n).argb}; };
    if (c.color >= 1) for (int n : {c.color, c.color - 1, c.color + 1}) if (n >= 1 && n <= 7) near.push_back(colorTick(n));
    for (int n = 1; n <= 7; ++n) all.push_back(colorTick(n));
    k.colorScale = scale(k.colors, 24, near, all);
    for (size_t i = log_.size(); i-- > 0 && k.recent.size() < 5;) {
        const auto& m = log_[i];
        UiRow row;
        row.label = tr(kResultName[static_cast<int>(m.result)]);
        row.tone = m.result == MatchRecord::Result::Win ? UiRow::Tone::Good : m.result == MatchRecord::Result::Lose ? UiRow::Tone::Warn : UiRow::Tone::Dim;
        row.value = netCharName(m.opp);
        if (m.rank1.rank != m.rank0.rank) row.sub = m.rank1.rank > m.rank0.rank ? trf("昇格 {0}→{1}", skillRankName(m.rank0.rank), skillRankName(m.rank1.rank)) : trf("降格 {0}→{1}", skillRankName(m.rank0.rank), skillRankName(m.rank1.rank));
        if (m.color1.color != m.color0.color) row.sub += std::string(row.sub.empty() ? "" : " / ") + trf("カラー {0}→{1}", netColorName(m.color0.color), netColorName(m.color1.color));
        else if (const int d = m.color1.point - m.color0.point) row.sub += std::string(row.sub.empty() ? "" : " / ") + trf("カラー {0}", signedNum(d));
        if (m.psr0 >= 0 && m.psr1 >= 0) row.sub += std::string(row.sub.empty() ? "" : " / ") + trf("PSR {0}（{1}）", m.psr1, signedNum(m.psr1 - m.psr0));
        k.recent.push_back(std::move(row));
    }
    return k;
}

}  // namespace p4im
