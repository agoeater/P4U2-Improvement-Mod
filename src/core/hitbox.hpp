// 当たり判定（喰らい判定・攻撃判定）の座標を、画面上の四角形に直す。
// P4U2 の内部の単位・向き・カメラの仕様は確認できていないため、変換の係数はすべて settings.ini で調整し、
// トレーニング中にホットキーで合わせ込めるようにしています（[hitbox] の各項目）。
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace p4im {

enum class BoxKind : uint8_t { Hurt, Hit, Push, Throw, Other };

// 無敵の種類（組み合わせ）
enum : uint8_t {
    kInvAll = 1, kInvThrow = 2, kInvPoint = 4,  // 全身・投げ・攻撃を受け止める（ガードポイントなど）
    kInvHead = 8, kInvFoot = 16, kInvChest = 32, // その属性の攻撃だけ（頭・足・牽制）
    kInvShot = 64,                              // 飛び道具だけ
    kInvNotThrow = 128,                         // kInvAll と一緒に付く。投げには当たる
    kInvPart = kInvHead | kInvFoot | kInvChest | kInvShot,
};

struct Box {
    BoxKind kind = BoxKind::Hurt;
    double x = 0, y = 0, w = 0, h = 0;  // キャラの原点から見た位置（キャラ内部の単位）
    bool world = false;  // true なら世界の単位で、x は前が正・y は上が正（y = 下端）。押し合い・投げ間合いに使う
    bool spent = false;  // もう当てた攻撃判定（当て終わっているので、同じ攻撃では当たらない）。枠だけ薄く出す
};

struct CharSnapshot {
    bool valid = false;
    double posX = 0, posY = 0;  // 世界座標（ゲーム内部の単位）
    bool facingRight = true;
    uint8_t inv = 0;  // 無敵の種類（喰らい判定・押し合い判定の色を変える）
    int owner = 2;    // 飛び道具などの持ち主（0 = 1P、1 = 2P、2 = 分からない）
    std::vector<Box> boxes;
};

struct Camera {
    double x = 0, y = 0;  // 画面中央が見ている世界座標
    double zoom = 1;
};

struct Projection {
    double posScale = 1;        // 位置の値 → 世界単位
    double boxScale = 1;        // 判定の値 → 世界単位
    double pixelsPerUnit = 1;   // ズーム 1 のときの 1 世界単位あたりのピクセル（基準解像度）
    double baseWidth = 1920;    // 上の値を決めた解像度
    double groundY = 0.85;      // 地面（Y=0）の画面上の位置（高さに対する割合）
    double offsetX = 0, offsetY = 0;  // 微調整（ピクセル, 基準解像度）
    bool boxYDown = false;      // 判定の y が下向きに増えるなら true
    bool flipWhenFacingLeft = true;  // boxesFaceLeft が false のとき、左向きなら左右反転する
    bool boxesFaceLeft = false;      // 判定のデータが左向きで作られているなら true（右向きのとき左右反転する）
    bool cameraYFollows = true; // カメラの Y を引くか
};

struct ScreenRect {
    float left = 0, top = 0, right = 0, bottom = 0;
    BoxKind kind = BoxKind::Hurt;
    int player = 0;
    uint8_t inv = 0;
    bool spent = false;
};

// 一部の攻撃だけの無敵の短い印（「頭」など。訳したもの。全身無敵など、色だけで分かるものは空）
std::string invLabel(uint8_t inv);

// 判定の色と描き方
struct Colors {
    uint32_t hurt = 0x6000C000, hurtEdge = 0xFF00FF00;
    uint32_t hit = 0x60FF0000, hitEdge = 0xFFFF2020;
    uint32_t origin = 0xFFFFFFFF;
    uint32_t invuln = 0x50FFFFFF, invulnEdge = 0xFFFFFFFF;  // 全身無敵のときの喰らい判定
    uint32_t point = 0x50A050FF, pointEdge = 0xFFB070FF;     // 攻撃を受け止める状態のときの喰らい判定
    uint32_t part = 0x505C8CFF, partEdge = 0xFF6C9CFF;       // 頭属性だけ・飛び道具だけなど、一部の攻撃に無敵のとき
    uint32_t push = 0x38FFE040, pushEdge = 0xFFFFE040;       // 押し合い判定
    uint32_t pushInv = 0xFF40E0FF;                           // 投げ無敵のときの押し合い判定の線
    uint32_t throwFill = 0x40FF40FF, throwEdge = 0xFFFF60FF; // 投げ間合い
    int line = 1;    // 枠の太さ（縦 1080 の画面でのドット数）
    int fill = 100;  // 塗りの濃さ（%。上の色の濃さに掛ける）
};

// screenW/H は実際の描画先の大きさ
std::vector<ScreenRect> projectBoxes(const CharSnapshot& c, int player, const Camera& cam,
                                     const Projection& pr, double screenW, double screenH);

// 出す判定。F2 の入・切とは別に、種類と側ごとに選べる
struct BoxFilter {
    bool hurt = true, hit = true, push = true, throwRange = true, origin = true;
    bool side[2] = {true, true};
    bool shows(const ScreenRect& r) const;
};

// 重ねて描く順（喰らい → 押し合い → 投げ間合い → 攻撃）に並べ替える
void layerBoxes(std::vector<ScreenRect>& rects);
uint32_t scaleAlpha(uint32_t argb, int percent);

// 原点（キャラの足元）を画面座標に直す（目印の十字を描くため）
void projectPoint(double worldX, double worldY, const Camera& cam, const Projection& pr,
                  double screenW, double screenH, float* outX, float* outY);

// ゲームの絵が出ている範囲。ゲームはいつも 16:9 で描き、横長・縦長の画面では余りが黒い帯になる。
// 帯はゲームが塗り直さないので、そこに描いたものは残り続ける。mod はこの範囲の中だけに描く
struct GameRect { int x = 0, y = 0, w = 0, h = 0; };
GameRect gameRect(int screenW, int screenH);

// 画面外に完全に出ている四角形・幅や高さが 0 以下のものを除く
std::vector<ScreenRect> clipToScreen(const std::vector<ScreenRect>& in, double screenW, double screenH);

}  // namespace p4im
