#include "defaults.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "i18n.hpp"

namespace p4im {

namespace {
// ゲームの中の場所（Steam 版。restart.cpp の isKnownGame() が確かめる版のもの）と、ふだん変えない値。
// 使う人の p4u2im.ini に書いてあっても変わらない（userSettings）。
constexpr char kBuiltin[] = R"INI(
[mode]
address = $main+0xD0DE80
address_type = i32
training = 9
replay = 7
offline_versus = 3
offline_other = 0, 1, 2, 15, 16
online = 4
menu = 13
online_flag = $main+0x9156B4
online_flag_type = i32
debounce_frames = 30
[net]
sample_hz = 10
history_sec = 60
[online]
data = $main+0x8E0E50
session = $main+0x8E0E40
match = $main+0x9153E0
rank_state = $main+0x655580
train_setting = $main+0xF9F740
scene = $main+0xD0DE84
flow_log = false
ping = $main+0x1513514
pending = $main+0x14FC310
[players]
p1 = $main+0xD0EA40, 0
p2 = $main+0xD0EA48, 0
pos_x = 0x3B8:i32
pos_y = 0x3BC:i32
facing = 0x3B4:i32
facing_right_value = 0
hp = 0xBC4:i32
actionable = 0x230C:u32&0x4000000
hitstun = 0x3A8:u32&0x4
blockstun = 0x22FC:u32&0x100
state_name = 0x20E0:u8
attack_ready = 0x230C:u32&0x10000000
invuln = 0x22FC:u32&0x80000, 0x3A8:u32&0x800
invuln_throw = 0x231C:i32>0
invuln_point = 0xB90:i32>0, 0xB94:u32&0x6
armor = 0xBA0:i32>0
guard_type = 0xB98:i32
guard_flags = 0xB94:u32
guard_attr = 0xBB4:i32
[boxes]
hurt_ptr = 0x68:u64
hurt_count = 0xF4:i32
hit_ptr = 0x70:u64
hit_count = 0xF8:i32
indirect = false
stride = 0x14
x = 0x4:f32
y = 0x8:f32
w = 0xC:f32
h = 0x10:f32
max_boxes = 32
shift_x = 0x17C:i32
shift_y = 0x180:i32
[entities]
list = $main+0xE88ED0, 0
count = 162
active = 0x14:u32&0x1
owner = 0x280:u64
[object]
is_char = 0x30:i32
parent = 0x2A8:u64
parent_center = 0x2D0:u64
holder = 0x5D8:u64
held = 0x3A8:u32&0x2000
held_follow = 0x3A8:u32&0x40000000
face_link = 0x2B0:u64
scale_link = 0x2D8:u64
rot_link = 0x298:u64
scale_x = 0x3D8:i32
scale_y = 0x3DC:i32
rot = 0x3CC:i32
box_link = 0x2E8:u64
center_stand = 0x4970:i32
center_crouch = 0x4974:i32
center_low = 0x4978:i32
center_air = 0x4974:i32
center_near = 0x4970:i32
air = 0x2300:u32&0x1000
crouch = 0x22FC:u32&0x1
low = 0x22FC:u32&0x4
hit_state = 0x3A0:u32&0x100
hit_on = 0x3A8:u32&0x200
hit_off = 0x3A8:u32&0x4000480
hits = 0x5F8:i32
hits_max = 0x5FC:i32
hurt_off = 0x3A8:u32&0x800
hit_list = 0x588:u64
tall = 0x19C:i32
[push]
width = 0x488:i32
up = 0x48C:i32
down = 0x490:i32
front = 0x494:i32
low = 0x22FC:u32&0x4
crouch = 0x22FC:u32&0x1
wide = 0x22FC:u32&0x80
throw_range = 0x65C:i32
[combo]
points = 0x4DC4:i32
rate_table = $main+0x7AF6F0
stun_table = $main+0x7AF970
char_rate = 0x496D:u8
awake = 0x2300:u32&0x400
awake_rate = 62.5
shadow = $main+0xD0E258
shadow_rate = 90
entries = 39
step = 100
[color]
textures = $main+0x8B4180
banks = $main+0xE65728
[replay]
manager = $main+0x812E40
frame = 0x68970
round = 0x68974
control = 0x68978
inputs = 0xB2C
input_frames = 9000
length = 0x2B4
length_stride = 0xCC
[input]
player = 1
buffers = 0x288CC
commands = 0x28A48
side = 0x2308
side_stride = 0x11E
state_name = 0x20E0
state_time = 0x1B0
direction_base = 0x37
direction_step = 0xD
names = 632146:0xB6 641236:0xB7 236236:0xB2 214236:0xB8 236214:0xB9 41236:0xAF 63214:0xB1 623:0xAD 421:0xB0 236:0xAC 214:0xAE 222:0xCC 22:0xBA 溜46:0xBC 溜28:0xBD 66:0xE1 44:0xE0
[camera]
x = $main+0x7AD2E8
x_type = i32
y = $main+0x7AD2EC
y_type = i32
zoom = $main+0x7AD318
zoom_type = f32
zoom_inverse = true
[hitbox]
pos_scale = 0.001
box_scale = 1
pixels_per_unit = 1.52
base_width = 1920
ground_y = 0.885
offset_x = 22
offset_y = 6
box_y_down = true
camera_y_follows = true
calib_step_px = 2
calib_step_scale = 0.01
boxes_face_left = true
[training]
frame_counter = $main+0xD0EA40, 0x8
frame_counter_type = i32
[dummy]
play_state = $main+0xF72220
play_slot = $main+0xF72224
play_value = 3
start_from = 0, 1, 3
state_name = 0x20E0
wakeup_states = CmnActDown, CmnActUkemi
burst_gauge = $main+0xE9A410
burst_lock_hit = 0x290->0x608:i32>2, 0x960:i32!=0
burst_reversal = 0x3A8:u32&0x4, 0x3AC:u32&0x10, 0x22FC:u32&0x44000, 0x2300:u32&0x80000, 0x231C:i32>0
burst_lock = 0x280->0x2B0D0:i32!=0, 0x280->0x2B0D8:u32&0x12, 0x3A8:u32&0x2000, 0x3AC:u32&0x40, 0x2B018:u32&0x8, 0x48DC:i32!=0, 0x22FC:u32&0x400000
record_data = $main+0x9E8BF0
record_stride = 0x12D4
record_frames = 2400
command_slot = 5
[tools]
enabled = true
pause_flag = $main+0x8D94F0
state_manager = $main+0x14FAC90
model_slots = $main+0x7A9CA0
model_pool = $main+0x6520A0
pad_slots = $main+0xD0EA54
owner_side = $main+0xD0E294
hud_flag = $main+0x148D108
bgm_live = true
[scene]
vs_skip_modes = 0, 1, 2, 3, 7, 9, 11, 12
char_color_max = 28
info = $main+0xD0DDF0
net = $main+0x9153E0
vs_ctr = $main+0x1490960
tasks = $main+0xD0EF58
load_task_vtable = 0x599250
select = $main+0xEC1BC0
confirm = $main+0x922F3C
popup = $main+0x8108E0
quick_scenes = 25
quick_title = 8, 4
)INI";

// 使う人が変える設定。初めて起動したとき、この順に説明つきで p4u2im.ini に書き出す
struct Item { const char *key, *value, *note; };
struct Section { const char *name, *note; std::vector<Item> items; };
const std::vector<Section>& sections() {
    static const std::vector<Section> v = {
        {"general", "", {
            {"language", "auto", N_("画面の文字の言語: auto（Windows に合わせる）, ja 日本語, en English, zh 简体中文, ko 한국어, pt Português, es Español")},
            {"enabled", "true", N_("false にすると、この mod は何もしません")},
            {"ui_scale", "1.0", N_("mod の画面の大きさ")},
            {"ui_accent", "FFD21F", N_("差し色（RRGGBB）。例: FFD21F 黄、4DA3FF 青、FF4D6A 赤")},
        }},
        {"keys", N_("キーの割り当て。F1〜F12, HOME, END, INSERT, DELETE, TAB, PAUSE, A〜Z, 0〜9 など。NONE で割り当てなし"), {
            {"panel", "F1", N_("左上の情報パネル")},
            {"hitboxes", "F2", N_("当たり判定")},
            {"frame_meter", "F3", N_("フレームメーター")},
            {"net", "F4", N_("オンラインの戦績と回線。対戦中は、押すたびに グラフを隠す → 全部隠す → 全部出す")},
            {"damage", "F5", N_("ダメージ表示")},
            {"save_state", "F6", N_("状態を保存（リプレイでは、ここから操作）")},
            {"load_state", "F7", N_("状態を読み込む（リプレイでは、やり直し）")},
            {"pause", "F8", N_("一時停止とその解除")},
            {"step", "F9", N_("コマ送り（押し続けると続けて送ります）")},
            {"reload", "F10", N_("このファイルを読み直す")},
            {"dummy_actions", "F11", N_("ダミーの行動")},
            {"char_change", "HOME", N_("キャラ・ステージ・曲の変更")},
            {"tools", "TAB", N_("ツール")},
            {"reset_damage", "DELETE", N_("ダメージ表示を 0 に戻す")},
            {"calibrate", "NONE", N_("判定の表示がキャラの絵とずれたときの位置合わせ")},
            {"calibrate_save", "F9", N_("位置合わせの値を保存")},
            {"pad_save_state", "0", N_("アケコン・パッドの割り当て（ツールの「ボタン」で登録すると、ここに入ります）")},
            {"pad_load_state", "0", ""},
            {"pad_pause", "0", ""},
            {"pad_step", "0", ""},
        }},
        {"mode", "", {
            {"overlay_allowed", "training, replay, offline_versus", N_("当たり判定などを出すモード。オンラインでは出せません")},
        }},
        {"scene", "", {
            {"vs_skip", "true", N_("対戦カードを、どれかのボタンで飛ばせるようにする（オフラインだけ）")},
            {"vs_skip_auto", "false", N_("true にすると、ボタンを押さなくても飛ばします")},
            {"char_change", "true", N_("トレーニング中のキャラ・ステージ・曲の変更")},
            {"quick_training", "true", N_("タイトル画面かメインメニューで HOME を押すと、キャラを選んで直接トレーニングを始められるようにする")},
        }},
        {"hitbox", "", {
            {"show_hurt", "true", N_("喰らい判定を出すか")},
            {"show_hit", "true", N_("攻撃判定を出すか")},
            {"show_push", "true", N_("押し合い判定を出すか")},
            {"show_throw", "true", N_("投げ間合いを出すか")},
            {"show_origin", "true", N_("足元の十字を出すか")},
            {"show_1p", "true", N_("1P の判定を出すか")},
            {"show_2p", "true", N_("2P の判定を出すか")},
            {"line", "1", N_("枠の太さ（1〜10）")},
            {"fill", "100", N_("塗りの濃さ（%。0〜200）")},
        }},
        {"colors", N_("判定の色（AARRGGBB）"), {
            {"hurt_fill", "4000C000", ""},
            {"hurt_edge", "FF00FF00", ""},
            {"hit_fill", "50FF0000", ""},
            {"hit_edge", "FFFF2020", ""},
            {"origin", "FFFFFFFF", ""},
        }},
        {"input", "", {
            {"show", "false", N_("入力の受付（押したボタンが何フレーム後に技になったか）を出すか")},
        }},
        {"color", "", {
            {"use", "true", N_("カラー編集で作った色を使うか（変わるのは自分の画面だけ）")},
            {"online", "true", N_("オンラインの対戦でも使うか（変わるのは自分の画面だけ）")},
        }},
        {"graphics", "", {
            {"vsync", "game", N_("垂直同期: game = ゲームのまま, on, off。次の起動から変わります")},
        }},
        {"replay", "", {
            {"side", "1", N_("リプレイの途中から操作するとき、動かす側（1 か 2）")},
            {"archive", "true", N_("ゲームが保存したリプレイを p4u2im_replay フォルダにも残す（ゲームの一覧から消えても残ります）")},
        }},
        {"online", "", {
            {"share", "all", N_("同じ mod を入れている対戦相手と送り合うもの: all（カラーと曲）/ color（カラーだけ）/ off（しない）")},
            {"card_skip", "false", N_("2 人部屋のプレイヤーマッチで、対戦カードを自動で飛ばすか（相手も同じ mod でオンにしているときだけ）")},
            {"input_delay", "-1", N_("2 人部屋のプレイヤーマッチの入力遅延（-1 = ゲームのまま、0〜6 フレーム）。相手も同じ mod で選んでいるときだけ使い、大きいほうの値を 2 人とも使います")},
            {"rematch", "false", N_("2 人部屋のプレイヤーマッチで、試合のあとに再戦を選べるようにするか（相手も同じ mod でオンにしているときだけ）。2 人とも選ぶと、準備完了とキャラ選択を自動で進めます")},
            {"train_set", "false", N_("2 人部屋のオンラインのトレーニングで、キャラクター個別設定の値を選ぶか（相手も同じ mod でオンにしているときだけ）。値はゲーム中の画面（TAB）で選びます")},
            {"auto_login", "false", N_("ゲームを起動してメインメニューに着いたら、自動でネットワークにログインするか（メニューで NETWORK を開いたときと同じ）")},
            {"rank_entry", "false", N_("自動ログインのあと、ランクマッチに自動でエントリーするか（始める前に数秒待ち、どれかボタンを押すと止まる）")},
            {"rank_pick", "", N_("ランクマッチにエントリーする内容（ゲーム中の画面で選ぶと、ここに入ります）")},
            {"join_notice", "true", N_("プレイヤーマッチの対戦中に、誰かが部屋へ入ってきたら、名前と部屋主との ping を画面の上に数秒出すか（読むだけで、保存も送信もしません）")},
            {"room_mods", "true", N_("プレイヤーマッチの部屋で、同じ mod を入れている人を見分けて名前を出すか（部屋にいる人に短い合図を送り、相手からも見えます。名前は保存も送信もしません）")},
            {"graph", "true", N_("オンラインの対戦中、右下に ping とロールバックのグラフを出すか")},
            {"log", "true", N_("オンラインの試合の結果を p4u2im_rank.csv に残す（段位とカラーのグラフに使います）")},
            {"perf_log", "true", N_("対戦ごとのフレームレート・mod の処理時間・回線・入力遅延を p4u2im_perf.csv に、遅れたコマを p4u2im_slow.csv に残す（カクつきの原因を調べるため。名前は入らず、送信もしません）")},
        }},
        {"update", "", {
            {"check", "true", N_("起動したときに、新しい版が出ているか GitHub の公開ページで確かめるか（知らせるだけ。ダウンロードや入れ替えはしない）")},
        }},
        {"dummy", N_("ダミーの行動。くわしい設定はゲーム中の画面（F11）で変えると、ここに入ります"), {
            {"start_on", "false", N_("起動したときからオンにするか")},
            {"player", "2", N_("ダミーは 1P と 2P のどちらか")},
        }},
    };
    return v;
}

// ひな形には書かないが、p4u2im.ini で変えてよい設定（多くは、ゲーム中の画面で変えると mod が書き込む）
const std::map<std::string, std::set<std::string>>& extraSettings() {
    static const std::map<std::string, std::set<std::string>> v = [] {
        std::map<std::string, std::set<std::string>> m = {
            {"scene", {"quick_last", "stages_owned", "colors_owned"}},
            {"hitbox", {"pixels_per_unit", "offset_x", "offset_y", "boxes_face_left", "box_y_down"}},  // 位置合わせ
            {"online", {"flow_log", "bgm", "bgm_file", "train_values"}},
            {"tools", {"enabled", "bgm_live", "bgm_owned", "training_bgm_file", "practice_delay", "frame_stop"}},
            {"update", {"skip"}},
            {"dummy", {"burst_chance"}},
        };
        for (const char* when : {"wakeup", "guard", "hit"})
            for (const char* what : {"_slots", "_commands", "_chance", "_delay", "_delay_random"}) m["dummy"].insert(std::string(when) + what);
        return m;
    }();
    return v;
}

bool mayChange(const std::string& section, const std::string& key) {
    for (auto& s : sections())
        if (section == s.name && std::any_of(s.items.begin(), s.items.end(), [&](const Item& i) { return key == i.key; })) return true;
    const auto e = extraSettings().find(section);
    return e != extraSettings().end() && e->second.count(key) != 0;
}
}  // namespace

Ini userSettings(const Ini& own, std::vector<std::string>* ignored) {
    Ini out;
    const Ini def = defaultIni();
    for (auto& [s, kv] : own.sections())
        for (auto& [k, v] : kv) {
            if (mayChange(s, k)) out.set(s, k, v);
            else if (ignored && !v.empty() && v != def.get(s, k)) ignored->push_back("[" + s + "] " + k);
        }
    return out;
}

Ini defaultIni() {
    std::string s = kBuiltin;
    for (auto& sec : sections()) {
        s += std::string("\n[") + sec.name + "]\n";
        for (auto& i : sec.items) if (*i.value) s += std::string(i.key) + " = " + i.value + "\n";
    }
    return Ini::parse(s);
}

std::string iniTemplate() {
    std::string s = std::string("; ") + tr("P4U2 Improvement Mod の設定。消すと、次の起動で初めの内容に戻ります。ゲーム中に変えたときは F10 で読み直せます") + "\n";
    for (auto& sec : sections()) {
        s += "\n";
        if (*sec.note) s += std::string("; ") + tr(sec.note) + "\n";
        s += std::string("[") + sec.name + "]\n";
        const bool keys = std::string(sec.name) == "keys";
        for (auto& i : sec.items) {
            std::string line = std::string(i.key) + " = " + i.value;
            if (*i.note && keys) line += std::string(line.size() < 24 ? 24 - line.size() : 1, ' ') + "; " + tr(i.note);
            else if (*i.note) s += std::string("; ") + tr(i.note) + "\n";
            s += line + "\n";
        }
    }
    return s;
}

}  // namespace p4im
