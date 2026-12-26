// 新しい版のお知らせの画面。聞くのはオフラインのメインメニューだけで、「アップデートする」を選ばれるまで何も変えない。
#include <algorithm>

#include "controller.hpp"
#include "i18n.hpp"
#include "version.hpp"

namespace p4im {

namespace {
constexpr int kMenuSettle = 60;   // メインメニューに着いてから聞くまでのフレーム数
constexpr int kAskGuard = 40;     // 出た直後は、連打で決まらないように決定を受け付けない
}

void Controller::openUpdate(bool asked) {
    closeTools();
    scene_.hideMenu();
    menu_.close();
    updateOpen_ = true;
    updateAsk_ = asked;
    updateGuard_ = asked ? kAskGuard : 0;
    updateRow_ = 0;
    if (!asked) return;
    const auto rows = updateRows();  // 自分から選ばないかぎり「あとで」
    int n = 0;
    for (auto& r : rows) {
        if (r.id == Up::None) continue;
        if (r.id == Up::Close) updateRow_ = n;
        ++n;
    }
}

void Controller::setUpdate(UpdateStage stage, const UpdateInfo& info) {
    update_.stage = stage;
    if (!info.version.empty()) update_.info = info;
    if (stage == UpdateStage::Loading) update_.percent = 0;
    updateRow_ = 0;
    updateGuard_ = std::max(updateGuard_, 10);
    if ((stage == UpdateStage::Done || stage == UpdateStage::InstallFailed) && !updateOpen_ && atMenu_ && !anyMenuOpen()) openUpdate(true);
}

void Controller::tickUpdate(const IMemory& mem) {
    const bool at = scene_.atMainMenu(mem, perm_);
    menuTicks_ = at ? menuTicks_ + 1 : 0;
    atMenu_ = menuTicks_ >= kMenuSettle;
    if (updateGuard_ > 0) --updateGuard_;
    if (updateOpen_ && (online_.battle() || (updateAsk_ && !at))) updateOpen_ = false;
    if (update_.stage == UpdateStage::Found && s_.update.check && !update_.asked && update_.info.version != s_.update.skip && atMenu_ && !anyMenuOpen()) {
        update_.asked = true;
        openUpdate(true);
    }
}

std::vector<Controller::UpdateRow> Controller::updateRows() const {
    std::vector<UpdateRow> out;
    auto text = [&](std::string s, UiRow::Tone t = UiRow::Tone::Normal) { UiRow r; r.kind = UiRow::Kind::Text; r.label = std::move(s); r.tone = t; out.push_back({Up::None, r}); };
    auto button = [&](Up id, const char* s) { UiRow r; r.kind = UiRow::Kind::Button; r.label = s; out.push_back({id, r}); };
    const auto& u = update_;
    const std::string v = "v" + u.info.version, now = "v" P4IM_VERSION;
    switch (u.stage) {
        case UpdateStage::Idle: text(trf("今の版: {0}", now)); button(Up::Check, tr("今すぐ確認する")); break;
        case UpdateStage::Checking: text(tr("新しい版があるか確認しています…")); break;
        case UpdateStage::Latest: text(trf("今の版（{0}）が最新です", now), UiRow::Tone::Good); button(Up::Check, tr("もう一度確認する")); break;
        case UpdateStage::CheckFailed: text(tr("確認できませんでした。インターネットにつながっているか確かめてください"), UiRow::Tone::Warn); button(Up::Check, tr("もう一度確認する")); break;
        case UpdateStage::Found:
            text(trf("新しい版 {0} が出ています（今は {1}）", v, now), UiRow::Tone::Accent);
            if (u.info.url.empty()) text(tr("この版は自動では入れ替えられません。公開ページから入れてください"));
            else {
                text(tr("アップデートしますか？ mod のファイルを入れ替えます。設定・カラー・曲はそのまま残り、ゲームを再起動すると新しい版になります"));
                button(Up::Install, tr("アップデートする"));
            }
            button(Up::Page, tr("変更点をブラウザで見る"));
            break;
        case UpdateStage::Loading: {
            text(trf("{0} をダウンロードしています", v));
            UiRow r;
            r.kind = UiRow::Kind::Field;
            r.label = tr("進み具合");
            r.percent = u.percent;
            r.value = std::to_string(u.percent) + "%";
            out.push_back({Up::None, r});
            break;
        }
        case UpdateStage::Done:
            text(trf("{0} に入れ替えました。ゲームを再起動すると新しい版になります", v), UiRow::Tone::Good);
            button(Up::Restart, tr("今すぐ再起動する"));
            break;
        case UpdateStage::InstallFailed:
            text(tr("入れ替えられませんでした。今の版のまま使えます（くわしくは p4u2im.log）"), UiRow::Tone::Warn);
            button(Up::Install, tr("もう一度試す"));
            button(Up::Page, tr("公開ページをブラウザで開く"));
            break;
    }
    if (updateAsk_ && u.stage == UpdateStage::Found) {
        button(Up::Close, tr("あとで"));
        button(Up::Skip, tr("この版はもう聞かない"));
        return out;
    }
    if (!updateAsk_) {
        UiRow r;
        r.kind = UiRow::Kind::Field;
        r.label = tr("起動時の確認");
        r.value = s_.update.check ? tr("オン") : tr("オフ");
        r.tone = s_.update.check ? UiRow::Tone::Good : UiRow::Tone::Dim;
        out.push_back({Up::Auto, r});
    }
    button(Up::Close, u.stage == UpdateStage::Done ? tr("あとで") : tr("閉じる"));
    return out;
}

UiWindow Controller::updateWindow() const {
    UiWindow w;
    w.title = tr("アップデート");
    w.caption = "v" P4IM_VERSION;
    auto rows = updateRows();
    int n = 0;
    for (auto& r : rows) {
        if (r.id != Up::None) r.row.selected = n++ == updateRow_;
        w.rows.push_back(std::move(r.row));
    }
    w.hints = {{"↑↓", tr("選ぶ")}, {"A / Enter", tr("決定")}, {"B / Backspace", tr("閉じる")}};
    return w;
}

void Controller::onUpdateKey(MenuKey k, const IMemory& mem, IMemoryWriter* writer) {
    if (!updateOpen_) return;
    std::vector<Up> ids;
    for (auto& r : updateRows()) if (r.id != Up::None) ids.push_back(r.id);
    const int n = static_cast<int>(ids.size());
    updateRow_ = std::clamp(updateRow_, 0, n - 1);
    const Up id = ids[static_cast<size_t>(updateRow_)];
    switch (k) {
        case MenuKey::K8: case MenuKey::Up: updateRow_ = (updateRow_ + n - 1) % n; return;
        case MenuKey::K2: case MenuKey::Down: updateRow_ = (updateRow_ + 1) % n; return;
        case MenuKey::K0: case MenuKey::Backspace: if (updateGuard_ == 0) updateOpen_ = false; return;
        case MenuKey::K4: case MenuKey::Left: case MenuKey::K6: case MenuKey::Right: if (id != Up::Auto) return; break;
        case MenuKey::K5: case MenuKey::Enter: break;
        default: return;
    }
    if (updateGuard_ > 0) return;
    switch (id) {
        case Up::Check: updateRequest_ = UpdateRequest::Check; break;
        case Up::Install: updateRequest_ = UpdateRequest::Install; break;
        case Up::Page: updateRequest_ = UpdateRequest::Page; break;
        case Up::Restart: requestRestart(mem, writer); break;
        case Up::Close: updateOpen_ = false; break;
        case Up::Skip:
            s_.update.skip = update_.info.version;
            pendingToolIni_.push_back({"update", "skip", s_.update.skip});
            updateOpen_ = false;
            break;
        case Up::Auto:
            s_.update.check = !s_.update.check;
            pendingToolIni_.push_back({"update", "check", s_.update.check ? "true" : "false"});
            break;
        case Up::None: break;
    }
}

}  // namespace p4im
