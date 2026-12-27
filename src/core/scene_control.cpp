#include "scene_control.hpp"

#include "music_files.hpp"
#include "i18n.hpp"

#include <algorithm>
#include <map>

namespace p4im {

namespace {
// 試合の情報の中の位置
constexpr uint64_t kSysFlags = 0x8C, kMode = 0x90, kExit = 0xBD0;
constexpr uint64_t kPick = 0x454, kPickStride = 0x28;  // 1P・2P のキャラの欄
constexpr uint64_t kPChara = 0, kPColor = 0xC, kPPersona = 0x10, kPFlags = 0x14, kPGlasses = 0x18;
constexpr uint64_t kStage = 0x4A8, kBgm = 0x4AC;
constexpr uint64_t kScene = 0x94, kNextScene = 0x98, kExitHold = 0xBD4, kOwner = 0x4A4;
constexpr uint64_t kEntry = 0x180, kEntryMode = 0x184, kEntryStride = 0x1DC;  // 1P・2P が参加しているか、と、そのモード
constexpr uint64_t kPSlot = 8, kPSong = 0x20, kMenuNote = 0xC6C;
// 参加している人の記録（kEntry と同じ間隔）: キャラ・曲・色・ペルソナの色・メガネ・選び終わった印
constexpr uint64_t kRChara = 0x1B0, kRSong = 0x1B4, kRColor = 0x1B8, kRPersona = 0x1BC, kRGlasses = 0x1C0, kRDone = 0x1E8;
constexpr int32_t kNoScene = 0xFFFF, kFlagHuman = 1;
constexpr int32_t kSysReady = 2;                         // タイトル画面: 準備が終わって、ボタンを待っている
// キャラ選択画面の一覧の中の位置
constexpr uint64_t kSelColors = 0x1EC, kSelStageCount = 0x4C8, kSelStages = 0x3EC, kSelBgmCount = 0x740, kSelBgms = 0x4CC;
constexpr int kStageIds = 0x37, kBgmIds = 157, kRows = 13, kRowStage = 10, kRowBgm = 11, kRowGo = 12;
constexpr int32_t kFlagShadow = 4, kFlagSpecial = 0x18;  // 0x18 はキャラ 16 だけに付く
constexpr int32_t kExitReload = 5;                       // 対戦カードから試合を読み直す
constexpr int kModeOnline = 4, kModeTraining = 9;
// 対戦の状態の中の位置: 状態、小状態、入ったばかりの印、頼みごとの列（32 個）とその読む位置、案内 2 つ
constexpr uint64_t kNetStep = 4, kNetFresh = 8, kNetQueue = 0x24, kNetQueueAt = 0xA4, kNetPopupA = 0xAC, kNetPopupB = 0xBC;
// 対戦カードの管理データ・読み込みタスク
constexpr uint64_t kVsCount = 0x8, kVsFlags = 0x190, kLoadState = 0x79AC, kLoadFlags = 0x79B4;
constexpr int32_t kLoadFirstHalf = 3;
// 入力: 親 +0x60 からパッド 4 つ → +0x38 → +0x18 が押されているボタン（下位 4 ビットは方向）
constexpr uint64_t kPads = 0x60, kPadDevice = 0x38, kPadHeld = 0x18;
constexpr uint32_t kPadButtons = 0xFFFFFF00;
constexpr uint64_t kVsError = 0x4, kNetOn = 0x2D4, kNetError = 0x2D8;
constexpr int kSceneSelect[] = {6, 7};  // キャラ選択（7 が操作できる場面。6 はその手前）
constexpr int kSceneCard = 0xB, kSceneBattle = 0xC;
constexpr int32_t kVsEnd = 0x1000, kVsLeaving = 0x1013;

struct Chara { const char* name; bool shadow; };
constexpr Chara kChara[kCharaCount] = {
    {N_("鳴上 悠"), true}, {N_("花村 陽介"), true}, {N_("里中 千枝"), true}, {N_("天城 雪子"), true}, {N_("巽 完二"), true},
    {N_("クマ"), true}, {N_("白鐘 直斗"), true}, {N_("桐条 美鶴"), true}, {N_("真田 明彦"), true}, {N_("アイギス"), true},
    {N_("エリザベス"), false}, {N_("ラビリス"), true}, {N_("シャドウラビリス"), false}, {N_("岳羽 ゆかり"), true},
    {N_("伊織 順平"), true}, {N_("ミナヅキ ショウ"), false}, {N_("皆月 翔"), false}, {N_("久慈川 りせ"), true},
    {N_("天田 乾＆コロマル"), true}, {N_("足立 透"), false}, {N_("マーガレット"), false}, {N_("マリー"), false},
};

const std::map<int, const char*> kStageName = {
    {12, N_("河川敷")}, {13, N_("タルタロス")}, {14, N_("商店街")}, {15, N_("フードコート")}, {16, N_("鳥居（ASTRO）")}, {17, N_("校門 3")}, {18, N_("廊下 2")},
    {20, N_("テレビの世界の入口")}, {21, N_("通り")}, {22, N_("音楽室")}, {23, N_("廊下")}, {24, N_("教室")}, {25, N_("体育館")}, {26, N_("校門")}, {27, N_("校門（夜）")},
    {28, N_("ボス 1")}, {30, N_("ボス 2")}, {31, N_("通り 2")}, {32, N_("ボス 3-A")}, {33, N_("ボス 3-B")}, {34, N_("体育館 B")},
};
// 曲の正式名称。ゲーム自身の日本語の一覧（CHSL_BGM_<曲ファイル名>）から機械的に作った
const std::map<int, const char*> kBgmName = {
    {0, "The Ultimate"}, {1, "Best Friends -Instrument-"}, {13, "Break Out Of... - short.ver -"},
    {14, "Break Out Of... - Instrumental -"}, {23, N_("ジュネスのテーマ")}, {32, "Reach Out To The Truth - in Mayonaka Arena -"},
    {33, "The Junes Hero"}, {34, "Like The Dragon"}, {35, "Princess Amagi-ya"}, {36, "A Pure-Hearted Beast"},
    {37, "Kuma Kuma Circus!"}, {38, "Seeker Of Truth"}, {39, "Missions For The Brilliant Executor"},
    {40, "The Wandering Wolf"}, {41, "Heartful Cry - in Mayonaka Arena -"}, {42, "Spirited Girl"},
    {43, "Shadows Of The Labyrinth"}, {44, "I’ll Face Myself -Battle-"}, {45, "The Ultimate - Stage Edit -"},
    {46, "Reach Out To The Truth"}, {47, "Mass Destruction"}, {48, N_("全ての人の魂の戦い")}, {49, N_("霧 -a knockout edit-")},
    {50, "The Almighty"}, {52, "Pink Sniper"}, {53, "Mr. Easy-Going Man"}, {54, "Blood Red Moon"}, {55, "The Joker"},
    {56, "Reach Out To The Truth -First Battle-"}, {57, "ZONE TIME"}, {58, "Backside Of The TV"}, {59, "Castle"},
    {60, "Sauna"}, {61, N_("狂気の境界線")}, {62, "Secret Base"}, {63, N_("シャドウ")}, {64, "Crisis"}, {65, "Master of Shadow"},
    {66, "Calamity"}, {67, "Deep Breath Deep Breath"}, {68, N_("雪の女王")}, {69, N_("時間城")}, {70, "Long Way"},
    {71, N_("マヨナカ横断ミラクルクイズ")}, {72, "Want To Be Close"}, {73, N_("避けられぬ戦い")}, {74, "Adventured act:"},
    {75, "Changing Seasons"}, {76, "Basement"}, {77, "Master of Tartarus"}, {78, "Danger Zone"}, {79, "muscle blues"},
    {80, N_("霧")}, {81, "Burn My Dread -Last Battle-"}, {82, "Mass Destruction -P3fes version-"}, {83, "Game"},
    {84, N_("真・ミツオ転生")}, {85, "Best Friends"}, {86, "Youthful spirit"}, {87, "Twinkle☆Star"}, {88, "A Fool or Clown？"},
    {89, N_("キミにXOXO♡")}, {90, N_("全ての人の魂の戦い - USH ver. -")}, {91, "Burned to Inferno"}, {92, "Period"}, {93, N_("戦いのあと")},
    {94, "Heartful Cry"}, {102, "Never More"}, {103, N_("暗闇より出でしもの")}, {104, "Theater"}, {105, "Burn My Dread"},
    {106, N_("キミの記憶")}, {107, N_("深層心理")}, {108, N_("ペルソナ発動")}, {109, N_("時価ネットたなか")}, {110, "P3 fes"}, {111, "Brand New Days"},
    {112, N_("闇")}, {113, N_("ペルソナ")}, {114, "Soul Phrase -long ver.-"}, {115, "Wiping All Out"}, {116, "Sun"},
    {117, "Pursuing My True Self"}, {118, "Heaven"}, {119, N_("ケロリンMAGIC!")},
    {120, "Reach Out To The Truth -Inst version-"}, {121, N_("人の夫")}, {122, "Never More"}, {123, "Time To Make History"},
    {124, "It’s SHOW TIME!"}, {125, "A New World Fool"}, {126, "Shadow World"}, {127, N_("海へ行こーぜ")}, {128, "True Story"},
    {129, "The Ultimate -Naked mix-"}, {130, "The Junes Hero -Electro mix-"}, {131, "Like The Dragon -Girl Pop mix-"},
    {132, "Princess Amagi-ya -Traditional Taste mix-"}, {133, "The Wandering Wolf -Straight mix-"},
    {134, "Missions For The Brilliant Executioner -2K mix-"}, {135, "MAZE OF LIFE"},
    {136, "Light the Fire Up in the Night KAGEJIKAN"}, {137, "Light the Fire Up in the Night MAYONAKA"},
    {138, N_("【未定】P4D1")}, {139, N_("【未定】P4D2")}, {140, N_("【未定】P4D3")}, {141, "sky's the limit"}, {142, "Beauty of Destiny"},
    {143, "key plus words"}, {144, N_("恋する名探偵")}, {145, "Next Chance to Move On"}, {146, "Dazzling Smile"},
    {147, N_("【未定】P4GA3")}, {148, N_("【未定】P4GA4")}, {149, "More Than One Heart"},
    {150, "Burn My Dread -Spring of Birth ver.-"}, {151, "Fate is In Our Hands"},
    {152, "Deep Breath Deep Breath -Lotus Juice Remix -"}, {153, N_("【未定】P3劇場版5")}, {154, N_("【未定】P3劇場版6")},
    {155, N_("【未定】P3劇場版7")}, {156, N_("【未定】P3劇場版8")},
};
// だれの曲か・どこで流れるか（曲名の下に出す）。ここにない曲には出さない
const std::map<int, const char*> kBgmNote = {
    {0, N_("P4U オープニング")}, {1, N_("P4U タイトル")}, {13, N_("P4U2 タイトル")}, {14, N_("P4U2 タイトル")}, {23, N_("ロビー")},
    {32, N_("鳴上 悠")}, {33, N_("花村 陽介")}, {34, N_("里中 千枝")}, {35, N_("天城 雪子")}, {36, N_("巽 完二")}, {37, N_("クマ")}, {38, N_("白鐘 直斗")},
    {39, N_("桐条 美鶴")}, {40, N_("真田 明彦")}, {41, N_("アイギス")}, {42, N_("ラビリス")}, {43, N_("シャドウラビリス")}, {44, N_("シャドウ戦")},
    {45, N_("ラビリス（シャドウタイプ）")}, {46, N_("P4 同キャラ")}, {47, N_("P3 同キャラ")}, {48, N_("エリザベス")}, {49, N_("一撃必殺技")},
    {50, N_("ストーリーボス")}, {52, N_("岳羽 ゆかり")}, {53, N_("伊織 順平")}, {54, N_("ミナヅキ ショウ")}, {55, N_("皆月 翔")},
    {56, N_("シャドウ鳴上")}, {57, N_("シャドウ陽介")}, {58, N_("シャドウ千枝")}, {59, N_("シャドウ雪子")}, {60, N_("シャドウ完二")},
    {61, N_("シャドウクマ")}, {62, N_("シャドウ直斗")}, {63, N_("シャドウ美鶴")}, {64, N_("シャドウ明彦")}, {65, N_("シャドウアイギス")},
    {66, N_("シャドウゆかり")}, {67, N_("シャドウ順平")}, {79, N_("完二 vs シャドウ完二")}, {80, N_("P4 同キャラ（P4U2）")},
    {81, N_("P3 同キャラ vs シャドウ")}, {82, N_("P3 同キャラ（P4U2）")}, {83, N_("ゴールデンアリーナ 中ボス")}, {84, N_("ゴールデンアリーナ ボス")},
    {85, N_("P4U 家庭用オープニング")}, {86, N_("天田 乾＆コロマル")}, {87, N_("久慈川 りせ")}, {88, N_("足立 透")}, {89, N_("マリー")},
    {90, N_("マーガレット")}, {91, N_("ラスボス")}, {92, N_("ゴールデンアリーナ ステータス")}, {93, N_("ゴールデンアリーナ ステータス")},
    {103, N_("シャドウ天田＆コロマル")}, {104, N_("シャドウりせ")}, {128, N_("久慈川 りせ")},
};
int step(const std::vector<int>& list, int cur, int dir) {
    if (list.empty()) return cur;
    auto it = std::find(list.begin(), list.end(), cur);
    const int n = static_cast<int>(list.size());
    int i = it == list.end() ? 0 : static_cast<int>(it - list.begin()) + dir;
    return list[static_cast<size_t>(((i % n) + n) % n)];
}
std::string position(const std::vector<int>& list, int cur) {
    auto it = std::find(list.begin(), list.end(), cur);
    if (it == list.end()) return "";
    return std::to_string(it - list.begin() + 1) + " / " + std::to_string(list.size());
}
}  // namespace

bool charaHasPersona(int id) { return id != 16; }
std::string stageName(int id) {
    auto it = kStageName.find(id);
    return it != kStageName.end() ? tr(it->second) : trf("ステージ {0}", id);
}
std::string bgmName(int id) {
    auto it = kBgmName.find(id);
    if (it != kBgmName.end()) return trc("曲", it->second);
    return "BGM " + std::to_string(id);
}
std::string bgmNote(int id) {
    auto it = kBgmNote.find(id);
    return it != kBgmNote.end() ? tr(it->second) : "";
}

const char* charaName(int id) { return id >= 0 && id < kCharaCount ? tr(kChara[id].name) : "?"; }
const char* charaNameJa(int id) { return id >= 0 && id < kCharaCount ? kChara[id].name : "?"; }
bool charaHasShadow(int id) { return id >= 0 && id < kCharaCount && kChara[id].shadow; }

std::string QuickPick::text() const {
    std::string t;
    for (auto& p : pick)
        for (int v : {p.chara, p.shadow ? 1 : 0, p.color, p.persona, p.glasses}) t += std::to_string(v) + ", ";
    return t + std::to_string(stage) + ", " + std::to_string(bgm) + ", " + std::to_string(side);
}

std::optional<QuickPick> QuickPick::parse(const std::string& s) {
    std::vector<int> v;
    for (auto& t : splitList(s)) {
        const size_t sign = !t.empty() && t[0] == '-' ? 1 : 0;
        if (t.size() <= sign || t.size() > 5 || t.find_first_not_of("0123456789", sign) != std::string::npos) return std::nullopt;
        v.push_back(std::stoi(t));
    }
    if (v.size() != 13) return std::nullopt;
    QuickPick q;
    for (int p = 0; p < 2; ++p) {
        const int* a = &v[static_cast<size_t>(p) * 5];
        if (a[0] < 0 || a[0] >= kCharaCount || a[2] < 0 || a[2] >= 32 || a[3] < 0 || a[3] >= 32 || a[4] < -1 || a[4] >= 32) return std::nullopt;
        q.pick[p] = {a[0], a[1] == 1 && charaHasShadow(a[0]), a[2], a[3], a[4]};
    }
    if (v[10] < 0 || v[10] >= kStageIds || v[11] < 0 || v[11] >= kBgmIds) return std::nullopt;
    q.stage = v[10];
    q.bgm = v[11];
    q.side = v[12] == 1 ? 1 : 0;
    return q;
}

SceneConfig SceneConfig::fromIni(const Ini& ini) {
    SceneConfig c;
    c.quick = ini.getBool("scene", "quick_training", false);
    c.quickScenes = ini.getIntList("scene", "quick_scenes");
    c.quickTitle = ini.getIntList("scene", "quick_title");
    c.last = QuickPick::parse(ini.get("scene", "quick_last"));
    auto ids = [&](const char* sec, const char* key, int max) {
        std::vector<int> v;
        for (auto n : ini.getIntList(sec, key)) if (n >= 0 && n < max) v.push_back(static_cast<int>(n));
        return v;
    };
    c.stagesOwned = ids("scene", "stages_owned", kStageIds);
    c.bgmOwned = ids("tools", "bgm_owned", kBgmIds);
    c.colorsOwned = static_cast<int>(std::clamp<int64_t>(ini.getInt("scene", "colors_owned", 0), 0, 32));
    c.info = AddrExpr::parse(ini.get("scene", "info"));
    c.net = AddrExpr::parse(ini.get("scene", "net"));
    c.vsCtr = AddrExpr::parse(ini.get("scene", "vs_ctr"));
    c.tasks = AddrExpr::parse(ini.get("scene", "tasks"));
    c.loadTaskVtable = ini.getInt("scene", "load_task_vtable", 0);
    c.skip = ini.getBool("scene", "vs_skip", false);
    c.skipAuto = ini.getBool("scene", "vs_skip_auto", false);
    for (auto m : ini.getIntList("scene", "vs_skip_modes")) if (m != kModeOnline) c.skipModes.push_back(m);
    for (auto m : ini.getIntList("scene", "vs_skip_auto_modes")) c.autoModes.push_back(m);
    c.charChange = ini.getBool("scene", "char_change", false);
    c.colorMax = static_cast<int>(std::clamp<int64_t>(ini.getInt("scene", "char_color_max", 28), 1, 32));
    c.select = AddrExpr::parse(ini.get("scene", "select"));
    c.confirm = AddrExpr::parse(ini.get("scene", "confirm"));
    c.popup = AddrExpr::parse(ini.get("scene", "popup"));
    for (int i = 0; i < kBgmIds; ++i)
        if (auto n = ini.get("bgm_names", std::to_string(i)); !n.empty()) c.bgmNames[i] = n;
    for (int i = 0; i < kStageIds; ++i)
        if (auto n = ini.get("stage_names", std::to_string(i)); !n.empty()) c.stageNames[i] = n;
    return c;
}

std::optional<int32_t> SceneControl::readInfo(const IMemory& m, uint64_t off) const {
    auto a = resolve(c_.info, m);
    return a ? readAs<int32_t>(m, *a + off) : std::nullopt;
}

bool SceneControl::offline(const IMemory& m) const {
    auto a = resolve(c_.net, m);
    auto v = a ? readAs<int32_t>(m, *a + 0x2D4) : std::nullopt;
    return v && *v == 0;
}

bool SceneControl::loadReady(const IMemory& m) const {
    auto a = resolve(c_.tasks, m);
    auto mgr = a ? readAs<uint64_t>(m, *a) : std::nullopt;
    auto list = mgr ? readAs<uint64_t>(m, *mgr + 8) : std::nullopt;
    auto node = list ? readAs<uint64_t>(m, *list + 0x18) : std::nullopt;
    const uint64_t vt = m.moduleBase("$main") + static_cast<uint64_t>(c_.loadTaskVtable);
    for (int i = 0; i < 256 && node && *node; ++i) {
        auto v = readAs<uint64_t>(m, *node);
        if (!v) break;
        if (*v == vt) {
            const auto st = readAs<int32_t>(m, *node + kLoadState), fl = readAs<int32_t>(m, *node + kLoadFlags);
            return st && fl && (*st == 3 || (*st == 2 && (*fl & kLoadFirstHalf) == kLoadFirstHalf));
        }
        node = readAs<uint64_t>(m, *node + 8);
    }
    return false;
}

void SceneControl::tick(const IMemory& mem, IMemoryWriter* w, bool pressed) {
    if (!c_.configured() || !w) return;
    tickFixType(mem, *w);
    if (gameButtonPressed(mem)) pressed = true;
    tickSkip(mem, *w, pressed);
}

uint32_t gameBitsToPad(uint32_t g) {
    static constexpr uint32_t map[][2] = {
        {0x1, 0x1}, {0x2, 0x8}, {0x4, 0x2}, {0x8, 0x4},
        {0x1000, 0x1000}, {0x2000, 0x2000}, {0x4000, 0x0100}, {0x8000, 0x0200}, {0x1000000, 0x0010}, {0x2000000, 0x0020}};
    uint32_t r = 0;
    for (auto& m : map) if (g & m[0]) r |= m[1];
    return r;
}

bool SceneControl::gameButtonPressed(const IMemory& m) {
    auto a = resolve(c_.tasks, m);
    auto mgr = a ? readAs<uint64_t>(m, *a) : std::nullopt;
    bool pressed = false;
    for (int i = 0; i < 4; ++i) {
        auto pad = mgr && *mgr ? readAs<uint64_t>(m, *mgr + kPads + static_cast<uint64_t>(i) * 8) : std::nullopt;
        auto dev = pad && *pad ? readAs<uint64_t>(m, *pad + kPadDevice) : std::nullopt;
        auto held = dev && *dev ? readAs<uint32_t>(m, *dev + kPadHeld) : std::nullopt;
        if (!held) { padHeld_[i] = ~0u; continue; }
        const uint32_t b = *held & kPadButtons;
        if (b & ~padHeld_[i]) pressed = true;
        padHeld_[i] = b;
    }
    return pressed;
}

void SceneControl::tickSkip(const IMemory& m, IMemoryWriter& w, bool pressed) {
    auto a = resolve(c_.vsCtr, m);
    auto count = a ? readAs<int32_t>(m, *a + kVsCount) : std::nullopt;
    if (!count) return;
    const bool moved = lastCount_ && *count != *lastCount_;
    lastCount_ = count;
    if (moved) {
        if (idle_ > 30) latched_ = false;  // 新しい対戦カード
        idle_ = 0;
    } else if (idle_ < 1000) {
        ++idle_;
    }
    if (idle_ > 30) { latched_ = false; return; }
    if (pressed) latched_ = true;
    if (!moved) return;

    const auto mode = readInfo(m, kMode);
    if (!mode || *mode == kModeOnline || !offline(m)) return;
    const bool modeOk = std::find(c_.skipModes.begin(), c_.skipModes.end(), *mode) != c_.skipModes.end();
    const bool autoOk = c_.skipAuto || std::find(c_.autoModes.begin(), c_.autoModes.end(), *mode) != c_.autoModes.end();
    if (!c_.skip || !modeOk || !(latched_ || autoOk)) return;
    const auto sys = readInfo(m, kSysFlags);
    if (!sys || (*sys & 0x10000)) return;    // ゲーム自身もこの間は飛ばさない
    if (!loadReady(m)) return;               // 読み込みが終わるまで待つ
    auto flags = readAs<int32_t>(m, *a + kVsFlags);
    if (!flags || (*flags & kVsLeaving)) return;
    int32_t v = *flags | kVsEnd;
    if (w.write(*a + kVsFlags, &v, 4)) {
        ++skipped_;
        latched_ = false;
        fixTicks_ = 0;
    }
}

bool SceneControl::onlineCardReady(const IMemory& m) const {
    if (!c_.configured() || idle_ != 0) return false;
    const auto a = resolve(c_.vsCtr, m), net = resolve(c_.net, m);
    if (!a || !net) return false;
    auto is = [](std::optional<int32_t> v, int32_t want) { return v && *v == want; };
    if (!is(readInfo(m, kMode), kModeOnline) || !is(readInfo(m, kScene), kSceneCard)) return false;
    if (!is(readAs<int32_t>(m, *net + kNetOn), 1) || !is(readAs<int32_t>(m, *net + kNetError), 0) || !is(readAs<int32_t>(m, *a + kVsError), 0)) return false;
    const auto sys = readInfo(m, kSysFlags), flags = readAs<int32_t>(m, *a + kVsFlags);
    return sys && !(*sys & 0x10000) && flags && !(*flags & (kVsLeaving | 2)) && loadReady(m);
}

bool SceneControl::onlineMode(const IMemory& m) const { return c_.configured() && readInfo(m, kMode).value_or(-1) == kModeOnline; }
int SceneControl::sceneNow(const IMemory& m) const { return c_.configured() ? readInfo(m, kScene).value_or(-1) : -1; }

bool SceneControl::onlineCardOver(const IMemory& m) const {
    const auto scene = readInfo(m, kScene);
    return !scene || (*scene != kSceneCard && *scene != kSceneBattle);
}

bool SceneControl::endOnlineCard(const IMemory& m, IMemoryWriter& w) {
    if (!onlineCardReady(m)) return false;
    const auto a = resolve(c_.vsCtr, m);
    const int32_t v = *readAs<int32_t>(m, *a + kVsFlags) | kVsEnd;
    if (!w.write(*a + kVsFlags, &v, 4)) return false;
    ++onlineSkipped_;
    return true;
}

// 読み直しの処理は 1P を「シャドウがあるならシャドウ」に変えてしまうので、選んだタイプに戻す
void SceneControl::tickFixType(const IMemory& m, IMemoryWriter& w) {
    if (fixTicks_ <= 0) return;
    --fixTicks_;
    auto a = resolve(c_.info, m);
    const auto mode = readInfo(m, kMode), exit = readInfo(m, kExit);
    if (!a || !mode || *mode != kModeTraining || !offline(m)) { fixTicks_ = 0; return; }
    if (!exit || *exit != 0) return;  // まだ要求が処理されていない
    const uint64_t at = *a + kPick + kPFlags;
    auto f = readAs<int32_t>(m, at);
    if (!f) return;
    int32_t want = pick_[0].shadow ? (*f | kFlagShadow) : (*f & ~kFlagShadow);
    if (want != *f) w.write(at, &want, 4);
}

std::vector<int> SceneControl::readList(const IMemory& m, uint64_t count, uint64_t items, int maxCount, int current) const {
    std::vector<int> out;
    auto a = resolve(c_.select, m);
    auto n = a ? readAs<int32_t>(m, *a + count) : std::nullopt;
    if (n && *n > 0 && *n <= maxCount) {
        for (int i = 0; i < *n; ++i) {
            auto v = readAs<int32_t>(m, *a + items + static_cast<uint64_t>(i) * 4);
            if (!v) { out.clear(); break; }
            if (*v == 0x1000 || *v == 0x2000) continue;  // ランダム・おまかせ
            if (*v < 0 || *v >= maxCount) { out.clear(); break; }  // 一覧ではないものを読んでいる
            out.push_back(*v);
        }
    }
    if (std::find(out.begin(), out.end(), current) == out.end()) out.insert(out.begin(), current);
    return out;
}

int SceneControl::currentBgm(const IMemory& m) const { return readInfo(m, kBgm).value_or(-1); }

// ゲームの一覧はキャラ選択の画面で作られる。起動した直後や、メインメニューから直接トレーニングを始めたあとは空なので、
// そのときは覚えておいたもの（v）を使う。今のものが無ければ足す
static std::vector<int> own(std::vector<int> v, int cur) {
    if (std::find(v.begin(), v.end(), cur) == v.end()) v.insert(v.begin(), cur);
    return v;
}

bool SceneControl::stageKnown(int id) const { return kStageName.count(id) || c_.stageNames.count(id); }
std::vector<int> SceneControl::knownStages(std::vector<int> v) const {
    v.erase(std::remove_if(v.begin(), v.end(), [&](int id) { return !stageKnown(id); }), v.end());
    return v;
}

std::vector<int> SceneControl::bgmList(const IMemory& m) const {
    const int cur = currentBgm(m);
    if (cur < 0) return {};
    auto v = readList(m, kSelBgmCount, kSelBgms, kBgmIds, cur);
    return v.size() < 2 ? own(c_.bgmOwned, cur) : v;
}

std::vector<int> SceneControl::ownedBgm(const IMemory& m) const {
    auto a = resolve(c_.select, m);
    auto n = a ? readAs<int32_t>(m, *a + kSelBgmCount) : std::nullopt;
    if (!n || *n < 2) return {};
    auto v = readList(m, kSelBgmCount, kSelBgms, kBgmIds, -1);
    v.erase(std::remove(v.begin(), v.end(), -1), v.end());
    return v;
}

std::string SceneControl::bgmTitle(int id) const {
    auto it = c_.bgmNames.find(id);
    return it != c_.bgmNames.end() ? it->second : bgmName(id);
}

bool SceneControl::setBgm(const IMemory& m, IMemoryWriter& w, int id) const {
    auto a = resolve(c_.info, m);
    const int32_t v = id;
    return a && w.write(*a + kBgm, &v, 4);
}

bool SceneControl::quickReady(const IMemory& m, const Permissions& perm) const { return c_.charChange && c_.quick && (atMainMenu(m, perm) || atTitle(m, perm) || atCharSelect(m, perm)); }

bool SceneControl::atCharSelect(const IMemory& m, const Permissions& perm) const {
    if (!perm.trainingWrites || perm.category != ModeCategory::Training || !settled(m)) return false;
    const auto mode = readInfo(m, kMode), scene = readInfo(m, kScene);
    return mode && scene && *mode == kModeTraining && std::find(std::begin(kSceneSelect), std::end(kSceneSelect), *scene) != std::end(kSceneSelect);
}

bool SceneControl::inBattle(const IMemory& m) const { return readInfo(m, kScene).value_or(-1) == kSceneBattle; }

bool SceneControl::settled(const IMemory& m) const {
    if (!c_.configured() || !offline(m)) return false;
    auto net = resolve(c_.net, m);
    const auto state = net ? readAs<int32_t>(m, *net) : std::nullopt;
    if (!state) return false;
    if (*state != 0) {
        // メニューで NETWORK を開くと状態 1 になり、そのあとはオフラインで遊んでいてもつながったまま。小状態 1 で何も頼まれていない間は、
        // 0 のときと同じで、ただ待っているだけ。対戦探し・ロビー・部屋は別の番号なので、ここでは断る
        auto is = [&](uint64_t off, int32_t v) { const auto x = readAs<int32_t>(m, *net + off); return x && *x == v; };
        const auto at = readAs<int32_t>(m, *net + kNetQueueAt);
        if (*state != 1 || !is(kNetStep, 1) || !is(kNetFresh, 0) || !is(kNetPopupA, 0) || !is(kNetPopupB, 0) || !at || *at < 0 || *at >= 32 ||
            !is(kNetQueue + 4 * static_cast<uint64_t>(*at), 0)) return false;
    }
    const auto next = readInfo(m, kNextScene), exit = readInfo(m, kExit), hold = readInfo(m, kExitHold), mode = readInfo(m, kMode);
    return next && exit && hold && mode && *mode != kModeOnline && *next == kNoScene && *exit == 0 && *hold == 0;
}

bool SceneControl::atMenuScene(const IMemory& m) const {
    if (!c_.configured() || !offline(m)) return false;
    const auto scene = readInfo(m, kScene), next = readInfo(m, kNextScene), exit = readInfo(m, kExit), hold = readInfo(m, kExitHold);
    return scene && next && exit && hold && *next == kNoScene && *exit == 0 && *hold == 0 &&
           std::find(c_.quickScenes.begin(), c_.quickScenes.end(), *scene) != c_.quickScenes.end();
}

bool SceneControl::atMainMenu(const IMemory& m, const Permissions& perm) const {
    if (!perm.sound || perm.category == ModeCategory::Online || !settled(m)) return false;
    const auto scene = readInfo(m, kScene);
    return scene && std::find(c_.quickScenes.begin(), c_.quickScenes.end(), *scene) != c_.quickScenes.end();
}

// タイトル画面のモードは [mode] の一覧に無い（不明の扱い）ので、perm.sound は立たない。モードと場面をここで直接確かめる。
// 起動の途中（ロゴの前）にも同じ場面を一度通るが、その間は kExitHold が立っていて、kSysReady は立っていない
bool SceneControl::atTitle(const IMemory& m, const Permissions& perm) const {
    if (c_.quickTitle.size() != 2 || (perm.category != ModeCategory::Unknown && perm.category != ModeCategory::Menu) || !settled(m)) return false;
    const auto mode = readInfo(m, kMode), scene = readInfo(m, kScene), sys = readInfo(m, kSysFlags);
    return mode && scene && sys && *mode == c_.quickTitle[0] && *scene == c_.quickTitle[1] && (*sys & kSysReady);
}

bool SceneControl::loadLists(const IMemory& m) {
    auto st = readInfo(m, kStage), bg = readInfo(m, kBgm);
    if (!st || !bg) { msg_ = tr("ステージと曲の情報が読めません"); return false; }
    stage_ = *st;
    bgm_ = *bg;
    auto sel = resolve(c_.select, m);
    auto n = sel ? readAs<int32_t>(m, *sel + kSelColors) : std::nullopt;
    colors_ = n && *n >= 1 && *n <= 32 ? *n : c_.colorsOwned > 0 ? c_.colorsOwned : c_.colorMax;
    // ゲームが作業用のステージ（0 番など）にいても、一覧には出さず、ふつうのステージを選んだ状態にする
    auto useStage = [&] {
        stages_ = knownStages(std::move(stages_));
        if (stages_.empty()) stages_ = {kStageName.begin()->first};
        if (!stageKnown(stage_)) stage_ = stages_.front();
    };
    auto useFile = [&] { gameBgm_ = bgm_; if (fileNow_ >= 0) bgm_ = fileNow_; addFiles(); };
    if (quick_) {
        if (c_.last) { stage_ = c_.last->stage; bgm_ = c_.last->bgm; }
        else if (stage_ < 0 || stage_ >= kStageIds || bgm_ < 0 || bgm_ >= kBgmIds) stage_ = bgm_ = 0;
        stages_ = own(c_.stagesOwned, stage_);
        useStage();
        bgms_ = own(c_.bgmOwned, bgm_);
        useFile();
        return true;
    }
    stages_ = knownStages(readList(m, kSelStageCount, kSelStages, kStageIds, stage_));
    bgms_ = readList(m, kSelBgmCount, kSelBgms, kBgmIds, bgm_);
    if (stages_.size() < 2) stages_ = own(c_.stagesOwned, stage_);
    useStage();
    if (bgms_.size() < 2) bgms_ = own(c_.bgmOwned, bgm_);
    useFile();
    return true;
}

void SceneControl::setFiles(std::vector<std::pair<int, std::string>> files, int now) {
    files_ = std::move(files);
    const bool changed = now != fileNow_;
    fileNow_ = now;
    if (!kept_) return;
    if (changed) bgm_ = now >= 0 ? now : gameBgm_;  // 隠している間に、ツールで曲を変えた
    addFiles();
}

void SceneControl::addFiles() {
    bgms_.erase(std::remove_if(bgms_.begin(), bgms_.end(), isMusicFile), bgms_.end());
    for (auto& f : files_) bgms_.push_back(f.first);
    if (isMusicFile(bgm_) && std::find(bgms_.begin(), bgms_.end(), bgm_) == bgms_.end()) bgm_ = gameBgm_;  // ファイルが無くなった
}

bool SceneControl::openMenu(const IMemory& m, const Permissions& perm) {
    msg_.clear();
    if (!c_.configured() || !c_.charChange) { msg_ = tr("キャラ変更は無効です（[scene] char_change）"); return false; }
    const bool quick = quickReady(m, perm);
    if (!quick && (!perm.trainingWrites || perm.category != ModeCategory::Training || !offline(m) || !inBattle(m))) {
        msg_ = c_.quick ? tr("キャラ変更は、オフラインのトレーニング（キャラ選択と試合中）とタイトル画面・メインメニューで使えます") : tr("キャラ変更はオフラインのトレーニングでだけ使えます");
        return false;
    }
    if (kept_ && quick == quick_) { kept_ = false; open_ = true; return true; }
    kept_ = false;
    quick_ = quick;
    ownSide_ = quick && c_.last ? c_.last->side : 0;
    for (int p = 0; p < 2; ++p) {
        if (quick) {
            pick_[p] = c_.last ? c_.last->pick[p] : CharPick{p, false, 0, 0, -1};
            continue;
        }
        auto ch = readInfo(m, kPick + p * kPickStride + kPChara);
        auto co = readInfo(m, kPick + p * kPickStride + kPColor);
        auto fl = readInfo(m, kPick + p * kPickStride + kPFlags);
        if (!ch || !co || !fl) { msg_ = tr("キャラの情報が読めません"); return false; }
        pick_[p].chara = *ch >= 0 && *ch < kCharaCount ? *ch : 0;
        pick_[p].shadow = (*fl & kFlagShadow) != 0;
        auto pe = readInfo(m, kPick + p * kPickStride + kPPersona);
        auto gl = readInfo(m, kPick + p * kPickStride + kPGlasses);
        if (!pe || !gl) { msg_ = tr("キャラの情報が読めません"); return false; }
        pick_[p].color = std::max(0, *co);
        pick_[p].persona = std::max(0, *pe);
        pick_[p].glasses = std::max(-1, *gl);
    }
    if (!loadLists(m)) return false;
    open_ = true;
    row_ = side_ = 0;
    if (quick) {  // 前回と同じでよければ、決定を押すだけで始まる
        row_ = rows() - 1;
        side_ = ownSide_;
    }
    return true;
}

std::vector<std::pair<std::string, std::string>> SceneControl::remember(const IMemory& m, int ownSide) {
    std::vector<std::pair<std::string, std::string>> out;
    if (!c_.quick || !offline(m) || readInfo(m, kExit).value_or(1) != 0) return out;
    QuickPick q;
    q.side = ownSide;
    for (int p = 0; p < 2; ++p) {
        int32_t v[5];
        const uint64_t off[5] = {kPChara, kPFlags, kPColor, kPPersona, kPGlasses};
        for (int i = 0; i < 5; ++i) {
            auto r = readInfo(m, kPick + p * kPickStride + off[i]);
            if (!r) return out;
            v[i] = *r;
        }
        q.pick[p] = {v[0], (v[1] & kFlagShadow) != 0, v[2], v[3], std::max(-1, v[4])};
    }
    q.stage = readInfo(m, kStage).value_or(-1);
    if (q.stage >= 0 && !stageKnown(q.stage)) q.stage = c_.last && stageKnown(c_.last->stage) ? c_.last->stage : kStageName.begin()->first;
    q.bgm = readInfo(m, kBgm).value_or(-1);
    const std::string t = q.text();
    if (QuickPick::parse(t) && (!c_.last || c_.last->text() != t)) { c_.last = q; out.push_back({"quick_last", t}); }
    auto stages = knownStages(readList(m, kSelStageCount, kSelStages, kStageIds, q.stage));
    if (stages.size() >= 2 && stages != c_.stagesOwned) {
        std::string s;
        for (int id : stages) s += (s.empty() ? "" : ", ") + std::to_string(id);
        c_.stagesOwned = std::move(stages);
        out.push_back({"stages_owned", s});
    }
    auto sel = resolve(c_.select, m);
    auto n = sel ? readAs<int32_t>(m, *sel + kSelColors) : std::nullopt;
    if (n && *n >= 1 && *n <= 32 && *n != c_.colorsOwned) { c_.colorsOwned = *n; out.push_back({"colors_owned", std::to_string(*n)}); }
    return out;
}

int SceneControl::rows() const { return kRows + (quick_ ? 1 : 0); }
int SceneControl::lineOf(int row) const { return quick_ ? row - 1 : row; }

bool turnPick(CharPick& p, int row, int dir, int colors) {
    const CharPick was = p;
    auto turn = [](int v, int d, int lo, int n) { return lo + (((v - lo + d) % n) + n) % n; };
    switch (row) {
        case 0:
            p.chara = turn(p.chara, dir, 0, kCharaCount);
            if (!charaHasShadow(p.chara)) p.shadow = false;
            break;
        case 1:
            if (charaHasShadow(p.chara)) p.shadow = !p.shadow;
            break;
        case 2: {
            const bool together = p.persona == p.color;  // 同じ色にしていたら一緒に動かす
            p.color = turn(p.color, dir, 0, colors);
            if (together) p.persona = p.color;
            break;
        }
        case 3:
            if (charaHasPersona(p.chara)) p.persona = turn(p.persona, dir, 0, colors);
            break;
        case 4: p.glasses = turn(p.glasses, dir, -1, colors + 1); break;
        default: break;
    }
    return p.chara != was.chara || p.shadow != was.shadow || p.color != was.color || p.persona != was.persona || p.glasses != was.glasses;
}

bool SceneControl::onKey(MenuKey k) {
    if (!open_) return false;
    const int count = rows();
    auto move = [&](int d) {
        row_ = (row_ + count + d) % count;
        const int l = lineOf(row_);
        if (l < 0) side_ = ownSide_;
        else if (l < 10) side_ = l / 5;
        return false;
    };
    int dir = 0;
    switch (k) {
        case MenuKey::K8: case MenuKey::Up: return move(-1);
        case MenuKey::K2: case MenuKey::Down: return move(1);
        case MenuKey::K4: case MenuKey::Left: dir = -1; break;
        case MenuKey::K6: case MenuKey::Right: dir = 1; break;
        case MenuKey::K7: dir = -10; break;
        case MenuKey::K9: dir = 10; break;
        case MenuKey::K0: case MenuKey::Backspace: open_ = false; return false;
        case MenuKey::K5: case MenuKey::Enter:
            if (lineOf(row_) == kRowGo) { open_ = false; return true; }
            row_ = count - 1;  // どの行でも決定で「決定」の行へ
            return false;
        default: return false;
    }
    const int line = lineOf(row_);
    if (line == kRowGo) return false;
    if (line < 0) { ownSide_ ^= 1; side_ = ownSide_; return false; }
    if (line == kRowStage) { stage_ = step(stages_, stage_, dir); return false; }
    if (line == kRowBgm) { bgm_ = step(bgms_, bgm_, dir); return false; }
    turnPick(pick_[line / 5], line % 5, dir, colors_);
    return false;
}

// ゲーム自身の「対戦カードから試合を始める」（リプレイの一覧から試合へ進むときと同じ道）を、トレーニングとして頼む。
// 場面の片付けと切り替えはゲームがする
bool SceneControl::startQuick(const IMemory& m, IMemoryWriter& w, const Permissions& perm) {
    auto a = resolve(c_.info, m);
    if (!a || !quickReady(m, perm)) return false;
    const int32_t training = kModeTraining, one = 1, zero = 0;
    bool ok = w.write(*a + kOwner, &zero, 4);
    auto put = [&](uint64_t off, int32_t v) { ok = ok && w.write(*a + off, &v, 4); };
    for (int p = 0; p < 2; ++p) {  // キャラ選択を通ったときと同じ形にする
        const uint64_t rec = static_cast<uint64_t>(p) * kEntryStride, at = kPick + static_cast<uint64_t>(p) * kPickStride;
        put(at + kPSlot, p ? 0 : 1);
        put(at + kPSong, 0x15);
        put(kRChara + rec, pick_[p].chara);
        put(kRSong + rec, 0x15);
        put(kRColor + rec, pick_[p].color);
        put(kRPersona + rec, pick_[p].persona);
        put(kRGlasses + rec, pick_[p].glasses);
        put(kRDone + rec, 1);
        put(kEntryMode + rec, training);
        put(kEntry + rec, p ? zero : one);
    }
    put(kMenuNote, 0);
    put(kMode, training);
    return ok;
}

bool SceneControl::apply(const IMemory& m, IMemoryWriter& w, const Permissions& perm) {
    const bool quick = quick_;
    if (quick) {
        bool ok = quickReady(m, perm);
        for (uint64_t off : {kOwner, kEntry, kEntryMode, kEntry + kEntryStride, kEntryMode + kEntryStride}) ok = ok && readInfo(m, off);
        if (!ok) { msg_ = tr("今はトレーニングを始められません"); return false; }
        QuickPick q;
        q.pick[0] = pick_[0];
        q.pick[1] = pick_[1];
        q.stage = stage_;
        q.bgm = isMusicFile(bgm_) ? gameBgm_ : bgm_;
        q.side = ownSide_;
        c_.last = q;
    }
    auto a = resolve(c_.info, m);
    const auto mode = readInfo(m, kMode), exit = readInfo(m, kExit);
    if (!quick && (!a || !c_.configured() || !c_.charChange || !perm.trainingWrites || perm.category != ModeCategory::Training ||
        !mode || *mode != kModeTraining || !offline(m) || !inBattle(m) || !exit || *exit != 0)) {
        msg_ = tr("今はキャラを変えられません");
        return false;
    }
    if (pick_[0].chara == pick_[1].chara && pick_[0].color == pick_[1].color)
        pick_[1].color = (pick_[0].color + 1) % std::max(2, colors_);  // 同キャラ同色を避ける
    for (int p = 0; p < 2; ++p) {
        const uint64_t at = *a + kPick + p * kPickStride;
        auto f = readAs<int32_t>(m, at + kPFlags);
        if (!f) { msg_ = tr("キャラの情報が読めません"); return false; }
        const int32_t ch = pick_[p].chara, co = pick_[p].color;
        const int32_t pe = pick_[p].persona, gl = pick_[p].glasses;
        int32_t fl = *f & ~(kFlagShadow | kFlagSpecial);
        if (pick_[p].shadow) fl |= kFlagShadow;
        if (ch == 16) fl |= kFlagSpecial;
        if (quick) fl = p ? fl & ~kFlagHuman : fl | kFlagHuman;  // 1P だけが人、2P はダミー
        bool ok = w.write(at + kPChara, &ch, 4) && w.write(at + kPColor, &co, 4) && w.write(at + kPFlags, &fl, 4);
        ok = ok && w.write(at + kPPersona, &pe, 4) && w.write(at + kPGlasses, &gl, 4);
        if (!ok) { msg_ = tr("書き込めませんでした"); return false; }
    }
    const int32_t st = stage_, bg = isMusicFile(bgm_) ? gameBgm_ : bgm_;
    if (!w.write(*a + kStage, &st, 4) || !w.write(*a + kBgm, &bg, 4)) { msg_ = tr("書き込めませんでした"); return false; }
    if (quick && !startQuick(m, w, perm)) { msg_ = tr("書き込めませんでした"); return false; }  // 内容がそろってから、モードを変える
    const int32_t e = kExitReload;
    if (!w.write(*a + kExit, &e, 4)) { msg_ = tr("書き込めませんでした"); return false; }
    fixTicks_ = 1800;
    msg_ = quick ? tr("トレーニングを始めます") : tr("キャラを変えて読み直します");
    return true;
}

UiWindow SceneControl::menuWindow() const {
    UiWindow w;
    w.title = quick_ ? tr("トレーニングを始める") : tr("キャラクター・ステージ・曲");
    w.caption = "TRAINING";
    int r = 0;
    auto section = [&](const char* name) { UiRow s; s.kind = UiRow::Kind::Section; s.label = name; w.rows.push_back(s); };
    auto field = [&](const char* label, std::string value, std::string sub = "", bool enabled = true) {
        UiRow f;
        f.kind = UiRow::Kind::Field;
        f.label = label;
        f.value = std::move(value);
        f.sub = std::move(sub);
        f.enabled = enabled;
        f.selected = r++ == row_;
        w.rows.push_back(f);
    };
    const std::string of = " / " + std::to_string(colors_);
    if (quick_) {
        section(tr("操作"));
        field(tr("操作する側"), ownSide_ ? "2P" : "1P");
    }
    for (int p = 0; p < 2; ++p) {
        const CharPick& c = pick_[p];
        const bool sh = charaHasShadow(c.chara), pe = charaHasPersona(c.chara);
        section(p == 0 ? "1P" : "2P");
        field(tr("キャラクター"), charaName(c.chara));
        field(tr("タイプ"), c.shadow ? tr("シャドウ") : tr("ノーマル"), sh ? "" : tr("固定"), sh);
        field(tr("カラー"), std::to_string(c.color + 1) + of);
        field(tr("ペルソナのカラー"), pe ? std::to_string(c.persona + 1) + of : tr("なし"), "", pe);
        field(tr("メガネ"), c.glasses < 0 ? tr("なし") : std::to_string(c.glasses + 1) + of);
    }
    auto named = [](const std::map<int, std::string>& own, int id, std::string def) {
        auto it = own.find(id);
        return it != own.end() ? it->second : def;
    };
    section(tr("ステージ・曲"));
    field(tr("ステージ"), named(c_.stageNames, stage_, stageName(stage_)), position(stages_, stage_));
    const auto file = std::find_if(files_.begin(), files_.end(), [&](auto& f) { return f.first == bgm_; });
    field(tr("曲"), file != files_.end() ? file->second : named(c_.bgmNames, bgm_, bgmName(bgm_)));
    {
        const std::string who = bgmNote(bgm_), pos = position(bgms_, bgm_);
        w.rows.back().note = who.empty() ? pos : who + "　·　" + pos;
    }
    UiRow go;
    go.kind = UiRow::Kind::Button;
    go.label = quick_ ? tr("この内容でトレーニングを始める") : tr("この内容で試合を読み直す");
    go.selected = lineOf(row_) == kRowGo;
    w.rows.push_back(go);
    w.hints = {{"↑↓", tr("選ぶ")}, {"←→", tr("変える")}, {"A / Enter", tr("決定")}, {"B / Esc", tr("閉じる")},
               {tr("LB・RB / C・D / テンキー7・9"), tr("10 ずつ変える")}, {"SELECT", quick_ ? tr("ツールへ") : tr("ダミーの行動へ")}};
    // 絵: 最後に選んでいた側のキャラと、今のステージ
    const CharPick& c = pick_[side_];
    auto& v = w.preview;
    v.chara = c.chara;
    v.color = c.color;
    v.persona = charaHasPersona(c.chara) ? c.persona : -1;
    v.glasses = c.glasses;
    v.shadow = c.shadow;
    v.stage = stage_;
    v.tag = side_ == 0 ? "1P" : "2P";
    v.title = charaName(c.chara);
    v.stageTitle = named(c_.stageNames, stage_, stageName(stage_));
    return w;
}

}  // namespace p4im
