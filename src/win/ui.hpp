// mod の画面の見た目（ウィンドウ・フレームメーター・回線グラフ）
#pragma once
#include "../core/frame_meter.hpp"
#include "../core/hitbox.hpp"
#include "../core/net_meter.hpp"
#include "../core/online.hpp"
#include "../core/preview.hpp"
#include "../core/ui_model.hpp"
#include "overlay.hpp"

namespace p4im::win {

struct UiTheme { DWORD accent = 0xFFFFD21F; };

// 開いたときの出方と、選んでいる行の印の動き
struct UiAnim {
    float shown = 0;      // 0〜1
    float mark = -1;      // 印の高さ（-1 = まだ無い）
    void reset() { shown = 0; mark = -1; }
};

// 画面の真ん中に出す設定ウィンドウ。pd があれば右に絵を付ける
void drawMenu(Overlay& o, const UiWindow& w, int screenW, int screenH, float scale, const UiTheme& th, UiAnim& anim, float dt,
              const PreviewData* pd = nullptr, const PreviewData::Tint& tint = {});
// 左上の情報パネル
// 判定を重ねて描く。塗りを全部描いてから枠を描くので、重なっても枠が隠れない
void drawHitboxes(Overlay& o, const std::vector<ScreenRect>& rects, const std::vector<std::pair<float, float>>& origins, const Colors& col, float s);
void drawPanel(Overlay& o, const UiWindow& w, float x, float y, float scale, const UiTheme& th);
void drawFrameMeter(Overlay& o, const FrameMeter& fm, int screenW, int screenH, float scale);
void drawNetGraph(Overlay& o, const NetMeter& net, int screenW, int screenH, float scale);
void drawOnlineCard(Overlay& o, const OnlineCard& card, int screenW, int screenH, float scale, const UiTheme& th);

}  // namespace p4im::win
