#include "mod.hpp"

#include <map>
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include "../core/controller.hpp"
#include "input.hpp"
#include "music_picker.hpp"
#include "jukebox.hpp"
#include "log.hpp"
#include "memory.hpp"
#include "overlay.hpp"
#include "pad.hpp"
#include "restart.hpp"
#include "room_ready.hpp"
#include "crash_note.hpp"
#include "train_hook.hpp"
#include "updater.hpp"
#include "ui.hpp"
#include "../core/defaults.hpp"
#include "../core/i18n.hpp"
#include "../core/version.hpp"
#include "preview_build.hpp"
#include "steam_net.hpp"

namespace p4im::win {

namespace {
constexpr int kReload = 1000;
constexpr int kSkipBase = 2000;  // 対戦カードを飛ばすキー
constexpr int kArrowBase = 2100;  // キャラ変更メニューの矢印キー
constexpr int kMenuBase = 3000;  // + MenuKey

std::string readFileUtf8(const std::wstring& path, bool* ok) {
    std::ifstream f(std::filesystem::path(path), std::ios::binary);
    *ok = static_cast<bool>(f);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Windows の表示言語に合わせる（対応していない言語なら英語）
Lang windowsLang() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH];
    return LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), name, LOCALE_NAME_MAX_LENGTH, 0) > 0 ? langFromLocale(narrow(name)) : Lang::En;
}
}  // namespace

struct Mod::Impl {
    std::wstring dir, iniPath;
    std::string iniText;
    bool enabled = true;
    std::unique_ptr<Controller> ctl;
    ProcessMemory mem;
    ProcessWriter writer;
    Overlay overlay;
    Hotkeys keys;
    IDirect3DDevice9* device = nullptr;
    LARGE_INTEGER freq{}, start{};
    int warningCount = 0;
    uint32_t padPrev = 0;
    int arrowRepeat = 0;
    bool ignoreGamePad = false;  // XInput のパッドはゲーム側の入力にも出るので、二重に数えない
    bool gamePadTried = false, threadLogged = false;
    int padRepeat = 0;
    int skippedLogged = 0, onlineSkipLogged = 0, delayRoundLogged = 0, joinLogged = 0, rematchLogged = 0, rankLogged = 0;
    TrainHook trainHook;
    int trainLogged = 0;
    int roomModsLogged = 0;
    AutoLogin::State loginLogged = AutoLogin::State::Waiting;
    std::atomic<DWORD> drawThread{0};  // 描画のスレッド
    std::atomic<bool> cutinSkipLogged{false};
    std::string cutinNote;
    int cutins = 0, cutinsMade = 0;  // 今の読み込みで来たカットイン用の色の表と、そのうち自作カラーにした数
    bool delayFailLogged = false;
    std::string sceneMsg;
    float uiScale = 1.0f;
    UiTheme theme;
    UiAnim anim;
    SteamNet steam, roomNet{kRoomChannel};
    float coverShown = 0;      // 「再戦」の画面の出方（0〜1）
    std::string coverText;
    int coverStage = 0;
    int shareLogged = 0, shareNotes = 0;
    std::string shareNoteLogged;
    PreviewData preview;        // メニューの絵（初めて開いたときに読む）
    bool previewTried = false;
    PreviewBuilder previewMaker;
    bool blocked = false;       // ゲームの版が違うので、何もしない（はじめに知らせだけ出す）
    int menuShown = 0;
    Updater updater;            // 新しい版の確認
    bool updateTried = false;
    std::vector<std::pair<std::string, std::string>> dummyVals;  // まだ保存していないダミーの設定
    double dummyValsAt = 0;
    double lastDraw = 0;
    std::map<int, std::string> keyNames;
    std::vector<int> ownKeys;   // mod の機能に使うキー（VK_*。位置合わせのキーは除く）
    Jukebox jukebox;
    PerfLog perf;
    PerfInfo perfInfo;
    double perfAt = 0, perfEnd = 0;
    MusicPicker picker;         // 曲を選ぶ画面（開いている間、mod のキーとパッドは止める）
    std::string colorText;      // p4u2im_colors.ini の中身
    double colorAt = 0;         // 色を最後に変えたとき
    bool colorPending = false;

    // メニューの絵とゲームの元の色を読む。ファイルがまだ無ければ false
    bool loadPreview() {
        if (previewTried) return true;
        std::string bytes = readFileUtf8(dir + L"\\p4u2im_preview.dat", &previewTried);
        if (previewTried && !preview.load(std::move(bytes))) Log::line(tr("p4u2im_preview.dat の中身がおかしいので、メニューに絵は出ません"));
        return previewTried;
    }

    double now() {
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return static_cast<double>(t.QuadPart - start.QuadPart) / static_cast<double>(freq.QuadPart);
    }

    void build() {
        bool ok = false;
        iniText = readFileUtf8(iniPath, &ok);
        const Ini own = Ini::parse(iniText);
        Ini ini = defaultIni();
        std::vector<std::string> ignored;
        ini.overlay(userSettings(own, &ignored));  // 使うのは、変えてよい設定だけ
        setLang(langFromCode(lower(ini.get("general", "language", "auto"))).value_or(windowsLang()));
        if (!ok) {  // 初めて: 説明つきの設定ファイルを作る
            iniText = iniTemplate();
            std::ofstream f(std::filesystem::path(iniPath), std::ios::binary | std::ios::trunc);
            f << iniText;
            Log::line(f ? tr("設定ファイル p4u2im.ini を作りました") : tr("p4u2im.ini に書き込めません"));
        }
        enabled = ini.getBool("general", "enabled", true);
        uiScale = static_cast<float>(ini.getDouble("general", "ui_scale", 1.0));
        theme = {};
        const std::string accent = ini.get("general", "ui_accent");
        if (accent.size() == 6 && accent.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos)
            theme.accent = 0xFF000000 | std::stoul(accent, nullptr, 16);
        std::vector<std::string> warn;
        auto layout = GameLayout::fromIni(ini, &warn);
        auto settings = Settings::fromIni(ini, &warn);
        warningCount = static_cast<int>(warn.size());
        for (auto& w : warn) Log::line(trf("設定の警告: {0}", w));
        if (!ignored.empty()) {
            std::string names;
            for (size_t i = 0; i < ignored.size() && i < 5; ++i) names += (i ? ", " : "") + ignored[i];
            Log::line(trf("p4u2im.ini では変えられない項目があったので、使いませんでした（{0} 件）: {1}", ignored.size(), names));
        }
        blocked = !isKnownGame();
        if (blocked) Log::line(tr("ゲームの版が想定と違うので、この mod は何もしません。新しい版の mod を待ってください"));
        const UpdateState keep = ctl ? ctl->updateState() : UpdateState{};
        ctl = std::make_unique<Controller>(settings, layout);
        ctl->keepUpdate(keep);
        ctl->setRecordDir(std::filesystem::path(dir) / L"p4u2im_rec");
        bool hasColors = false;
        colorText = readFileUtf8(dir + L"\\p4u2im_colors.ini", &hasColors);
        if (!hasColors) colorText = "; " + std::string(tr("カラー編集で作った色。1 行が「キャラ番号.カラー番号.body（体）/ persona（ペルソナ）」の調整です")) + "\n[colors]\n[files]\n";
        ctl->loadColors(colorText);
        ctl->setShareTransport(&steam);
        ctl->setRoomTransport(&roomNet);
        ctl->setNameOf([this](uint64_t id) { return steam.nameOf(id); });
        ctl->setPaletteSource([this](int c, int col, bool persona, PaletteColors& p) { return preview.palette(c, col, persona, p); });
        if (enabled && !blocked && settings.color.configured()) {
            std::vector<std::string> bad;
            ctl->setPaletteDir(std::filesystem::path(dir) / L"p4u2im_palettes", &bad);
            for (auto& b : bad) Log::line(trf("パレットを読めません: {0}", b));
        }
        ctl->music().setDir(std::filesystem::path(dir) / L"p4u2im_music");
        ctl->music().refresh();
        colorPending = false;
        bool hasLog = false;
        ctl->online().loadLog(readFileUtf8(dir + L"\\p4u2im_rank.csv", &hasLog));
        skippedLogged = onlineSkipLogged = delayRoundLogged = joinLogged = rematchLogged = rankLogged = roomModsLogged = 0;
        delayFailLogged = false;
        sceneMsg.clear();

        keys.clear();
        keyNames.clear();
        ownKeys.clear();
        struct { const char* key; const char* def; int id; } binds[] = {
            {"panel", "F1", static_cast<int>(Action::TogglePanel)},
            {"hitboxes", "F2", static_cast<int>(Action::ToggleHitboxes)},
            {"frame_meter", "F3", static_cast<int>(Action::ToggleFrameMeter)},
            {"net", "F4", static_cast<int>(Action::ToggleNet)},
            {"damage", "F5", static_cast<int>(Action::ToggleDamage)},
            {"calibrate", "", static_cast<int>(Action::CalibToggle)},
            {"calibrate_save", "F9", static_cast<int>(Action::CalibSave)},
            {"reload", "F10", kReload},
            {"reset_damage", "DELETE", static_cast<int>(Action::ResetDamage)},
            {"dummy_actions", "F11", static_cast<int>(Action::ToggleDummy)},
            {"char_change", "HOME", static_cast<int>(Action::ToggleChar)},
            {"tools", "TAB", static_cast<int>(Action::ToggleTools)},
            {"save_state", "F6", static_cast<int>(Action::SaveState)},
            {"load_state", "F7", static_cast<int>(Action::LoadState)},
            {"pause", "F8", static_cast<int>(Action::TogglePause)},
            {"step", "F9", static_cast<int>(Action::StepFrame)},
            {"calib_left", "LEFT", static_cast<int>(Action::CalibLeft)},
            {"calib_right", "RIGHT", static_cast<int>(Action::CalibRight)},
            {"calib_up", "UP", static_cast<int>(Action::CalibUp)},
            {"calib_down", "DOWN", static_cast<int>(Action::CalibDown)},
            {"calib_bigger", "PAGEUP", static_cast<int>(Action::CalibScaleUp)},
            {"calib_smaller", "PAGEDOWN", static_cast<int>(Action::CalibScaleDown)},
            {"calib_flip_x", "HOME", static_cast<int>(Action::CalibFlipX)},
            {"calib_flip_y", "END", static_cast<int>(Action::CalibFlipY)},
        };
        for (auto& b : binds) {
            const std::string name = ini.get("keys", b.key, b.def);
            int vk = vkFromName(name);
            keyNames[b.id] = vk ? name : "";
            if (vk && (b.id < static_cast<int>(Action::CalibToggle) || b.id > static_cast<int>(Action::CalibSave))) ownKeys.push_back(vk);
            keys.bind(b.id, vk);
        }
        // 対戦カードを飛ばすキー（移動以外の文字・数字と、Enter・Space）
        keys.bind(kSkipBase, VK_RETURN);
        keys.bind(kSkipBase, VK_SPACE);
        for (int vk = '0'; vk <= 'Z'; ++vk) {
            if ((vk > '9' && vk < 'A') || vk == 'W' || vk == 'A' || vk == 'S' || vk == 'D') continue;  // 移動のキーは除く
            keys.bind(kSkipBase, vk);
        }
        // 設定メニューのキー（メニューを開いているときだけ使う）
        for (int n = 0; n <= 9; ++n) { keys.bind(kMenuBase + n, VK_NUMPAD0 + n); keys.bind(kMenuBase + n, '0' + n); }
        for (int i = 0; i < 4; ++i) keys.bind(kMenuBase + static_cast<int>(MenuKey::BtnA) + i, 'A' + i);
        keys.bind(kMenuBase + static_cast<int>(MenuKey::Dot), VK_DECIMAL);
        keys.bind(kMenuBase + static_cast<int>(MenuKey::Enter), VK_RETURN);
        keys.bind(kMenuBase + static_cast<int>(MenuKey::Backspace), VK_BACK);
        keys.bind(kMenuBase + static_cast<int>(MenuKey::K0), VK_ESCAPE);  // 1 つ戻る・閉じる。技の入力中は、文字を消さずにやめる
        // 矢印キーは位置合わせの操作と重なるので、メニューが開いている間だけ使う
        keys.bind(kArrowBase + 0, VK_UP);
        keys.bind(kArrowBase + 1, VK_DOWN);
        keys.bind(kArrowBase + 2, VK_LEFT);
        keys.bind(kArrowBase + 3, VK_RIGHT);
        Log::line("P4U2 Improvement Mod v" P4IM_VERSION ": " + trf("設定を読み込みました（警告 {0} 件）", warningCount));
    }

    void menuKey(MenuKey k) {
        if (ctl->rematch().open()) ctl->onRematchKey(k, now());
        else if (ctl->rankEntry().open()) ctl->onRankKey(k);
        else if (ctl->updateOpen()) ctl->onUpdateKey(k);
        else if (ctl->toolsOpen()) ctl->onToolKey(k, mem, &writer);
        else if (ctl->scene().menuOpen()) ctl->onCharKey(k, mem, &writer);
        else ctl->onMenuKey(k);
    }

    // パッド: 対戦カードのスキップと、メニューの操作
    void pollPad() {
        uint32_t b = padButtons();
        const uint32_t g = gamePadBits();
        if (b) ignoreGamePad = true;
        else if (!g) ignoreGamePad = false;
        if (!ignoreGamePad) b = gameBitsToPad(g);
        const uint32_t edge = b & ~padPrev;
        constexpr uint32_t kDirs = 0x030F;    // 十字キー（上 1・下 2・左 4・右 8）と LB・RB
        constexpr uint32_t kSkip = 0x3FFF0;   // 方向以外の全部のボタン
        uint32_t act = edge;
        if ((b & kDirs) && b == padPrev) {    // 押し続けたら連続で動かす
            if (++padRepeat > 20 && padRepeat % 5 == 0) act |= b & kDirs;
        } else {
            padRepeat = 0;
        }
        padPrev = b;
        if (picker.open()) return;
        if (edge & kSkip) ctl->setPressed(true);
        const uint32_t bits = g | xinputToGameBits(padButtons());
        const bool capture = ctl->capturing();
        ctl->setKeyboard(keyboardGameBits());
        ctl->onPad(bits, mem, &writer);
        if (capture && !ctl->menuEditing()) {
            // ツールの画面で入力を読み取っている（onPad が扱う）
        } else if (ctl->menuEditing()) {  // 技の入力中は、方向とボタンをそのまま技として読む
            ctl->onMenuPad(bits);
        } else if (ctl->anyMenuOpen()) {
            static constexpr struct { uint32_t bit; MenuKey key; } map[] = {
                {1, MenuKey::Up}, {2, MenuKey::Down}, {4, MenuKey::Left}, {8, MenuKey::Right},
                {0x0100, MenuKey::K7}, {0x0200, MenuKey::K9}, {0x1000, MenuKey::Enter}, {0x2000, MenuKey::Backspace},
                {0x0010, MenuKey::K0}};  // START = 閉じる
            if ((edge & 0x0020) && !ctl->rematch().open()) ctl->switchMenu(mem);
            else for (auto& m : map) {
                // 再戦の画面のボタンは、ゲームのメニューと同じ割り当てで rematch 側が読む
                if (ctl->rematch().open() && ctl->rematch().confirm() && (m.bit & 0x3010)) continue;
                if (act & m.bit) menuKey(m.key);
            }
        } else if ((edge & 0x0020) && (ctl->replayTaking() || (ctl->perm().overlay && ctl->gameFrozen()))) {  // ポーズ中の BACK
            ctl->switchMenu(mem);
        }
    }

    // 新しい版の確認。起動して少したってから 1 回と、ツールで頼まれたとき。知らせるだけで、ファイルは取らない
    void tickUpdate() {
        if (!updateTried && now() > 5) {
            updateTried = true;
            if (ctl->settings().update.check) startCheck();
        }
        switch (ctl->takeUpdateRequest()) {
            case UpdateRequest::Check: startCheck(); break;
            case UpdateRequest::Page: openBrowser(updatePageUrl(ctl->updateState().info.version)); break;
            case UpdateRequest::None: break;
        }
        const auto e = updater.take();
        if (!e) return;
        ctl->setUpdate(e->stage, e->info);
        switch (e->stage) {
            case UpdateStage::Latest: Log::line(tr("アップデート: 今の版が最新です")); break;
            case UpdateStage::Found: Log::line(trf("アップデート: 新しい版 {0} が出ています", "v" + e->info.version)); break;
            case UpdateStage::CheckFailed: Log::line(trf("アップデート: 確認できませんでした: {0}", e->log)); break;
            default: break;
        }
    }
    void startCheck() {
        if (updater.busy()) return;
        updater.check(P4IM_VERSION);
        ctl->setUpdate(UpdateStage::Checking);
    }

    void afterTick() {
        ctl->stages().mark(N_("判定とトレーニング"));
        tickUpdate();
        ctl->stages().mark(N_("アップデートの確認"));
        SYSTEMTIME t;
        GetLocalTime(&t);
        char stamp[32];
        sprintf_s(stamp, "%04u-%02u-%02u %02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        ctl->online().setClock(stamp);  // 次の tick で付ける日時
        setPadBlocked(ctl->anyMenuOpen() || picker.open() || ctl->replayTaking());  // リプレイの操作中は、再生の操作（早送りなど）が動かないようにする
        // ツールはどこでも開けるので、mod のキーはゲームに渡さない（標準の設定では TAB が START と重なっている）
        const bool own = ctl->settings().tools.enabled;
        setReservedKeys(own ? ownKeys : std::vector<int>{});
        if (const auto note = ctl->takeReplayNote(); !note.empty()) {
            Log::line(note);
            watchCrash(5000);
        }
        const auto sink = ctl->replaySink();
        setInputSink(sink ? reinterpret_cast<uint16_t*>(static_cast<uintptr_t>(*sink)) : nullptr);
        // 再戦。準備完了はゲームの関数で、結果の画面とキャラ選択は決定ボタンで進める
        setAutoPress(ctl->rematch().press() | ctl->rankEntry().press());
        setPadHold(ctl->rematch().hold());
        setInputDelay(ctl->practiceDelay());
        if (ctl->takeRoomReady()) {
            const bool ok = gamePadThread() == GetCurrentThreadId() && pickRoomReady();
            Log::line(ok ? tr("再戦: 準備完了を選びました") : tr("再戦: 準備完了を選べませんでした。手で選んでください"));
        }
        // 自動ログイン。頼むのは、起動してから 1 回だけ
        auto& login = ctl->autoLogin();
        if (login.take()) {
            const bool ok = gamePadThread() == GetCurrentThreadId() && pickLogin();
            if (!ok) login.refused();
            Log::line(ok ? tr("自動ログイン: ログインを始めます") : tr("自動ログイン: ログインを始められませんでした"));
        }
        if (login.state() != loginLogged) {
            if (loginLogged == AutoLogin::State::Asked && login.state() == AutoLogin::State::Done) Log::line(trf("自動ログイン: ログインしました（{0} 秒）", std::to_string(static_cast<int>(login.seconds() + 0.5))));
            if (loginLogged == AutoLogin::State::Asked && login.state() == AutoLogin::State::Failed) Log::line(tr("自動ログイン: ログインできませんでした"));
            loginLogged = login.state();
        }
        // ランクマッチのエントリー。ゲームのメニューの項目を、代わりに選ぶ
        auto& rank = ctl->rankEntry();
        if (rank.takeRedraw() && !(gamePadThread() == GetCurrentThreadId() && redrawRankInfo())) Log::line(tr("ランクマのメニューの「キャラクター」の表示を新しくできませんでした（登録はできています）"));
        if (const int what = rank.take()) {
            const bool ok = gamePadThread() == GetCurrentThreadId() && pickRank(what);
            if (!ok) rank.refused();
            else if (what == RankEntry::kOpenMenu) Log::line(tr("ランクマのエントリーを始めます"));
        }
        if (const int n = rank.runs(); n != rankLogged) {
            using E = RankEntry::End;
            if (n > rankLogged) Log::line(rank.end() == E::Entered ? rank.swapping() ? tr("内容を変えて、エントリーし直しました") : tr("ランクマにエントリーしました") : rank.end() == E::Stopped ? tr("エントリーの自動操作をやめました") : tr("自動でエントリーできませんでした。手で選んでください"));
            rankLogged = n;
        }
        if (const int n = ctl->rematch().count(); n != rematchLogged) {
            if (n > rematchLogged) Log::line(tr("再戦: 2 人とも再戦を選びました"));
            rematchLogged = n;
        }
        saveChanges(ctl->takeToolIni());
        saveMatches();
        ctl->stages().mark(N_("操作の反映"));
        saveFlow();
        ctl->stages().mark(N_("記録の保存"));
        tickBgm();
        ctl->stages().mark(N_("曲"));
        if (const int st = !ctl->share().connected() ? 0 : 1; st != shareLogged) {
            shareLogged = st;
            if (st) Log::line(tr("共有: 相手も同じ mod です"));
        }
        if (const auto note = ctl->shareNote(); !note.empty() && note != shareNoteLogged && shareNotes < 200) {
            shareNoteLogged = note;
            ++shareNotes;
            Log::line(note);
        }
        const auto& dl = ctl->netDelay();
        if (dl.rounds() != delayRoundLogged) {
            delayRoundLogged = dl.rounds();
            if (dl.rounds() && dl.agreed()) Log::line(trf("入力遅延: ラウンド {0} は {1}F", dl.rounds(), delayFrames(dl.current())));
        }
        if (const int n = ctl->joins().joined(); n != joinLogged) {  // 名前は書かない
            if (n > joinLogged) Log::line(tr("対戦中に、部屋へ誰かが入ってきました"));
            joinLogged = n;
        }
        if (const int n = ctl->roomMods().found(); n != roomModsLogged) {  // 名前は書かない
            if (n > roomModsLogged) Log::line(tr("部屋で、同じ mod を入れている人を見つけました"));
            roomModsLogged = n;
        }
        const auto& ts = ctl->trainSet();
        trainHook.apply(ts.out());
        if (const int st = ts.failed() ? 4 : ts.used() ? 3 : ts.out().hook && trainHook.asked() == TrainAsked::Game ? 5 : ts.agreed() ? 2 : ts.out().hook ? 1 : 0; st != trainLogged) {
            trainLogged = st;
            static const char* const text[] = {nullptr, N_("個別設定: 相手もオンです"), N_("個別設定: 相手と値が決まりました"), N_("個別設定: 選んだ値を使い始めました"),
                                               N_("個別設定: 相手とそろわなかったので、ゲームの値に戻しました"), N_("個別設定: 間に合わなかったので、この試合はゲームの値を使います")};
            if (text[st]) Log::line(tr(text[st]));
            if (st && ts.out().hook && !trainHook.hooked()) Log::line(tr("個別設定: ゲームに差し込めませんでした"));
        }
        if (dl.failed() != delayFailLogged) {
            delayFailLogged = dl.failed();
            if (dl.failed()) Log::line(tr("入力遅延: 相手とそろわなかったので、この試合はゲームのまま（3F）に戻します"));
        }
        if (std::string made; previewMaker.tick(&made) && (made.empty() || !preview.load(std::move(made))))
            Log::line(tr("メニューの絵を作れませんでした。絵なしで続けます"));
        if (ctl->colorsChanged()) { ctl->colorsSaved(); colorPending = true; colorAt = now(); }
        if (colorPending && (!ctl->toolsOpen() || now() - colorAt > 0.5)) flushColors();
        if (ctl->consumeMusicPick()) picker.start(std::filesystem::path(dir) / L"p4u2im_music", widen(tr("曲を追加")), widen(tr("曲")));
        if (const auto got = picker.take()) ctl->musicAdded(mem, got->names, got->failed);
        if (ctl->consumeRestart()) {
            flushDummy();
            flushColors();
            Log::line(tr("メニューからゲームを再起動します"));  // 途中で止められても残るように、先に書く
            if (!restartGame()) Log::line(trf("ゲームを再起動できませんでした（{0}）", GetLastError()));
        }
        // ダミーの設定は、変える手が止まるかメニューを閉じたら保存する
        auto vals = ctl->takeDummyIni();
        if (!vals.empty()) { dummyVals = std::move(vals); dummyValsAt = now(); }
        if (!ctl->menuOpen() || now() - dummyValsAt > 0.5) flushDummy();
        if (ctl->scene().skipped() != skippedLogged) {
            skippedLogged = ctl->scene().skipped();
            Log::line(tr("対戦カードを飛ばしました"));
        }
        if (ctl->scene().onlineSkipped() != onlineSkipLogged) {
            onlineSkipLogged = ctl->scene().onlineSkipped();
            Log::line(tr("オンラインの対戦カードを飛ばしました（相手も同じ設定です）"));
        }
        if (ctl->scene().message() != sceneMsg) {
            sceneMsg = ctl->scene().message();
            if (!sceneMsg.empty()) Log::line(trf("キャラ変更: {0}", sceneMsg));
        }
    }

    // 曲の即変更。読み込みを頼み、終わったら鳴らす
    void tickBgm() {
        const bool allowed = ctl->bgmAllowed();
        if (auto id = jukebox.busy() ? std::nullopt : ctl->takeBgm()) {
            std::string err;
            if (!(isMusicFile(*id) ? jukebox.startFile(*id, ctl->music().path(*id), &err) : jukebox.start(*id, &err))) { ctl->bgmResult(err); ctl->bgmFailed(); }
        }
        const auto r = jukebox.tick(allowed);
        if (r == Jukebox::Result::Done) {
            if (ctl->perm().trainingWrites && !isMusicFile(jukebox.id())) ctl->scene().setBgm(mem, writer, jukebox.id());  // 読み直したあとも同じ曲にする
            ctl->bgmResult(tr("曲を変えました"));
        } else if (r == Jukebox::Result::Failed && allowed) {
            ctl->bgmResult(jukebox.problem().empty() ? tr("曲を変えられませんでした") : jukebox.problem());
            ctl->bgmFailed();
        }
    }

    void flushColors() {
        if (!colorPending) return;
        colorPending = false;
        const std::string text = ctl->saveColors(colorText);
        std::ofstream f(std::filesystem::path(dir + L"\\p4u2im_colors.ini"), std::ios::binary | std::ios::trunc);
        if (!f) { Log::line(tr("p4u2im_colors.ini に書き込めません")); return; }
        f << text;
        colorText = text;
    }

    void flushDummy() {
        if (dummyVals.empty()) return;
        saveDummy(dummyVals);
        dummyVals.clear();
    }

    void saveDummy(const std::vector<std::pair<std::string, std::string>>& vals) {
        bool ok = false;
        std::string text = readFileUtf8(iniPath, &ok);  // ゲーム中に手で書き換えた分を消さない
        if (!ok) text = iniText;
        for (auto& [k, v] : vals) text = Ini::setValue(text, "dummy", k, v);
        std::ofstream f(std::filesystem::path(iniPath), std::ios::binary | std::ios::trunc);
        if (!f) { Log::line(tr("p4u2im.ini に書き込めません")); return; }
        f << text;
        iniText = text;
    }

    void saveCalibration() {
        std::string text = iniText;
        for (auto& [k, v] : ctl->projectionIniValues()) text = Ini::setValue(text, "hitbox", k, v);
        std::ofstream f(std::filesystem::path(iniPath), std::ios::binary | std::ios::trunc);
        if (!f) { Log::line(tr("p4u2im.ini に書き込めません")); return; }
        f << text;
        iniText = text;
        Log::line(tr("判定の位置合わせの値を保存しました"));
    }

    // オンラインの試合の記録（p4u2im_rank.csv）に足す
    void saveMatches() {
        const auto ms = ctl->online().takeMatches();
        if (ms.empty()) return;
        const std::filesystem::path path(dir + L"\\p4u2im_rank.csv");
        std::error_code ec;
        const bool fresh = !std::filesystem::exists(path, ec);
        std::ofstream f(path, std::ios::binary | std::ios::app);
        if (!f) { Log::line(tr("p4u2im_rank.csv に書き込めません")); return; }
        if (fresh) f << "\xEF\xBB\xBF" << matchCsvHeader() << "\r\n";
        for (auto& m : ms) f << matchCsvLine(m) << "\r\n";
    }

    // カクつきの記録（p4u2im_perf.csv）。フレームの頭から mod の処理が終わるまでの時間を渡す
    void tickPerf(double from) {
        if (!ctl->settings().online.perfLog) return;
        const bool on = ctl->fighting();
        perf.tick(on, from, now() - from, on && from >= perfAt ? (perfAt = from + 1, perfInfo = ctl->perfInfo()) : perfInfo, ctl->stages().longest());
        perfEnd = now();
        appendCsv(L"\\p4u2im_slow.csv", perfSlowHeader(), perf.takeSlow());
        if (const auto line = perf.take(); !line.empty()) appendCsv(L"\\p4u2im_perf.csv", perfCsvHeader(), {line});
    }

    void appendCsv(const wchar_t* name, const std::string& header, const std::vector<std::string>& lines) const {
        if (lines.empty()) return;
        const std::filesystem::path path(dir + name);
        std::error_code ec;
        const bool fresh = !std::filesystem::exists(path, ec);
        std::ofstream f(path, std::ios::binary | std::ios::app);
        if (!f) return;
        if (fresh) f << "\xEF\xBB\xBF" << header << "\r\n";
        for (auto& l : lines) f << l << "\r\n";
    }

    // 計測用の記録（p4u2im_flow.txt）に足す。[online] flow_log = true のときだけ行が来る
    void saveFlow() {
        const auto lines = ctl->flow().takeLines();
        if (lines.empty()) return;
        std::ofstream f(std::filesystem::path(dir + L"\\p4u2im_flow.txt"), std::ios::binary | std::ios::app);
        for (auto& l : lines) f << l << "\r\n";
    }

    // パネルの下に出すキーの案内。今のモードで使えるものだけ
    std::vector<UiHint> panelHints() const {
        const auto& v = ctl->view();
        const auto& p = ctl->perm();
        std::vector<UiHint> hs{{key(Action::TogglePanel), tr("閉じる")}};
        const bool offline = p.category == ModeCategory::Training || p.category == ModeCategory::Replay ||
                             p.category == ModeCategory::OfflineVersus || p.category == ModeCategory::OfflineOther;
        if (!offline || ctl->online().connected()) {
            const char* next = !ctl->online().battle() || !v.net ? tr("回線・戦績") : v.netGraph ? tr("グラフを隠す") : tr("回線・戦績を隠す");
            hs.push_back({key(Action::ToggleNet), next, true, v.net});
        }
        if (p.overlay) {
            hs.push_back({key(Action::ToggleHitboxes), tr("判定"), true, v.hitboxes});
            hs.push_back({key(Action::ToggleFrameMeter), tr("フレーム"), true, v.frameMeter});
            hs.push_back({key(Action::ToggleDamage), tr("ダメージ"), true, v.damage});
        }
        if (p.trainingWrites) {
            if (ctl->dummyConfig().configured()) hs.push_back({key(Action::ToggleDummy), tr("ダミー"), true, ctl->dummyOn()});
            if (!ctl->quickReady()) hs.push_back({key(Action::ToggleChar), tr("キャラ変更")});
            hs.push_back({key(Action::ToggleTools), tr("ツール")});
        } else if (ctl->settings().tools.enabled) {
            hs.push_back({key(Action::ToggleTools), tr("ツール")});
        }
        if (ctl->pauseUsable()) {
            hs.push_back({key(Action::TogglePause), tr("一時停止"), true, ctl->paused()});
            hs.push_back({key(Action::StepFrame), tr("コマ送り")});
        }
        if (ctl->quickReady()) hs.push_back({key(Action::ToggleChar), tr("トレーニングを始める")});
        else if (ctl->rankEntry().atRankMenu()) hs.push_back({key(Action::ToggleChar), tr("キャラ変更")});
        hs.erase(std::remove_if(hs.begin(), hs.end(), [](const UiHint& h) { return h.key.empty(); }), hs.end());
        return hs;
    }
    // ツールの画面で変えた設定（すぐ保存する）
    void saveChanges(const std::vector<IniChange>& ch) {
        if (ch.empty()) return;
        bool ok = false;
        std::string text = readFileUtf8(iniPath, &ok);
        if (!ok) text = iniText;
        for (auto& c : ch) text = Ini::setValue(text, c.section, c.key, c.value);
        std::ofstream f(std::filesystem::path(iniPath), std::ios::binary | std::ios::trunc);
        if (!f) { Log::line(tr("p4u2im.ini に書き込めません")); return; }
        f << text;
        iniText = text;
    }

    std::string key(Action a) const {
        auto it = keyNames.find(static_cast<int>(a));
        return it != keyNames.end() ? it->second : "";
    }

    // ゲームの版が違うとき: 起動してからしばらく、使えないことだけを知らせる
    void drawBlocked(int h) {
        UiWindow win;
        win.title = "P4U2 Improvement Mod";
        UiRow n;
        n.kind = UiRow::Kind::Text;
        n.tone = UiRow::Tone::Warn;
        n.label = tr("ゲームの版が想定と違うので、この mod は何もしません。新しい版の mod を待ってください");
        win.rows.push_back(n);
        if (ctl->updateState().stage == UpdateStage::Found) {
            n.tone = UiRow::Tone::Accent;
            n.label = trf("新しい版 {0} が出ています。公開ページ（GitHub）から入れてください", "v" + ctl->updateState().info.version);
            win.rows.push_back(n);
        }
        const float s = uiScale * static_cast<float>(h) / 1080.f;
        drawPanel(overlay, win, 10 * s, 10 * s, s, theme);
    }

    void draw(int w, int h) {
        const float s = uiScale * static_cast<float>(h) / 1080.f;
        const auto& perm = ctl->perm();
        const auto& view = ctl->view();
        if (perm.overlay && view.hitboxes) drawHitboxes(overlay, ctl->rects(), ctl->origins(), ctl->settings().colors, s);
        if (perm.overlay && view.frameMeter && ctl->frame().players[0].frameFlagsKnown) drawFrameMeter(overlay, ctl->frameMeter().view(ctl->settings().tools.frameStop), w, h, s);
        if (ctl->onlineView()) {
            if (ctl->online().battle()) { if (view.netGraph) drawNetGraph(overlay, ctl->net(), w, h, s); }
            else if (ctl->online().loaded()) drawOnlineCard(overlay, ctl->online().card(), w, h, s, theme);
        }
        if (view.panel) {
            auto win = ctl->panelWindow();
            if (warningCount > 0) {
                UiRow n;
                n.kind = UiRow::Kind::Text;
                n.tone = UiRow::Tone::Warn;
                n.label = trf("設定の警告 {0} 件（p4u2im.log を見てください）", warningCount);
                win.rows.push_back(n);
            }
            win.hints = panelHints();
            drawPanel(overlay, win, 10 * s, 10 * s, s, theme);
        }
        const double t = now();
        const float dt = static_cast<float>(std::clamp(t - lastDraw, 0.0, 0.1));
        lastDraw = t;
        const auto& rm = ctl->rematch();
        coverShown = std::clamp(coverShown + (rm.cover() ? dt : -dt) * 6, 0.f, 1.f);
        if (rm.cover()) { coverText = rm.notice(); coverStage = rm.stage(); }
        if (coverShown > 0) drawRematchCover(overlay, coverText, coverStage, coverShown, t, w, h, s, theme);
        drawJoins(overlay, ctl->joins().lines(), now(), w, s, theme);
        if (coverShown < 0.5f || !ctl->rematch().cover()) drawNotice(overlay, ctl->rematch().notice().empty() ? ctl->rankEntry().notice() : ctl->rematch().notice(), static_cast<int>(ctl->joins().lines().size()), w, s, theme);
        const int open = ctl->rematch().open() ? 5 : ctl->rankEntry().open() ? 6 : ctl->updateOpen() ? 4 : ctl->scene().menuOpen() ? 1 : ctl->menuOpen() ? 2 : ctl->toolsOpen() ? 3 : 0;
        if (open != menuShown) { anim.reset(); menuShown = open; }
        if (!open) {
            if (!ctl->paused()) return;
            std::vector<UiHint> hs;
            if (const auto k = key(Action::TogglePause); !k.empty()) hs.push_back({k, tr("再開")});
            if (const auto k = key(Action::StepFrame); !k.empty()) hs.push_back({k, tr("コマ送り")});
            drawPauseBar(overlay, hs, w, h, s, theme);
            return;
        }
        auto win = open == 5 ? ctl->rematch().window() : open == 6 ? ctl->rankEntry().window() : open == 4 ? ctl->updateWindow() : open == 1 ? ctl->scene().menuWindow() : open == 2 ? ctl->menuWindow() : ctl->toolsWindow();
        const bool pic = win.preview.chara >= 0;
        if (pic && !loadPreview() && ctl->perm().sound) {  // 作るにはゲームの読み込みを使うので、オンラインの対戦中は始めない
            previewTried = true;
            previewMaker.start(dir + L"\\p4u2im_preview.dat");
        }
        if (pic && previewMaker.busy()) win.caption = tr("絵を準備しています（最初の 1 回だけ）…");
        win.preview.stamp = ctl->colorStamp();
        drawMenu(overlay, win, w, h, s, theme, anim, dt, &preview, [&](int c, int col, bool persona, PaletteColors& p) { ctl->tintPreview(c, col, persona, p); });
    }
};

Mod& Mod::instance() {
    static Mod m;
    return m;
}

Mod::Mod() : d_(std::make_unique<Impl>()) {
    QueryPerformanceFrequency(&d_->freq);
    QueryPerformanceCounter(&d_->start);
}

// リプレイのファイルの自動保管。試合が終わったころに拾えるよう、ときどき見に行くだけ（ゲームの動きには関わらない）
static void startReplayArchive(const std::wstring& gameDir) {
    wchar_t app[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"APPDATA", app, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    const auto save = std::filesystem::path(app) / L"P4U2" / L"Save", dest = std::filesystem::path(gameDir) / L"p4u2im_replay";
    std::thread([save, dest] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
        for (;;) {
            Sleep(20000);
            try {
                if (const int c = archiveReplays(save, dest)) Log::line(trf("リプレイのファイルを {0} 件残しました（p4u2im_replay）", c));
            } catch (...) {}
        }
    }).detach();
}

void Mod::loadSettings(const std::wstring& gameDir) {
    d_->dir = gameDir;
    d_->iniPath = gameDir + L"\\p4u2im.ini";
    d_->build();
    if (d_->blocked) return;
    Log::line(installPadHook() ? tr("パッドの読み取りに割り込みました") : tr("パッドの読み取りに割り込めません（キャラ変更はテンキーで操作してください）"));
    if (d_->enabled && d_->ctl->settings().replay.archive) startReplayArchive(gameDir);
}


void Mod::onDeviceCreated(IDirect3DDevice9* dev) {
    d_->device = dev;
    d_->overlay.setDevice(dev);
}

void Mod::adjustPresent(D3DPRESENT_PARAMETERS* pp) const {
    if (!pp || !d_->enabled || d_->blocked || !d_->ctl) return;
    const int v = d_->ctl->settings().graphics.vsync;
    if (v < 0) return;
    pp->PresentationInterval = v ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
    Log::line(v ? tr("垂直同期: 入") : tr("垂直同期: 切"));
}

void Mod::onDeviceLost() { d_->overlay.lost(); }

void Mod::onDeviceReset(IDirect3DDevice9* dev) { d_->overlay.setDevice(dev); }

void Mod::onCutinPalette(IDirect3DTexture9* tex) {
    auto& d = *d_;
    if (!d.enabled || d.blocked || !d.ctl) return;
    auto skip = [&](int why) {  // 想定と違うときは触らず、理由を 1 回だけ記録に残す
        if (!d.cutinSkipLogged.exchange(true)) Log::line(trf("カットインの色の表が想定と違うので、そのままにします（{0}）", why));
    };
    if (d.drawThread != GetCurrentThreadId()) return skip(1);
    D3DSURFACE_DESC desc{};
    D3DLOCKED_RECT at{};
    if (FAILED(tex->GetLevelDesc(0, &desc)) || desc.Width != 256 || desc.Format != D3DFMT_A8R8G8B8) return skip(2);
    if (FAILED(tex->LockRect(0, &at, nullptr, 0))) return skip(3);
    d.loadPreview();
    PaletteColors c;
    std::memcpy(c.data(), at.pBits, sizeof c);
    if (!d.cutins) d.cutinNote = d.ctl->cutinNote(d.mem);
    if (d.ctl->recolorCutin(d.mem, d.cutins++, c)) {
        std::memcpy(at.pBits, c.data(), sizeof c);
        ++d.cutinsMade;
    }
    tex->UnlockRect(0);
}

void Mod::onPresent(IDirect3DDevice9* dev) {
    auto& d = *d_;
    d.drawThread = GetCurrentThreadId();
    if (d.cutins) {  // 色の表は 1 回の読み込みで、同じフレームのうちに全部来る
        Log::line(trf("カットインの色の表 {0} 枚のうち {1} 枚を、自作カラーにしました", d.cutins, d.cutinsMade) + " [" + d.cutinNote + "]");
        d.cutins = d.cutinsMade = 0;
    }
    if (!d.enabled || !d.ctl) return;
    if (dev != d.device) { d.device = dev; d.overlay.setDevice(dev); }

    if (d.blocked) {
        int bw = 0, bh = 0;
        d.overlay.setLang(lang());
        d.tickUpdate();
        if (d.now() <= 60 && d.overlay.begin(&bw, &bh)) { d.drawBlocked(bh); d.overlay.end(); }
        return;
    }

    const double began = d.now();
    d.ctl->stages().start();
    const auto fired = d.keys.poll();
    // メニューの左右は、押し続けたら連続で動かす（1 ずつ変える値のため。パッドと同じ間隔）
    const bool left = d.keys.held(kArrowBase + 2), right = d.keys.held(kArrowBase + 3);
    d.arrowRepeat = left != right && d.ctl->anyMenuOpen() && !d.picker.open() ? d.arrowRepeat + 1 : 0;
    if (d.arrowRepeat > 21 && d.arrowRepeat % 5 == 0) d.menuKey(left ? MenuKey::Left : MenuKey::Right);
    for (int id : fired) {
        if (d.picker.open()) continue;  // 選ぶ画面で打った文字で動かさない（押している印だけ進める）
        if (id == kReload) {
            if (d.ctl->trainSet().used()) {  // 読み直すと約束を忘れ、相手と食い違う
                Log::line(tr("個別設定を使っている間は、設定を読み直せません"));
                continue;
            }
            d.ctl->releaseDummy(d.mem, &d.writer);
            d.ctl->releasePause(d.mem, &d.writer);
            d.ctl->releaseHud(d.mem, &d.writer);
            d.ctl->releaseColors(d.mem, &d.writer);
            d.flushDummy();
            d.flushColors();
            d.build();
            Log::line(tr("設定を読み直しました"));
            continue;
        }
        if (id >= kMenuBase) { d.menuKey(static_cast<MenuKey>(id - kMenuBase)); continue; }
        if (id >= kArrowBase) {
            static const MenuKey arrow[4] = {MenuKey::Up, MenuKey::Down, MenuKey::Left, MenuKey::Right};
            d.menuKey(arrow[id - kArrowBase]);
            continue;
        }
        if (id >= kSkipBase) { d.ctl->setPressed(true); continue; }
        auto a = static_cast<Action>(id);
        const bool menu = d.ctl->anyMenuOpen();
        if (menu && a >= Action::CalibToggle && a <= Action::CalibSave) continue;  // メニュー中の矢印キーなどは位置合わせに使わない
        if (d.ctl->view().calibrating && a >= Action::ToggleTools) continue;  // F9 などは位置合わせに使っている
        if (a == Action::ToggleChar) { d.ctl->toggleCharMenu(d.mem); continue; }
        if (a == Action::ToggleTools || a == Action::SaveState || a == Action::LoadState) { d.ctl->onToolAction(a, d.mem, &d.writer); continue; }
        d.ctl->onAction(a);
        if (a == Action::CalibSave && d.ctl->view().calibrating && d.ctl->perm().overlay) d.saveCalibration();
    }

    if (!d.gamePadTried) {
        d.gamePadTried = true;
        Log::line(installGamePadHook() ? tr("アケコンの読み取りに割り込みました") : tr("アケコンの読み取りに割り込めません（ゲームの版が違います）"));
    }
    if (const uint32_t t = gamePadThread()) {  // 状態の保存は、試合の更新と同じスレッドで描画しているときだけ（途中の状態を写さないため）
        const bool same = t == GetCurrentThreadId();
        d.ctl->setStatesUsable(same);
        d.ctl->setBgmUsable(same && d.ctl->settings().tools.enabled && d.ctl->settings().tools.bgmLive && d.jukebox.ready());
        if (!d.threadLogged) {
            d.threadLogged = true;
            Log::line(same ? tr("試合の更新と描画は同じスレッドです") : tr("試合の更新と描画のスレッドが違うので、セーブステートは使いません"));
        }
    }
    d.ctl->holdStep(!d.picker.open() && d.keys.held(static_cast<int>(Action::StepFrame)));
    d.pollPad();

    d.ctl->stages().mark(N_("キーとパッド"));
    d.overlay.setLang(lang());
    int w = 0, h = 0;
    const bool canDraw = d.overlay.begin(&w, &h);
    d.ctl->stages().mark(N_("描画の準備"));
    if (!canDraw) {
        // 描けないフレームでも記録は続ける（画面の大きさは前の値で十分）
        d.ctl->setTrainHook(d.trainHook.hooked(), d.trainHook.asked());
        d.ctl->tick(d.mem, d.now(), 1920, 1080, &d.writer);
        d.afterTick();
        d.tickPerf(began);
        return;
    }
    d.ctl->setTrainHook(d.trainHook.hooked(), d.trainHook.asked());
    d.ctl->tick(d.mem, d.now(), w, h, &d.writer);
    d.afterTick();
    d.ctl->stages().mark(N_("操作の反映"));
    d.draw(w, h);
    d.ctl->stages().mark(N_("描画"));
    d.ctl->stages().split(N_("描画"), N_("文字の用意"), d.overlay.takeGlyphSec());
    d.overlay.end();
    d.ctl->stages().mark(N_("描画の送り出し"));
    d.tickPerf(began);
}

void Mod::onPresented() {
    auto& d = *d_;
    if (d.perfEnd > 0) d.perf.presented(d.now() - d.perfEnd);
    d.perfEnd = 0;
}

}  // namespace p4im::win
