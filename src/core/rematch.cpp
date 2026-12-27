#include "rematch.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "i18n.hpp"

namespace p4im {

namespace {
constexpr int kSceneSelect = 7, kSceneBattle = 0xC, kSceneRoom = 0x19, kSceneResult = 0x1C;
// 対戦の状態の中の位置と値
constexpr uint64_t kState = 0, kStep = 4, kAccept = 0x1C, kPopupA = 0xAC, kPopupB = 0xBC;
constexpr int kStateRoom = 7, kStepRoom = 0x4F, kStepMatch = 0x53;
// 部屋の情報の中の位置
constexpr uint64_t kInRoom = 0x18430, kKind = 0x18460, kLocked = 0x1846A, kMembers = 0x18468, kCards = 0x18478, kCardStride = 0xA0, kSelf = 0x18978;
constexpr int kKindNormal = 0x10;
// 参加者の札の中の位置と印
constexpr uint64_t kCardState = 2, kCardId = 8, kCardFlags = 0x38, kCardOption = 0x40;
constexpr int kHere = 2;
constexpr uint32_t kSide = 1, kSeat = 2, kReady = 8, kChosen = 0x1000;
constexpr uint64_t kPick = 0x37C;                  // キャラ選択の一覧の中: 側ごとの進み具合（2 キャラ、4 タイプ、5 色、6 決定ずみ、7 ステージを選ぶ側、8 それを待つ側、9 終わり）
constexpr uint32_t kBtnB = 0x2000, kBtnD = 0x8000; // ゲームの入力のビット。決定とキャンセルは、ゲームの設定で B と D が入れ替わる
constexpr uint32_t kUp = 1, kRight = 2, kDown = 4, kLeft = 8;
constexpr int kConfirmIsD = 1;                     // 設定がこの値なら決定が D、ほかは B
// ゲームの確認の小窓の中の位置
constexpr uint64_t kPopupName = 0x20, kPopupOpen = 0x230, kPopupCursor = 0x274;
constexpr char kResultPopup[] = "RSLTPOP_", kAskSave[] = "RSLTPOP_ASK_REPLAY_SAVE";  // 結果の画面の小窓。保存するかの確認は 0 番が「はい」、1 番が「いいえ」
constexpr double kPopupSettle = 0.3, kPopupEvery = 0.3, kPopupTime = 4;
constexpr double kResultSettle = 0.3, kResultRetry = 3;
constexpr double kGuard = 0.7;                     // 出た直後は、連打で決まらないように受け付けない
constexpr double kAskTime = 12, kAgreedTime = 60, kRoomTime = 30, kSelectTime = 25;
constexpr double kRoomSettle = 0.6, kRetry = 3, kGone = 0.2;    // 部屋に戻ってから準備完了までの間（やめたいときに B を押せる時間）
constexpr int kTries = 3;
constexpr double kSelectSettle = 0.3, kPressEvery = 0.2, kPressFor = 0.08;
constexpr double kNoticeTime = 4;
constexpr int kRows = 3;                           // はい・はい（リプレイも保存）・いいえ
}  // namespace

uint32_t confirmButton(const IMemory& m, const AddrExpr& at) {
    const auto cfg = resolve(at, m);
    const int key = cfg ? readAs<int32_t>(m, *cfg).value_or(-1) : -1;
    return key < 0 || key > 2 ? 0 : key == kConfirmIsD ? kBtnD : kBtnB;
}

void Rematch::finish(End e) {
    phase_ = Phase::Idle;
    end_ = e;
    endAt_ = now_;
    ready_ = cover_ = false;
    press_ = 0;
    if (says_ == kRematchOn || says_ == kRematchYes) says_ = kRematchNo;
}

// リプレイを保存するかの確認に、選んでおいたとおりに答える。押すたびにカーソルの位置を読み直し、合っているときだけ決定する。
// ほかの案内・本人が何か押した・時間がかかったときは、本人に任せる
void Rematch::tickPopup(const IMemory& m, uint64_t pop, bool open, uint32_t edge) {
    if (!open) {
        if (popup_) { answered_ = true; popup_ = manual_ = false; }
        return;
    }
    char name[sizeof kAskSave] = {};
    const bool read = m.read(pop + kPopupName, name, sizeof name);
    if (!popup_) { popup_ = true; popAt_ = now_; popSlot_ = -1; }
    ask_ = read && std::memcmp(name, kAskSave, sizeof name) == 0;
    if (!ask_ || edge || now_ - popAt_ > kPopupTime) manual_ = true;
    const double t = now_ - popAt_ - kPopupSettle;
    if (manual_ || t < 0) return;
    if (const int slot = static_cast<int>(t / kPopupEvery); slot != popSlot_) {
        popSlot_ = slot;
        const int at = readAs<int32_t>(m, pop + kPopupCursor).value_or(-1), want = save_ ? 0 : 1;
        // 並びが縦か横かに関わらず動くように、交互に押す
        popKey_ = at == want ? confirm_ : at == 1 - want ? (slot % 2 ? (want ? kRight : kLeft) : (want ? kDown : kUp)) : 0;
    }
    if (std::fmod(t, kPopupEvery) < kPressFor) press_ = popKey_;
}

void Rematch::tick(const IMemory& m, const Where& at, const In& in) {
    now_ = in.now;
    press_ = 0;
    cover_ = false;
    const uint32_t edge = in.held & ~held_;
    held_ = in.busy ? ~0u : in.held;  // ほかのメニューを閉じるのに押したボタンを、取り消しと数えない
    peerSays_ = in.usable ? in.peerSays : kRematchOff;
    if (!in.on) {
        const bool was = phase_ != Phase::Idle;
        if (was) finish(End::Stopped);
        says_ = kRematchOff;
        asked_ = false;
        return;
    }
    if (in.scene == kSceneBattle || in.scene == kSceneSelect) asked_ = false;
    if (phase_ == Phase::Idle && !asked_) says_ = kRematchOn;

    const auto match = resolve(at.match, m), room = resolve(at.room, m);
    auto i32 = [&](uint64_t a) { return readAs<int32_t>(m, a).value_or(-1); };
    confirm_ = confirmButton(m, at.confirm);
    const uint32_t cancel = confirm_ == kBtnD ? kBtnB : kBtnD;
    if (open()) {  // 選ぶ画面の決定とキャンセルは、ゲームのメニューと同じボタン（結果の画面を送るつもりで押しても、断ったことにならないように）
        if (edge & confirm_) onKey(MenuKey::Enter, now_);
        else if (confirm_ && (edge & cancel)) onKey(MenuKey::Backspace, now_);
    }
    const int state = match ? i32(*match + kState) : -1, step = match ? i32(*match + kStep) : -1;
    const bool result = in.usable && in.scene == kSceneResult && state == kStateRoom && step == kStepMatch;

    if (phase_ == Phase::Idle) {
        if (!result || asked_ || in.busy || in.sent != kRematchOn || (in.peerSays != kRematchOn && in.peerSays != kRematchYes)) return;
        asked_ = true;
        phase_ = Phase::Ask;
        end_ = End::None;
        row_ = 0;
        since_ = now_;
        peer_ = in.peer;
        return;
    }
    // ここから先は、2 人だけの部屋に同じ相手がいる間だけ
    const uint64_t self = room ? readAs<uint64_t>(m, *room + kSelf).value_or(0) : 0;
    const uint32_t flags = self ? readAs<uint32_t>(m, self + kCardFlags).value_or(0) : 0;
    bool there = false;
    if (room && i32(*room + kInRoom) > 0 && readAs<uint8_t>(m, *room + kMembers).value_or(0) == 2)
        for (uint64_t i = 0; i < 8 && !there; ++i) {
            const uint64_t c = *room + kCards + kCardStride * i;
            there = readAs<uint16_t>(m, c + kCardState).value_or(0) == kHere && peer_ && readAs<uint64_t>(m, c + kCardId).value_or(0) == peer_;
        }
    if (!there || !self || state != kStateRoom) { finish(End::Stopped); return; }
    const auto pop = resolve(at.popup, m);
    const bool popOpen = pop && i32(*pop + kPopupOpen) != 0;

    switch (phase_) {
        case Phase::Ask:
        case Phase::Wait:
            if (!result) { finish(End::Stopped); return; }
            if (in.peerSays == kRematchNo || in.peerSays == kRematchOff) { finish(End::PeerNo); return; }
            if (now_ - since_ > kAskTime) { finish(End::Timeout); return; }
            if (phase_ == Phase::Wait && in.peerSays == kRematchYes && in.sent == kRematchYes) {
                phase_ = Phase::Agreed;
                since_ = now_;
                tries_ = 0;
                popup_ = answered_ = manual_ = ask_ = false;
                ++count_;
            }
            return;
        case Phase::Agreed:
            if (in.usable && in.peerSays == kRematchNo) { finish(End::PeerNo); return; }
            if (in.scene == kSceneRoom && step == kStepRoom) {
                phase_ = Phase::Room;
                since_ = now_;
                tries_ = 0;
                nextTry_ = 0;
            } else if (result) {
                // 結果の画面を送る。1 回押したら、しばらく様子を見る。小窓が一度出たら、もう押さない
                if (!pop) return;
                tickPopup(m, *pop, popOpen, edge);
                const double t = now_ - since_ - kResultSettle;
                if (!popup_ && !answered_ && t >= 0 && t < kResultRetry * kTries && std::fmod(t, kResultRetry) < kPressFor) press_ = confirm_;
                if (in.busy) press_ = 0;
                cover_ = !manual_;
            } else if (now_ - since_ > kAgreedTime || in.scene == kSceneSelect || in.scene == kSceneBattle) {
                finish(End::Stopped);
            } else {
                cover_ = !popOpen;
            }
            return;
        case Phase::Room:
        case Phase::Ready: {
            cover_ = !popOpen && i32(*match + kPopupA) == 0 && i32(*match + kPopupB) == 0;
            if (in.scene == kSceneSelect) { phase_ = Phase::Select; since_ = now_; return; }
            if (confirm_ && (edge & cancel)) { finish(End::Stopped); return; }
            if (now_ - since_ > kRoomTime) { finish(End::Timeout); return; }
            if (in.scene != kSceneRoom || step != kStepRoom) return;  // 試合へ移るところ
            if (now_ - since_ < kRoomSettle) return;
            if (flags & (kReady | kChosen)) { phase_ = Phase::Ready; seen_ = now_; return; }
            if (phase_ == Phase::Ready) {
                if (now_ - seen_ < kGone) return;
                if (tries_ > 0) { finish(End::Stopped); return; }  // 本人が準備完了を取り消した
                phase_ = Phase::Room;  // 前の試合の印が残っていただけ（相手が部屋へ戻ると消える）
            }
            // ゲーム自身が準備完了を受け付けるのと同じ条件
            const bool can = (flags & kSeat) && (readAs<uint32_t>(m, *room + kKind).value_or(0) & 0xF0) == kKindNormal && !(readAs<uint8_t>(m, *room + kLocked).value_or(0x20) & 0x20) &&
                             i32(*match + kAccept) > 0 && i32(*match + kPopupA) == 0 && i32(*match + kPopupB) == 0 && readAs<uint8_t>(m, self + kCardOption).value_or(9) <= 1;
            if (!can || in.busy || now_ < nextTry_) return;
            if (tries_++ >= kTries) { finish(End::Stopped); return; }
            nextTry_ = now_ + kRetry;
            ready_ = true;
            return;
        }
        case Phase::Select: {
            if (in.scene != kSceneSelect) { phase_ = Phase::Idle; end_ = End::None; return; }
            cover_ = !popOpen;
            if (!confirm_ || (edge & cancel)) { finish(End::Stopped); return; }  // 取り消しのボタンでだけ、手で選ぶのに戻る（ほかの入力はゲームに渡さない。hold）
            if (now_ - since_ > kSelectTime) { finish(End::Timeout); return; }
            const auto sel = resolve(at.select, m);
            const int pick = sel ? i32(*sel + kPick + 4 * (flags & kSide)) : -1;
            const double t = now_ - since_ - kSelectSettle;
            if (!in.busy && t >= 0 && (pick == 2 || pick == 4 || pick == 5 || pick == 7) && std::fmod(t, kPressEvery) < kPressFor) press_ = confirm_;
            return;
        }
        case Phase::Idle: return;
    }
}

void Rematch::onKey(MenuKey k, double now) {
    if (!open() || now - since_ < kGuard) return;
    switch (k) {
        case MenuKey::K8: case MenuKey::Up: if (phase_ == Phase::Ask) row_ = (row_ + kRows - 1) % kRows; return;
        case MenuKey::K2: case MenuKey::Down: if (phase_ == Phase::Ask) row_ = (row_ + 1) % kRows; return;
        case MenuKey::K0: case MenuKey::Backspace: finish(End::Stopped); return;
        case MenuKey::K5: case MenuKey::Enter:
            if (phase_ != Phase::Ask) return;
            if (row_ == kRows - 1) { finish(End::Stopped); return; }
            save_ = row_ == 1;
            phase_ = Phase::Wait;
            says_ = kRematchYes;
            return;
        default: return;
    }
}

UiWindow Rematch::window() const {
    UiWindow w;
    w.title = tr("再戦しますか？");
    w.caption = trf("あと {0} 秒", std::max(0, static_cast<int>(std::ceil(kAskTime - (now_ - since_)))));
    auto text = [&](const char* s, UiRow::Tone t) { UiRow r; r.kind = UiRow::Kind::Text; r.label = s; r.tone = t; w.rows.push_back(r); };
    if (phase_ == Phase::Wait) {
        text(tr("相手の返事を待っています…"), UiRow::Tone::Normal);
        w.hints = {{"Esc", tr("やめる")}};
        return w;
    }
    if (peerSays_ == kRematchYes) text(tr("相手は「はい」を選びました"), UiRow::Tone::Good);
    for (int i = 0; i < kRows; ++i) {
        UiRow r;
        r.kind = UiRow::Kind::Button;
        r.label = i == 0 ? tr("はい") : i == 1 ? tr("はい（リプレイも保存）") : tr("いいえ");
        r.selected = i == row_;
        w.rows.push_back(r);
    }
    w.hints = {{"↑↓", tr("選ぶ")}, {"Enter", tr("決定")}, {"Esc", tr("いいえ")}};
    return w;
}

std::string Rematch::notice() const {
    switch (phase_) {
        case Phase::Agreed: return !manual_ ? tr("再戦します") : ask_ ? tr("再戦します。リプレイを保存するか選んでください") : tr("再戦します。ゲームの案内を閉じてください");
        case Phase::Room: return tr("再戦: まもなく準備完了にします（キャンセルでやめる）");
        case Phase::Ready: return tr("再戦: 相手の準備完了を待っています");
        case Phase::Select: return tr("再戦: 前と同じキャラで決定します（キャンセルで手動に戻る）");
        default: break;
    }
    if (now_ - endAt_ > kNoticeTime) return "";
    switch (end_) {
        case End::PeerNo: return tr("相手が再戦を選ばなかったので、ふつうに部屋へ戻ります");
        case End::Stopped: return tr("再戦の自動操作をやめました");
        case End::Timeout: return tr("時間切れなので、再戦の自動操作をやめました");
        case End::None: break;
    }
    return "";
}

}  // namespace p4im
