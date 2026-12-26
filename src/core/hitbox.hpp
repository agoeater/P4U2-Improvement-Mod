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
enum : uint8_t { kInvAll = 1, kInvThrow = 2, kInvPoint = 4 };  // 全身・投げ・一部の攻撃を受け止める（ガードポイントなど）

struct Box {
    BoxKind kind = BoxKind::Hurt;
    double x = 0, y = 0, w = 0, h = 0;  // キャラの原点から見た位置（キャラ内部の単位）
    bool world = false;  // true なら世界の単位で、x は前が正・y は上が正（y = 下端）。押し合い・投げ間合いに使う
};

struct CharSnapshot {
    bool valid = false;
    double posX = 0, posY = 0;  // 世界座標（ゲーム内部の単位）
    bool facingRight = true;
    uint8_t inv = 0;  // 無敵の種類（喰らい判定・押し合い判定の色を変える）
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
};

// screenW/H は実際の描画先の大きさ
std::vector<ScreenRect> projectBoxes(const CharSnapshot& c, int player, const Camera& cam,
                                     const Projection& pr, double screenW, double screenH);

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
