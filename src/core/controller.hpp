// mod 全体の 1 フレームの流れ（Windows に依存しない部分）。
//   読む → 安全ゲート → 回線の記録 → （許可されていれば）判定・フレームメーター・ダメージ
// 描画やキー入力は Windows 側（src/win）が担当し、ここは「何を描くか」までを決めます。
#pragma once
#include <functional>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "color_edit.hpp"
#include "config.hpp"
#include "dummy_action.hpp"
#include "dummy_menu.hpp"
#include "flow_log.hpp"
#include "frame_meter.hpp"
#include "game_layout.hpp"
#include "hitbox.hpp"
#include "input_log.hpp"
#include "auto_login.hpp"
#include "rank_entry.hpp"
#include "join_notice.hpp"
#include "room_mods.hpp"
#include "rematch.hpp"
#include "mode_gate.hpp"
#include "music_files.hpp"
#include "net_delay.hpp"
#include "net_meter.hpp"
#include "perf_log.hpp"
#include "online.hpp"
#include "palette_file.hpp"
#include "recording.hpp"
#include "scene_control.hpp"
#include "share.hpp"
#include "update.hpp"
#include "state_save.hpp"

namespace p4im {

// ツール（一時停止・セーブステート・録画の管理など）
constexpr int kReloadFrames = 180;  // キャラやステージを変えてから、読み直しが始まるのを待つフレーム数
constexpr int kPadActions = 4;  // 状態を保存・状態を読み込む・一時停止・コマ送り
struct ToolsConfig {
    bool enabled = true;      // ゲームの版が想定と違うときは mod が false にする
    AddrExpr pauseFlag;       // 0 以外にすると、描画だけ続けて試合の更新が止まる値
    AddrExpr stateManager;    // ロールバックの管理データ
    AddrExpr modelSlots, modelPool;  // 3D の演出に使うモデルの表と、置き場
    AddrExpr padSlots;        // 1P・2P が使うパッドの番号（i32 が 2 つ）
    AddrExpr ownerSide;       // トレーニングで自分が動かす側（0 = 1P、1 = 2P）
    bool bgmLive = false;     // 読み直さずに曲を変える機能を使う
    std::vector<int> bgmOwned;  // 持っている曲（キャラ選択で見えた一覧。mod が書く）
    std::string trainBgm;       // トレーニングで鳴らす、取り込んだ曲の名前（空 = ゲームの曲。mod が書く）
    AddrExpr hudFlag;         // 体力ゲージなどを出さない印（i32 の 1 のビット）
    bool frameStop = true;    // フレームメーターを、動きが終わったら止める（false = 流し続ける）
    int practiceDelay = 0;    // トレーニングで付ける入力遅延（フレーム）
    uint32_t pads[kPadActions] = {};  // アケコン・パッドの割り当て（ゲームの入力のビットの組み合わせ。0 = なし）
    static ToolsConfig fromIni(const Ini& ini, std::vector<std::string>* warnings);
};
extern const char* const kPadActionKeys[kPadActions];  // [keys] の名前
std::string padComboText(uint32_t bits);  // "SELECT + A"

// リプレイの巻き戻しと、途中からの操作
struct ReplayConfig {
    AddrExpr manager;                         // リプレイの管理データ
    int64_t frame = 0, round = 0;             // 今のフレーム・ラウンド
    int64_t control = 0;                      // 再生の状態（0 = ふつう）
    int64_t inputs = 0;                       // 入力の表（ラウンド×2 + 側 の順に inputFrames 個ずつ、u16）
    int inputFrames = 9000;
    int64_t length = 0, lengthStride = 0;     // ラウンドごとの長さ
    int side = 0;                             // 自分が動かす側
    bool archive = true;                      // リプレイのファイルを自動で残すか（Windows 側が使う）
    bool configured() const { return manager.valid && frame > 0 && round > 0 && inputs > 0 && length > 0 && lengthStride > 0; }
    static ReplayConfig fromIni(const Ini& ini, std::vector<std::string>* warnings);
};

// 画面の出し方。ゲームの計算には関わらない
struct GraphicsConfig {
    int vsync = -1;           // 垂直同期: -1 = ゲームのまま、1 = 入、0 = 切（次の起動から）
};

struct IniChange { std::string section, key, value; };

struct Settings {
    GateConfig gate;
    Projection proj;
    Colors colors;
    double netHz = 10;
    double netHistorySec = 60;
    BoxFilter boxes;               // 出す判定の種類と側
    double calibStepPx = 2, calibStepScale = 0.01;
    DummyConfig dummy;             // ダミーの行動（トレーニングだけ）
    SceneConfig scene;             // 対戦カードのスキップ・キャラ変更
    ToolsConfig tools;             // ツール
    InputLogConfig input;          // 入力の受付の表示
    OnlineConfig online;           // オンラインの戦績と回線の表示
    ReplayConfig replay;           // リプレイの巻き戻し・途中からの操作
    ColorConfig color;             // カラー編集
    GraphicsConfig graphics;       // 垂直同期など
    UpdateConfig update;           // 新しい版の確認

    static Settings fromIni(const Ini& ini, std::vector<std::string>* warnings);
};

enum class Action {
    TogglePanel, ToggleHitboxes, ToggleFrameMeter, ToggleNet, ToggleDamage,
    ResetDamage,
    CalibToggle, CalibLeft, CalibRight, CalibUp, CalibDown, CalibScaleUp, CalibScaleDown,
    CalibFlipX, CalibFlipY, CalibSave,
    ToggleDummy, ToggleChar,
    ToggleTools, SaveState, LoadState, TogglePause, StepFrame,
};

struct View {
    bool panel = true, hitboxes = true, frameMeter = true, net = true, damage = true;
    bool calibrating = false;
    bool netGraph = true;  // 対戦中の右下のグラフ（回線・戦績を出しているときだけ）
};

class Controller {
public:
    Controller(Settings s, GameLayout layout);

    // writer を渡すと、トレーニングで確定しているときだけダミーの行動（再生の開始）を書き込む
    void tick(const IMemory& mem, double nowSec, double screenW, double screenH, IMemoryWriter* writer = nullptr);
    // 決定などのボタンが今押されたか（対戦カードのスキップ用）。tick の前に呼ぶ
    void setPressed(bool p) { pressed_ = p; }
    const SceneControl& scene() const { return scene_; }
    // ゲームのフレームが止まっている（＝ポーズ中とみなす）
    bool gameFrozen() const { return stillTicks_ >= 20; }
    // トレーニングで付ける入力遅延。試合が動いているときだけ（ゲームや mod のメニューの操作は遅らせない）
    int practiceDelay() const { return perm_.trainingWrites && perm_.category == ModeCategory::Training && inMatch_ && s_.tools.enabled && !anyMenuOpen() && (!gameFrozen() || paused_) ? s_.tools.practiceDelay : 0; }
    void onCharKey(MenuKey k, const IMemory& mem, IMemoryWriter* writer);
    void toggleCharMenu(const IMemory& mem);
    // パッドの SELECT: 閉じていれば最後に使ったメニューを開き、開いていれば次のメニューに切り替える
    void switchMenu(const IMemory& mem);
    // 借りている録画スロットを元に戻して、ダミーの行動を仕切り直す（設定の読み直しなどの前に呼ぶ）
    void releaseDummy(const IMemory& mem, IMemoryWriter* writer);
    bool dummyOn() const { return dummyOn_; }
    int dummyFired() const { return dummyFired_; }
    // ダミーの行動の設定メニュー（F11 で開く）。開いているときだけキーを受け取り、受け取ったら true
    bool menuOpen() const { return menu_.open(); }
    bool onMenuKey(MenuKey k);
    // 技の入力中か。入力中はパッドの方向とボタンを onMenuPad（毎フレーム）に渡す
    bool menuEditing() const { return menu_.editing(); }
    void onMenuPad(uint32_t gameBits);
    UiWindow menuWindow() const { return menu_.window(s_.dummy, dummyOn_); }
    // メニューで変わった設定（保存する [dummy] の値）。取り出すと空になる
    std::vector<std::pair<std::string, std::string>> takeDummyIni() { return std::move(pendingIni_); }
    const DummyConfig& dummyConfig() const { return s_.dummy; }

    // ---- ツール（controller_tools.cpp）
    bool toolsOpen() const { return toolsOpen_; }
    bool anyMenuOpen() const { return rematch_.open() || rank_.open() || updateOpen_ || toolsOpen_ || menu_.open() || scene_.menuOpen(); }
    void onToolKey(MenuKey k, const IMemory& mem, IMemoryWriter* writer);
    UiWindow toolsWindow() const;
    // 毎フレーム、ゲームの入力のビットを渡す（割り当てた組み合わせを見張る。メニュー中は入力の読み取りに使う）
    void onPad(uint32_t gameBits, const IMemory& mem, IMemoryWriter* writer);
    // メモリが要る操作（ツールの画面・状態の保存と読み込み）
    void onToolAction(Action a, const IMemory& mem, IMemoryWriter* writer);
    // アケコンの入力をそのまま読み取っている最中か（この間、ボタンをメニュー操作に使わない）
    bool capturing() const { return menu_.editing() || editor_.capturing() || padAssign_ >= 0; }
    void setRecordDir(std::filesystem::path dir) { library_.setDir(std::move(dir)); }
    bool paused() const { return paused_; }
    bool pauseUsable() const { return s_.tools.pauseFlag.valid && timeAllowed(); }
    void releasePause(const IMemory& mem, IMemoryWriter* writer);  // 設定の読み直しなどの前に、止めた時間を必ず戻す
    void setStatesUsable(bool ok) { statesUsable_ = ok; }
    void holdStep(bool down) { stepHeld_ = down ? stepHeld_ + 1 : 0; }  // コマ送りのキーを押し続けているか（毎フレーム）
    bool quickReady() const { return quickReady_; }  // メインメニューから直接トレーニングに入れる
    std::vector<IniChange> takeToolIni() { return std::move(pendingToolIni_); }
    // リプレイを自分で操作している最中か（この間、パッドはゲームに渡さず、入力の表に書く）
    bool replayTaking() const { return replayTaking_; }
    void setKeyboard(uint32_t gameBits) { keyBits_ = gameBits; }  // キーボードの入力（リプレイの操作に使う）
    std::string takeReplayNote() { return std::exchange(replayNote_, {}); }  // リプレイの状態を戻したとき、ログに書く 1 行
    std::optional<uint64_t> replaySink() const { return holdTicks_ > 0 ? std::nullopt : replaySink_; }  // 今のフレームの入力を書く場所
    // 読み直さずに曲を変える（鳴らすのは win/jukebox.cpp）。使えるかどうかと、選ばれた曲
    void setBgmUsable(bool ok) { bgmUsable_ = ok; }
    std::optional<int> takeBgm() { auto r = bgmRequest_; bgmRequest_.reset(); return r; }
    void bgmResult(const std::string& m) { toolMessage(m); }
    // カラー編集の保存（p4u2im_colors.ini の中身）
    void loadColors(const std::string& text) { book_.load(text); }
    void setPaletteDir(std::filesystem::path dir, std::vector<std::string>* problems);
    // メニューの絵に、自分で変えた色をつける（persona = false なら体）
    void tintPreview(int chara, int color, bool persona, PaletteColors& p) const;
    uint32_t colorStamp() const { return colorStamp_; }  // 色を変えるたびに変わる
    // 対戦していないときにカラーを直すための、ゲームの元の色（メニューの絵のデータから）
    using PaletteSource = std::function<bool(int chara, int color, bool persona, PaletteColors& out)>;
    void setPaletteSource(PaletteSource f) { paletteSource_ = std::move(f); }
    std::string saveColors(const std::string& text) const { return book_.save(text); }
    bool colorsChanged() const { return colorsChanged_; }
    void colorsSaved() { colorsChanged_ = false; }
    void releaseColors(const IMemory& mem, IMemoryWriter* writer);  // 元の色に戻す（設定の読み直しの前に呼ぶ）
    void releaseHud(const IMemory& mem, IMemoryWriter* writer);
    // カットイン（超必殺技・覚醒など）の色。ゲームは試合の読み込みのときに、キャラの色の表をカットイン用にもう 1 枚ずつ作り、
    // その色で絵を塗ったものを試合中ずっと使う。index = その読み込みで何枚目の表か。c を自作カラーに直したら true
    bool recolorCutin(const IMemory& mem, int index, PaletteColors& c) const;
    std::string cutinNote(const IMemory& mem) const;  // 記録用: 「1P のキャラ.体の色/ペルソナの色 2P の同じもの 色を付けてよいか」（番号のまま）
    // 同じ mod の相手との共有（controller_share.cpp）
    void setShareTransport(ShareTransport* t) { shareNet_ = t; }
    const Share& share() const { return share_; }
    const NetDelay& netDelay() const { return delay_; }
    const p4im::TrainSet& trainSet() const { return train_; }
    void setTrainHook(bool hooked, TrainAsked asked) { trainHooked_ = hooked; trainAsked_ = asked; }  // 差し込みの様子（tick の前に）
    // 対戦中の入室のお知らせ。名前は Windows 側が Steam から取り出す
    void setNameOf(JoinNotice::NameOf f) { mods_.setNameOf(f); joins_.setNameOf(std::move(f)); }
    const JoinNotice& joins() const { return joins_; }
    // 部屋で同じ mod を入れている人。合図は、共有とは別のチャンネルで送る
    void setRoomTransport(ShareTransport* t) { roomNet_ = t; }
    const p4im::RoomMods& roomMods() const { return mods_; }
    std::string roomModNames() const;
    // プレイヤーマッチの再戦（rematch.hpp）
    const Rematch& rematch() const { return rematch_; }
    void onRematchKey(MenuKey k, double now) { rematch_.onKey(k, now); }
    std::string peerColorText() const;
    std::string shareNote() const;     // 共有の今の様子（ログ用。色や曲が届かないときの手がかり）。つながっていなければ空
    bool takeRoomReady() { return rematch_.takeReady(); }
    AutoLogin& autoLogin() { return login_; }
    // ランクマッチのエントリー（rank_entry.hpp）
    p4im::RankEntry& rankEntry() { return rank_; }
    void onRankKey(MenuKey k);
    void openRank();  // ランクマッチの内容の画面を開く
    bool bgmAllowed() const { return perm_.sound || (perm_.cosmeticOnline && online_.battle()); }
    // 取り込んだ曲
    MusicFiles& music() { return music_; }
    bool consumeMusicPick() { const bool r = musicPick_; musicPick_ = false; return r; }
    void musicAdded(const IMemory& mem, const std::vector<std::string>& names, bool failed);  // 選ばれた曲を写し終わった。1 曲目を選んで鳴らす
    void bgmFailed();                       // 曲を鳴らせなかった（オンラインでは少し待ってやり直す）
    bool consumeRestart() { const bool r = restart_; restart_ = false; return r; }

    // 新しい版のお知らせ（controller_update.cpp）。通信は win/updater.cpp
    bool updateOpen() const { return updateOpen_; }
    UiWindow updateWindow() const;
    void onUpdateKey(MenuKey k);
    void setUpdate(UpdateStage stage, const UpdateInfo& info = {});
    const UpdateState& updateState() const { return update_; }
    void keepUpdate(const UpdateState& u) { update_ = u; }  // 設定を読み直しても、確認の結果は残す
    UpdateRequest takeUpdateRequest() { const auto r = updateRequest_; updateRequest_ = UpdateRequest::None; return r; }

    void onAction(Action a);

    const Permissions& perm() const { return perm_; }
    const View& view() const { return view_; }
    const GameFrame& frame() const { return frame_; }
    const std::vector<ScreenRect>& rects() const { return rects_; }
    const std::vector<std::pair<float, float>>& origins() const { return origins_; }
    const FrameMeter& frameMeter() const { return meter_; }
    const DamageTracker& damage() const { return damage_; }
    const NetMeter& net() const { return net_; }
    const Settings& settings() const { return s_; }
    bool fighting() const { return inMatch_ && (online_.battle() || perm_.overlay); }  // 対戦の画面にいる
    PerfInfo perfInfo() const;
    StageClock& stages() { return stages_; }  // 処理の区切り。1 フレームの始めに start() する
    bool cameraKnown() const { return frame_.camera.has_value(); }

    OnlineInfo& online() { return online_; }
    FlowLog& flow() { return flow_; }
    const OnlineInfo& online() const { return online_; }
    bool onlineView() const;                                 // 回線と戦績を今出すか
    std::vector<std::pair<std::string, std::string>> projectionIniValues() const;  // [hitbox] に保存する値
    UiWindow panelWindow() const;                            // 画面左上の情報パネル
    std::vector<std::string> panelLines() const { return uiText(panelWindow()); }
    std::string lastMessage() const { return message_; }

private:
    StageClock stages_;
    Settings s_;
    GameReader reader_;
    Gate gate_;
    NetMeter net_;
    OnlineInfo online_;
    FlowLog flow_;
    FrameMeter meter_;
    DamageTracker damage_;
    View view_;
    Permissions perm_;
    GameFrame frame_;
    std::vector<ScreenRect> rects_;
    std::vector<std::pair<float, float>> origins_;
    bool inMatch_ = false;
    std::optional<int64_t> lastFrameCounter_;
    InputLog inputLog_;
    std::optional<ComboInfo> combo_;  // 今の（終わっていれば直前の）コンボの補正
    int comboTaker_ = 1;              // 食らっている側（0 = 1P）
    bool comboAwake_ = false;         // 食らっている側が覚醒していたか
    DummyDirector dummyDir_;
    DummyMenu menu_;
    SceneControl scene_;
    enum class Menu { Chara, Dummy, Tools };
    Menu lastMenu_ = Menu::Chara;
    bool canOpenDummyMenu() const { return s_.dummy.configured() && perm_.overlay; }
    bool canOpenTools() const { return s_.tools.enabled; }  // 画面はどこでも開ける。中身は、今使えるものだけ出す
    // 新しい版のお知らせ
    enum class Up { None, Check, Page, Close, Skip, Auto };
    struct UpdateRow { Up id; UiRow row; };
    std::vector<UpdateRow> updateRows() const;
    void openUpdate(bool asked);  // asked = mod のほうから聞く
    void tickUpdate(const IMemory& mem);
    void requestRestart(const IMemory& mem, IMemoryWriter* writer);
    UpdateState update_;
    UpdateRequest updateRequest_ = UpdateRequest::None;
    bool updateOpen_ = false, updateAsk_ = false, atMenu_ = false;
    int updateRow_ = 0, updateGuard_ = 0, menuTicks_ = 0;

    void openDummyMenu();
    void openTools(const IMemory& mem);
    void closeTools();

    // ツール
    enum class Tool {
        None, Pause, Step, PracticeDelay, StateSlot, StateSave, StateLoad, RecSlot, RecSave, RecFile, RecLoad, RecMirror, RecEdit,
        ShowHit, HitAll, HitHurt, HitHit, HitPush, HitThrow, HitOrigin, HitSide1, HitSide2, HitLine, HitFill, ShowMeter, ShowDamage, ShowInput,
        ReplaySeek, ReplaySide, ReplayTake, ReplayRetry, Bgm, Hud, ColorPage, Vsync,
        ColorTarget, ColorChara, ColorNo, ColorBody, ColorFile, ColorPartRow, ColorOne, ColorHue, ColorSat, ColorVal, ColorPartReset, ColorReset, ColorSave, ColorUse, ColorOnline, ShareMode, CardSkip, InputDelay, Rematch, Train, TrainOn, TrainChara, TrainReset, AutoLogin, RankEntry, JoinNotice, RoomMods, OnlineBgm, MusicAdd, PadSwap, PadPage, Language, Update, Restart, Pad0, Pad1, Pad2, Pad3, PadBack,
        TrainItem0,  // ここから kTrainItems 個は、個別設定の項目
    };
    struct ToolRow { Tool id; UiRow row; };
    std::vector<ToolRow> toolRows() const;
    void toolAct(Tool id, int dir, const IMemory& mem, IMemoryWriter* writer);  // dir = 0 は決定
    void toolMessage(std::string m) { message_ = toolMsg_ = std::move(m); }
    bool timeAllowed() const { return s_.tools.enabled && (perm_.trainingWrites || perm_.replayWrites); }
    void tickTools(const IMemory& mem, IMemoryWriter* writer);
    void tickRank(const IMemory& mem, double now, bool pressed, IMemoryWriter* writer);
    void setPaused(bool on);
    void stepOnce();
    std::vector<uint8_t> matchIdentity(const IMemory& mem) const;
    StateModels stateModels(const IMemory& mem) const;
    void saveState(const IMemory& mem, IMemoryWriter* writer);
    void loadState(const IMemory& mem, IMemoryWriter* writer);
    void afterStateLoaded();
    void refreshSlots(const IMemory& mem);
    void writeSlot(const IMemory& mem, IMemoryWriter* writer, const InputFrames& f, const std::string& done);
    // リプレイ（controller_replay.cpp）
    struct ReplayPos { uint64_t base; int frame, round; };
    struct ReplayMark { int frame = 0, round = 0; size_t added = 0; StateSnapshot state; };
    static constexpr int kReplayHold = 45;  // 操作を始める前に止めておくフレーム数
    bool replayAllowed() const;
    std::optional<ReplayPos> replayPos(const IMemory& mem) const;
    void clearReplay();
    void tickReplay(const IMemory& mem, bool advanced, IMemoryWriter* writer);
    bool captureMark(const IMemory& mem, const ReplayPos& at, ReplayMark& out);
    bool restoreMark(const IMemory& mem, IMemoryWriter* writer, const ReplayMark& m);
    void replaySeek(const IMemory& mem, IMemoryWriter* writer, int steps);
    void replayStart(const IMemory& mem, IMemoryWriter* writer);
    void replayRetry(const IMemory& mem, IMemoryWriter* writer);
    std::deque<ReplayMark> marks_;            // 1 秒ごとの状態（同じラウンドの分だけ）
    std::optional<ReplayMark> replayPoint_;   // 操作を始めたところ
    std::optional<uint64_t> replaySink_;
    std::string replayNote_;
    bool replayTaking_ = false, replayFailed_ = false;
    int replayRound_ = -1, holdTicks_ = 0;
    uint32_t keyBits_ = 0;

    // カラー編集（controller_color.cpp）。対象は 0 = 1P キャラ、1 = 1P ペルソナ、2 = 2P キャラ、3 = 2P ペルソナ。
    // 4 以降はエフェクト（1P の 6 枚、2P の 6 枚）で、パレットのファイルにあるときだけ変える
    static constexpr int kColorTargets = 16;
    struct ColorPlace { uint64_t pal; std::string key, fileKey; int chara, slot, color; std::string orig; };  // orig = 元の色を覚えるキー（1P・2P で別）
    struct ColorSeen { uint64_t pal = 0; std::string key, fileKey, orig; int chara = -1, slot = 0; PaletteColors shown{}; };  // 自分が最後に画面へ出した色
    struct ColorOrig { bool known = false; PaletteColors orig{}, written{}; };
    std::optional<ColorPlace> colorPlace(const IMemory& mem, int target) const;
    static void writePalette(IMemoryWriter& w, uint64_t pal, uint64_t at, const PaletteColors& from, const PaletteColors& to);
    void tickColors(const IMemory& mem, IMemoryWriter* writer);
    const PaletteColors* fileColors(const std::string& fileKey, int chara, int slot) const;  // 割り当てたファイルの色。無ければ nullptr
    std::string editKey(const ColorSeen& t) const;      // 今の調整を覚えておくキー
    const PaletteColors* colorNow() const;              // 調整する前の色（ファイルを割り当てていれば、その色）
    ColorPart colorPart() const;                        // 選んでいる範囲（部分か、その中の 1 色）
    std::string saveColorFile(const IMemory& mem);
    std::vector<ToolRow> colorRows() const;
    void colorAct(Tool id, int dir, const IMemory& mem);
    // 対象の 5 つ目「キャラを選ぶ」: 対戦に出ていないキャラの色も、番号で選んで直せる
    static constexpr int kPickTarget = 100;
    bool picking() const { return colorTarget_ == kPickTarget; }
    ColorSeen targetSeen() const;                       // 今の対象
    ColorSeen pickSeen(bool persona) const;
    void openColors(const IMemory& mem);
    bool colorsAllowed() const { return perm_.cosmetic || (perm_.cosmeticOnline && s_.color.online); }
    bool outsideSync(const IMemory& mem, uint64_t pal);  // ゲームが両者で同期する（巻き戻す）範囲の外にあるか
    std::map<uint64_t, bool> syncChecked_;
    PaletteSource paletteSource_;
    int pickChara_ = 0, pickColor_ = 0;
    bool pickPersona_ = false;
    mutable PaletteColors pickBase_{};
    ColorBook book_;
    ShareTransport* shareNet_ = nullptr;
    Share share_;
    NetDelay delay_;
    p4im::TrainSet train_;
    bool trainHooked_ = false, trainPage_ = false;
    TrainAsked trainAsked_ = TrainAsked::No;
    int trainRow_ = 0, trainChara_ = 0;  // trainChara_ = trainCharas() の何番目か
    std::string trainStatus() const;
    int trainTicks_ = 0;                    // オンラインのトレーニングが始まってからのフレーム数
    bool trainGameOff_ = false;             // ゲームの「キャラクター個別設定」が通常のまま
    std::vector<const char*> trainHints_;   // 値が効いていないときに、次にすることの案内（訳を引くキー）
    void tickTrainHints(const IMemory& mem, int scene);
    JoinNotice joins_;
    p4im::RoomMods mods_;
    AutoLogin login_;
    p4im::RankEntry rank_;
    ShareTransport* roomNet_ = nullptr;
    p4im::Rematch rematch_;
    bool shareOk_ = false, cardReady_ = false;  // cardReady_ = この試合の対戦カードで、読み込みが終わった
    int shareTick_ = 0, fightFrames_ = 0, bgmWant_ = -1, bgmPlayed_ = -1;
    double bgmSince_ = 0;
    std::optional<int64_t> fightCounter_;
    MusicFiles music_;
    bool musicPick_ = false;
    void playBgmPick();
    int bgmTries_ = 0;
    int keepBgm_ = -1, keepFrames_ = 0, keepGone_ = 0;  // トレーニングで鳴らしている取り込んだ曲（読み直しのあとに鳴らし直す）
    bool keepDue_ = false, keepTried_ = false;  // keepTried_ = 今のトレーニングで、覚えた曲をもう読んだ（だめでも繰り返さない）
    int trainSong() { return s_.tools.trainBgm.empty() ? -1 : music_.find(s_.tools.trainBgm); }
    void setTrainSong(int id);              // 覚える（-1 = ゲームの曲）
    std::string songTitle(int id) const { return isMusicFile(id) ? music_.title(id) : scene_.bgmTitle(id); }
    std::vector<int> onlineSongs() const;   // 対戦中の曲に選べるもの
    int onlineSong() const;                 // 選んでいる曲（-1 = ゲームのまま）
    void tickKeepBgm();
    std::optional<ShareLook> myLook_;
    int peerShown_ = 0, peerBlocked_ = 0;   // 相手から届いた色の表のうち、画面に付いた数と、同期の範囲の中などで書かなかった数
    void tickShare(const IMemory& mem, double now, IMemoryWriter* writer);
    void tickOnlineBgm(double now);
    void tickLookSums(const IMemory& mem, int side);  // mod の外で付けた色を見つけて、送り合う
    ShareLook lookOf(const IMemory& mem, int side) const;
    const ShareLook* peerLook(const ColorPlace& p, int side) const;  // その側に付ける、相手から届いたカラー
    PaletteLibrary palettes_;
    ColorSeen colorSeen_[kColorTargets];
    std::map<std::string, ColorOrig> colorOrig_;
    uint32_t colorStamp_ = 1;
    bool colorPage_ = false, colorsChanged_ = false;
    int colorTarget_ = 0, colorPartAt_ = 0, colorOneAt_ = 0, colorFlash_ = 0, colorTick_ = 0, colorRow_ = 0;  // colorPartAt_ = 0 は全体

    bool bgmUsable_ = false;
    std::optional<int> bgmRequest_;
    int bgmPick_ = -1;
    std::vector<int> bgmList_;
    bool hideHud_ = false, hudWritten_ = false;
    void tickHud(const IMemory& mem, IMemoryWriter* writer);

    int ownerSide_ = 0;                       // トレーニングで自分が動かしている側
    int dummyIndex() const { return ownerSide_ ? 2 - s_.dummy.player : s_.dummy.player - 1; }
    ModeCategory toolsCat_ = ModeCategory::Unknown;  // 開いたときの場面。変わったら閉じる
    bool toolsBattle_ = false;
    int bgmScan_ = 0;
    bool quickReady_ = false, quickSide_ = false;  // メインメニューから始められるか / 始まったら 2P 側に切り替える
    int quickWait_ = 0, quickScan_ = 0;
    void tickQuick(const IMemory& mem, IMemoryWriter* writer);
    void swapSide(const IMemory& mem, IMemoryWriter* writer);  // 自分が動かす側を入れ替える
    void tickBgmList(const IMemory& mem);
    bool toolsOpen_ = false, padPage_ = false, hitPage_ = false;
    int hitRow_ = 0;
    int toolRow_ = 0, padRow_ = 0;
    std::string toolMsg_;
    bool paused_ = false;
    int steps_ = 0, stepHeld_ = 0, padStepHeld_ = 0, padStepCount_ = 0;
    std::optional<int32_t> pauseWritten_;
    static constexpr int kStates = 4;
    StateSnapshot states_[kStates];
    bool statesUsable_ = true;
    int stateSlot_ = 0;
    int recSlot_ = 1, recFile_ = 0;
    int slotFrames_[5] = {-1, -1, -1, -1, -1};
    RecordLibrary library_;
    RecordEditor editor_;
    uint32_t padBits_ = ~0u, padUnion_ = 0;
    int padAssign_ = -1;
    bool padArmed_ = false;
    bool restartArmed_ = false, restart_ = false;
    std::optional<int32_t> padSlots_[2];
    std::vector<IniChange> pendingToolIni_;

    void menuChanged(bool wasOn);
    bool pressed_ = false;
    int stillTicks_ = 0;
    std::vector<std::pair<std::string, std::string>> pendingIni_;
    bool dummyRestart_ = false;
    std::vector<uint8_t> dummyBackup_;   // コマンドを書く前の録画スロットの中身（終わったら戻す）
    uint64_t dummyBackupAddr_ = 0;
    bool dummyMashLive_ = false;          // 連続入力の再生を mod が始めている
    std::optional<int64_t> dummyHp_;      // 前のフレームの体力（攻撃をもらったかを見る）
    bool dummyOn_ = false;
    int dummyFired_ = 0;
    std::string dummyLast_;
    std::string dummyMashText_;
    std::mt19937 rng_{std::random_device{}()};
    void tickDummy(const IMemory& mem, bool advanced, IMemoryWriter* writer);
    bool dummyStartPlay(const IMemory& mem, IMemoryWriter* writer, int slot, bool force);
    bool dummyStartMash(const IMemory& mem, IMemoryWriter* writer, const std::string& cmd, bool facingRight);
    void dummyStopMash(const IMemory& mem, IMemoryWriter* writer);
    void dummyAbandon() { dummyDir_.reset(); dummyBackup_.clear(); dummyMashLive_ = false; }
    std::string message_;
};

const char* frameKindLetter(FrameKind k);

}  // namespace p4im
