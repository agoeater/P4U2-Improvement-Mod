#include "rank_entry.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "i18n.hpp"
#include "online.hpp"
#include "rematch.hpp"

namespace p4im {

namespace {
// 対戦の状態の中の位置
constexpr uint64_t kState = 0, kStep = 4, kFresh = 8, kAccept = 0x1C, kPopupB = 0xBC, kWindow = 0xDC, kCond = 0xFC, kPick = 0x2F4;
constexpr int kStateRank = 4, kStepMenu = 0x1C, kStepAsk = 0x1D, kStepAskCancel = 0x1E, kStepSelect = 0x20, kWindowMenu = 7;
// ゲームの確認の小窓の中の位置。0 番が「はい」、1 番が「いいえ」
constexpr uint64_t kPopupName = 0x20, kPopupOpen = 0x230, kPopupCursor = 0x274;
constexpr char kAskEntry[] = "NETTSK_RankAskEntry", kAskCancel[] = "NETTSK_RankAskEntryCancel";
constexpr uint32_t kUp = 1, kLeft = 8;
constexpr double kMenuSettle = 0.4, kCount = 5, kSettle = 0.5, kLimit = 10, kAskLimit = 5;
constexpr double kPopupSettle = 0.3, kPopupEvery = 0.3, kPressFor = 0.08, kNoticeTime = 4;
constexpr int kRowNavi = 5, kRowCond = 6, kRowAuto = kRowCond + kRankConds, kRowGo = kRowAuto + 1, kRows = kRowGo + 1;

// 検索条件。ゲームの欄には first から始まる番号が入る。言葉はゲームの「検索条件の指定」と同じ
struct Cond { const char* name; int first, count; const char* choice[5]; };
constexpr Cond kConds[kRankConds] = {
    {N_("エントリー形式"), 2, 2, {N_("ポップアップで連絡"), N_("クイック")}},
    {N_("エリア"), 4, 2, {N_("どれでも"), N_("同じ地域")}},
    {N_("段位"), 6, 3, {N_("誰でも"), N_("自分と同じくらいの段位"), N_("自分より強い段位")}},
    {N_("PSR"), 9, 3, {N_("誰でも"), N_("自分と同じくらいの PSR"), N_("自分より強い PSR")}},
    {N_("通信速度"), 12, 5, {N_("誰でも"), N_("アンテナ 1 以上"), N_("アンテナ 2 以上"), N_("アンテナ 3 以上"), N_("アンテナ 4 のみ")}},
    {N_("試合完遂率"), 17, 2, {N_("誰でも"), N_("高い人のみ")}},
};
constexpr int kCondOrder[kRankConds] = {0, 1, 4, 2, 3, 5};  // 画面に出す順（ゲームの画面と同じ）

// ナビ。並びはゲームの選ぶ画面と同じ。chara が -1 なら、下の名前
struct Navi { int id, chara; const char* name; };
constexpr Navi kNavi[] = {
    {0, 17, ""}, {1, 5, ""}, {4, 7, ""}, {6, -1, N_("山岸 風花")}, {3, -1, N_("堂島 菜々子")}, {2, 1, ""}, {5, 9, ""}, {7, 0, ""},
    {8, 2, ""}, {9, 3, ""}, {10, 4, ""}, {11, 6, ""}, {12, 8, ""}, {13, 10, ""}, {14, 11, ""}, {15, 13, ""},
    {16, 14, ""}, {17, 18, ""}, {18, 19, ""}, {21, -1, N_("ランダム")},
};
constexpr int kNavis = static_cast<int>(sizeof kNavi / sizeof *kNavi);
int naviAt(int id) {
    for (int i = 0; i < kNavis; ++i) if (kNavi[i].id == id) return i;
    return -1;
}

constexpr int kEntered = 1;  // エントリーして待っている
bool canEnter(int state) { return state == 0 || state == 3; }  // 0 = エントリーしていない、3 = 取り消したあと

// ゲームに入っている検索条件。知らない番号があれば無し
std::optional<std::array<int, kRankConds>> gameConds(const IMemory& m, uint64_t net) {
    int32_t v[kRankConds];
    if (!m.read(net + kCond, v, sizeof v)) return std::nullopt;
    std::array<int, kRankConds> c{};
    for (int i = 0; i < kRankConds; ++i) {
        c[i] = v[i] - kConds[i].first;
        if (c[i] < 0 || c[i] >= kConds[i].count) return std::nullopt;
    }
    return c;
}

// 登録されている内容（検索条件は除く）。まだ無い・読めないときは無し
std::optional<RankPick> registered(const IMemory& m, uint64_t net) {
    int32_t v[6];
    if (!m.read(net + kPick, v, sizeof v) || v[0] < 0 || v[0] >= kNetChars) return std::nullopt;
    RankPick p;
    int chara = v[0];
    for (int c = 0; v[0] >= kCharaCount && c < kCharaCount; ++c)
        if (charaHasShadow(c) && netCharOf(c, true) == v[0]) { chara = c; p.c.shadow = true; }
    p.c.chara = chara;
    p.c.color = v[1];
    p.c.persona = v[3];
    p.c.glasses = v[4];
    p.navi = v[5];
    return RankPick::parse(p.text());
}
}  // namespace

std::string naviName(int id) {
    const int i = naviAt(id);
    return i < 0 ? "？" : kNavi[i].chara >= 0 ? charaName(kNavi[i].chara) : tr(kNavi[i].name);
}

int netCharOf(int chara, bool shadow) {
    if (!shadow || !charaHasShadow(chara)) return chara;
    int id = kCharaCount;
    for (int c = 0; c < chara; ++c) id += charaHasShadow(c);
    return id;
}

std::string RankPick::who() const {
    std::string t;
    for (int v : {c.chara, c.shadow ? 1 : 0, c.color, c.persona, c.glasses}) t += std::to_string(v) + ", ";
    return t + std::to_string(navi);
}

std::string RankPick::text() const {
    std::string t = who();
    for (int v : cond) t += ", " + std::to_string(v);
    return t;
}

std::optional<RankPick> RankPick::parse(const std::string& s) {
    std::vector<int> v;
    for (auto& t : splitList(s)) {
        const size_t sign = !t.empty() && t[0] == '-' ? 1 : 0;
        if (t.size() <= sign || t.size() > 5 || t.find_first_not_of("0123456789", sign) != std::string::npos) return std::nullopt;
        v.push_back(std::stoi(t));
    }
    if ((v.size() != 6 && v.size() != 6 + kRankConds) || v[0] < 0 || v[0] >= kCharaCount || v[2] < 0 || v[2] >= 32 || v[3] < 0 || v[3] >= 32 || v[4] < -1 || v[4] >= 32 || naviAt(v[5]) < 0) return std::nullopt;
    RankPick p;
    p.c = {v[0], v[1] == 1 && charaHasShadow(v[0]), v[2], v[3], v[4]};
    p.navi = v[5];
    for (size_t i = 6; i < v.size(); ++i) {
        if (v[i] < 0 || v[i] >= kConds[i - 6].count) return std::nullopt;
        p.cond[i - 6] = v[i];
    }
    return p;
}

void RankEntry::open(bool count) {
    phase_ = Phase::Open;
    end_ = End::None;
    counting_ = count;
    written_ = cancelled_ = false;
    since_ = now_;
    row_ = known_ ? kRowGo : 0;
}

void RankEntry::finish(End e) {
    phase_ = Phase::Idle;
    end_ = e;
    endAt_ = now_;
    press_ = 0;
    signal_ = 0;
    ++runs_;
}

bool RankEntry::tick(const IMemory& m, IMemoryWriter* w, const Where& at, const In& in) {
    now_ = in.now;
    press_ = 0;
    auto_ = in.on;
    const uint32_t edge = in.held & ~held_;
    held_ = in.held;
    const auto net = at.match.valid ? resolve(at.match, m) : std::nullopt, entry = at.entry.valid ? resolve(at.entry, m) : std::nullopt;
    auto i32 = [&](uint64_t a) { return readAs<int32_t>(m, a).value_or(-1); };
    if (!net || !entry) {
        ready_ = false;
        if (running()) finish(End::Failed);
        return false;
    }
    const int state = i32(*net + kState), step = i32(*net + kStep), entered = i32(*entry);
    entered_ = entered > 0 && !canEnter(entered);
    const bool waiting = entered_;  // もうエントリーしている
    menuAt_ = !in.menu || state != 1 ? -1 : menuAt_ < 0 ? now_ : menuAt_;
    const bool found = in.others && !others_ && entered_;  // 待っていた相手が、今見つかった
    others_ = in.others;
    rankMenu_ = in.scene && state == kStateRank && step == kStepMenu && i32(*net + kFresh) == 0 && i32(*net + kWindow) == kWindowMenu &&
                i32(*net + kAccept) == 1 && i32(*net + kPopupB) == 0;
    ready_ = (rankMenu_ || (menuAt_ >= 0 && now_ - menuAt_ >= kMenuSettle)) && (canEnter(entered) || (entered == kEntered && !others_)) && w;

    if (phase_ == Phase::Idle) {
        // 起動して、自動ログインが済んだあとの 1 回だけ
        if (state == 0) seenCond_.reset();  // つないでいない
        if (in.on && in.loggedIn && !asked_ && ready_ && menuAt_ >= 0 && !waiting && !in.busy) { asked_ = true; open(known_); return false; }
        // ゲームのキャラ選択で決めた内容を、次に使うものとして覚える
        if (state != kStateRank || step != kStepMenu || i32(*net + kFresh) != 0) return false;
        const auto got = registered(m, *net);
        if (!got) return false;
        const auto before = pick_.text();
        if (got->who() != seen_) {
            seen_ = got->who();
            pick_.c = got->c;
            pick_.navi = got->navi;
        }
        // 検索条件は、ゲームが起動のたびに初めの値へ戻すので、見ている間に変わったときだけ覚える
        if (const auto cond = gameConds(m, *net); cond && cond != seenCond_) {
            if (seenCond_) pick_.cond = *cond;
            seenCond_ = cond;
        }
        if (known_ && pick_.text() == before) return false;
        known_ = true;
        return true;
    }
    if (phase_ == Phase::Open) {
        if (found) { phase_ = Phase::Idle; return false; }   // 試合の操作を取らないように閉じる
        if (in.pressed || (edge && now_ > since_)) counting_ = false;
        if (counting_ && !ready_) counting_ = false;   // メニューから離れた
        if (counting_ && now_ - since_ >= kCount) { counting_ = false; phase_ = Phase::Start; }
        return false;
    }

    // ここから先は、ゲームのメニューを進めている間。本人が何か押したら、すぐにやめる
    if (phase_ == Phase::Start) {
        if (!ready_) { finish(End::Failed); return false; }
        // メニューを開く前に書く（登録が無いと、ゲームがキャラ選択へ行くため）。エントリー中なら、取り消したあとで
        if (!waiting && !write(m, *w, *net)) { finish(End::Failed); return false; }
        if (!rankMenu_) signal_ = kOpenMenu;
        phase_ = Phase::Menu;
        since_ = now_;
        okAt_ = -1;
        return false;
    }
    if (edge || in.busy) { finish(End::Stopped); return false; }
    if (others_ && entered_ && phase_ != Phase::Ask) { finish(End::Stopped); return false; }  // 相手が見つかった
    if (now_ - since_ > kLimit) { finish(End::Failed); return false; }
    if (phase_ == Phase::Menu) {
        if (state != 1 && (state != kStateRank || step == kStepSelect)) { finish(End::Failed); return false; }
        okAt_ = !rankMenu_ ? -1 : okAt_ < 0 ? now_ : okAt_;
        if (okAt_ < 0 || now_ - okAt_ < kSettle) return false;
        if (waiting && (cancelled_ || entered != kEntered)) { finish(End::Failed); return false; }
        if (!waiting && !written_) {
            if (!w || !write(m, *w, *net)) finish(End::Failed);
            okAt_ = now_;  // 書いた内容がメニューの写しに入るまで、もう一度待つ
            return false;
        }
        redraw_ = !waiting;
        signal_ = kEntry;  // エントリー中なら、取り消しの問いになる
        phase_ = waiting ? Phase::Cancel : Phase::Ask;
        since_ = now_;
        askAt_ = -1;
        slot_ = -1;
        seenAsk_ = false;
        return false;
    }
    if (phase_ == Phase::Cancel) {
        if (state != kStateRank || (step != kStepMenu && step != kStepAskCancel)) { finish(End::Failed); return false; }
        if (step == kStepAskCancel) { seenAsk_ = true; answer(m, at, kAskCancel, sizeof kAskCancel); return false; }
        if (!waiting) { cancelled_ = true; phase_ = Phase::Menu; since_ = now_; okAt_ = -1; }
        else if (seenAsk_) finish(End::Failed);
        return false;
    }
    if (state != kStateRank || (step != kStepMenu && step != kStepAsk)) { finish(End::Failed); return false; }
    if (step == kStepMenu) {
        if (seenAsk_ || entered_) finish(entered_ ? End::Entered : End::Failed);
        return false;
    }
    seenAsk_ = true;
    answer(m, at, kAskEntry, sizeof kAskEntry);
    return false;
}

bool RankEntry::write(const IMemory& m, IMemoryWriter& w, uint64_t net) {
    const int32_t v[6] = {netCharOf(pick_.c.chara, pick_.c.shadow), pick_.c.color, pick_.c.shadow ? 1 : 0, pick_.c.persona, pick_.c.glasses, pick_.navi};
    int32_t back[6] = {};
    static_assert(kRankConds == 6);
    const auto cond = gameConds(m, net);
    if (!cond) return false;  // 知らない形なので触らない
    if (*cond != pick_.cond) {
        int32_t c[kRankConds], cb[kRankConds] = {};
        for (int i = 0; i < kRankConds; ++i) c[i] = kConds[i].first + pick_.cond[i];
        if (!w.write(net + kCond, c, sizeof c) || !m.read(net + kCond, cb, sizeof cb) || std::memcmp(c, cb, sizeof c) != 0) return false;
    }
    seenCond_ = pick_.cond;
    return written_ = w.write(net + kPick, v, sizeof v) && m.read(net + kPick, back, sizeof back) && std::memcmp(v, back, sizeof v) == 0;
}

void RankEntry::answer(const IMemory& m, const Where& at, const char* want, size_t size) {
    auto i32 = [&](uint64_t a) { return readAs<int32_t>(m, a).value_or(-1); };
    const auto pop = resolve(at.popup, m);
    char name[sizeof kAskCancel] = {};
    if (!pop || i32(*pop + kPopupOpen) <= 0 || !m.read(*pop + kPopupName, name, size) || std::memcmp(name, want, size) != 0) {
        askAt_ = -1;
        return;  // 時間が来たらやめる
    }
    if (askAt_ < 0) askAt_ = now_;
    if (now_ - askAt_ > kAskLimit) { finish(End::Failed); return; }
    const double t = now_ - askAt_ - kPopupSettle;
    if (t < 0) return;
    if (const int slot = static_cast<int>(t / kPopupEvery); slot != slot_) {
        slot_ = slot;
        const int cur = i32(*pop + kPopupCursor);
        key_ = cur == 0 ? confirmButton(m, at.confirm) : cur == 1 ? (slot % 2 ? kLeft : kUp) : 0;
    }
    if (std::fmod(t, kPopupEvery) < kPressFor) press_ = key_;
}

RankEntry::Change RankEntry::onKey(MenuKey k) {
    if (phase_ != Phase::Open) return Change::None;
    if (counting_) { counting_ = false; return Change::None; }  // 最初の 1 回は、止めるだけ
    int dir = 0;
    switch (k) {
        case MenuKey::K8: case MenuKey::Up: row_ = (row_ + kRows - 1) % kRows; return Change::None;
        case MenuKey::K2: case MenuKey::Down: row_ = (row_ + 1) % kRows; return Change::None;
        case MenuKey::K0: case MenuKey::Backspace: phase_ = Phase::Idle; return Change::None;
        case MenuKey::K4: case MenuKey::Left: dir = -1; break;
        case MenuKey::K6: case MenuKey::Right: dir = 1; break;
        case MenuKey::K7: dir = -10; break;
        case MenuKey::K9: dir = 10; break;
        case MenuKey::K5: case MenuKey::Enter:
            if (row_ == kRowAuto) break;
            if (row_ != kRowGo) { row_ = kRowGo; return Change::None; }  // どの行でも、決定で「エントリーする」の行へ
            if (!ready_) return Change::None;
            phase_ = Phase::Start;
            if (known_) return Change::None;
            known_ = true;
            return Change::Pick;
        default: return Change::None;
    }
    if (row_ == kRowGo) return Change::None;
    if (row_ == kRowAuto) { auto_ = !auto_; return Change::Auto; }
    if (row_ >= kRowCond && row_ < kRowAuto) {
        const int i = kCondOrder[row_ - kRowCond], n = kConds[i].count;
        pick_.cond[i] = (pick_.cond[i] + (dir > 0 ? 1 : n - 1)) % n;
    } else if (row_ == kRowNavi) {
        const int at = std::max(0, naviAt(pick_.navi));
        pick_.navi = kNavi[((at + dir) % kNavis + kNavis) % kNavis].id;
    } else if (!turnPick(pick_.c, row_, dir, colors_)) {
        return Change::None;
    }
    known_ = true;
    return Change::Pick;
}

UiWindow RankEntry::window() const {
    UiWindow w;
    w.title = tr("ランクマにエントリー");
    w.caption = "RANKED MATCH";
    auto text = [&](std::string s, UiRow::Tone t) { UiRow r; r.kind = UiRow::Kind::Text; r.label = std::move(s); r.tone = t; w.rows.push_back(r); };
    int n = 0;
    auto field = [&](const char* label, std::string value, std::string sub = "", bool enabled = true) -> UiRow& {
        UiRow f;
        f.kind = UiRow::Kind::Field;
        f.label = label;
        f.value = std::move(value);
        f.sub = std::move(sub);
        f.enabled = enabled;
        f.selected = n++ == row_;
        w.rows.push_back(f);
        return w.rows.back();
    };
    if (counting_) text(trf("{0} 秒後にエントリーします。どれかボタンを押すと止まります", std::max(1, static_cast<int>(std::ceil(kCount - (now_ - since_))))), UiRow::Tone::Accent);
    const CharPick& c = pick_.c;
    const bool sh = charaHasShadow(c.chara), pe = charaHasPersona(c.chara);
    const std::string of = " / " + std::to_string(colors_);
    field(tr("キャラクター"), charaName(c.chara));
    field(tr("タイプ"), c.shadow ? tr("シャドウ") : tr("ノーマル"), sh ? "" : tr("固定"), sh);
    field(tr("カラー"), std::to_string(c.color + 1) + of);
    field(tr("ペルソナのカラー"), pe ? std::to_string(c.persona + 1) + of : tr("なし"), "", pe);
    field(tr("メガネ"), c.glasses < 0 ? tr("なし") : std::to_string(c.glasses + 1) + of);
    field(tr("ナビ"), naviName(pick_.navi));
    UiRow head;
    head.kind = UiRow::Kind::Section;
    head.label = tr("検索条件");
    w.rows.push_back(head);
    for (int i : kCondOrder) field(tr(kConds[i].name), tr(kConds[i].choice[pick_.cond[i]]));
    field(tr("起動したときに自動で"), auto_ ? tr("する") : tr("しない")).tone = auto_ ? UiRow::Tone::Good : UiRow::Tone::Dim;
    UiRow go;
    go.kind = UiRow::Kind::Button;
    go.label = entered_ ? tr("この内容でエントリーし直す") : tr("この内容でエントリーする");
    go.selected = row_ == kRowGo;
    go.enabled = ready_;
    w.rows.push_back(go);
    if (entered_ && others_) text(tr("対戦相手が見つかっています"), UiRow::Tone::Accent);
    else if (!ready_) text(tr("ログインしたあと、メインメニューかランクマのメニューで使えます"), UiRow::Tone::Dim);
    else if (entered_) text(tr("エントリー中です。解除して、すぐに入れ直します"), UiRow::Tone::Good);
    w.hints = {{"↑↓", tr("選ぶ")}, {"←→", tr("変える")}, {"A / Enter", tr("決定")}, {"B / Esc", tr("閉じる")},
               {tr("LB・RB / C・D / テンキー7・9"), tr("10 ずつ変える")}};
    auto& v = w.preview;
    v.chara = c.chara;
    v.color = c.color;
    v.persona = pe ? c.persona : -1;
    v.glasses = c.glasses;
    v.shadow = c.shadow;
    v.title = charaName(c.chara);
    return w;
}

std::string RankEntry::notice() const {
    if (running() && (cancelled_ || phase_ == Phase::Cancel)) return tr("エントリーし直しています（どれかボタンを押すとやめます）");
    if (running()) return tr("ランクマにエントリーしています（どれかボタンを押すとやめます）");
    if (now_ - endAt_ > kNoticeTime) return "";
    if (cancelled_ && (end_ == End::Stopped || end_ == End::Failed)) return tr("前のエントリーは解除しました。もう一度エントリーしてください");
    switch (end_) {
        case End::Entered: return trf("ランクマにエントリーしました（{0}）", netCharName(netCharOf(pick_.c.chara, pick_.c.shadow)));
        case End::Stopped: return tr("エントリーの自動操作をやめました");
        case End::Failed: return tr("自動でエントリーできませんでした。手で選んでください");
        case End::None: break;
    }
    return "";
}

}  // namespace p4im
