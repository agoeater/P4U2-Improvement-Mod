// 画面の見た目を、ゲームを起動せずに画像で確かめる道具。本物と同じ描画コードを使う。
// 使い方: ui_preview.exe 出力フォルダ [差し色 RRGGBB] [幅 高さ] [p4u2im_preview.dat]
#include <windows.h>
#include <d3d9.h>

#include <cstdio>
#include <filesystem>
#include <functional>
#include <fstream>
#include <iterator>
#include <string>

#include "../src/core/defaults.hpp"
#include "../src/core/controller.hpp"
#include "../src/core/scene_control.hpp"
#include "../src/win/log.hpp"
#include "../src/win/ui.hpp"
#include "../tests/fake_memory.hpp"

using namespace p4im;
using namespace p4im::win;

static bool saveBmp(IDirect3DDevice9* dev, const std::wstring& path) {
    IDirect3DSurface9 *bb = nullptr, *sys = nullptr;
    if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb))) return false;
    D3DSURFACE_DESC d{};
    bb->GetDesc(&d);
    D3DLOCKED_RECT lr{};
    if (FAILED(dev->CreateOffscreenPlainSurface(d.Width, d.Height, d.Format, D3DPOOL_SYSTEMMEM, &sys, nullptr)) ||
        FAILED(dev->GetRenderTargetData(bb, sys)) || FAILED(sys->LockRect(&lr, nullptr, D3DLOCK_READONLY))) return false;
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    ih.biSize = sizeof ih;
    ih.biWidth = static_cast<LONG>(d.Width);
    ih.biHeight = -static_cast<LONG>(d.Height);
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + d.Width * d.Height * 4;
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    std::fwrite(&fh, sizeof fh, 1, f);
    std::fwrite(&ih, sizeof ih, 1, f);
    for (UINT y = 0; y < d.Height; ++y) std::fwrite(static_cast<char*>(lr.pBits) + y * lr.Pitch, 4, d.Width, f);
    std::fclose(f);
    sys->UnlockRect();
    sys->Release();
    bb->Release();
    return true;
}

int wmain(int argc, wchar_t** argv) {
    const std::wstring out = argc > 1 ? argv[1] : L".";
    UiTheme theme;
    if (argc > 2) theme.accent = 0xFF000000 | std::stoul(argv[2], nullptr, 16);
    const int W = argc > 4 ? _wtoi(argv[3]) : 1920, H = argc > 4 ? _wtoi(argv[4]) : 1080;

    HWND wnd = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);  // 表示しない
    IDirect3D9Ex* d3d = nullptr;  // ゲームと同じ 9Ex。全画面のゲームが動いていても使える
    Direct3DCreate9Ex(D3D_SDK_VERSION, &d3d);
    D3DPRESENT_PARAMETERS pp{};
    pp.BackBufferWidth = W;
    pp.BackBufferHeight = H;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow = wnd;
    pp.Windowed = TRUE;
    IDirect3DDevice9Ex* dev = nullptr;
    const HRESULT hr = d3d ? d3d->CreateDeviceEx(d3d->GetAdapterCount() - 1, D3DDEVTYPE_HAL, wnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, nullptr, &dev) : E_FAIL;
    if (FAILED(hr)) {
        std::printf("D3D9 を使えません（%08lX、窓 %p、画面 %u）\n", static_cast<unsigned long>(hr), static_cast<void*>(wnd), d3d ? d3d->GetAdapterCount() : 0);
        return 1;
    }
    Overlay o;
    if (argc > 6) setLang(static_cast<Lang>(_wtoi(argv[6])));  // 0 ja, 1 en, 2 zh, 3 ko, 4 pt, 5 es
    o.setLang(lang());
    o.setDevice(dev);
    const float s = H / 1080.f;

    // キャラ変更メニュー（テストと同じ偽のメモリから）
    constexpr uint64_t G = 0x140D0DDF0ull, S = 0x140EC1BC0ull;
    FakeMemory m;
    for (int i = 0; i < 0xC00; i += 4) m.set<int32_t>(G + i, 0);
    for (int i = 0; i < 0x800; i += 4) m.set<int32_t>(S + i, 0);
    m.set<int32_t>(G + 0x90, 9); m.set<int32_t>(G + 0x94, 12);
    m.set<int32_t>(G + 0x454, 0); m.set<int32_t>(G + 0x460, 4); m.set<int32_t>(G + 0x464, 4); m.set<int32_t>(G + 0x468, 4); m.set<int32_t>(G + 0x46C, -1);
    m.set<int32_t>(G + 0x47C, 16); m.set<int32_t>(G + 0x488, 27); m.set<int32_t>(G + 0x494, 14);
    m.set<int32_t>(G + 0x4A8, 12); m.set<int32_t>(G + 0x4AC, 81);
    m.set<int32_t>(0x1409153E0ull + 0x2D4, 0);
    m.set<int32_t>(S + 0x1EC, 28); m.set<int32_t>(S + 0x4C8, 21); m.set<int32_t>(S + 0x740, 120);
    for (int i = 0; i < 21; ++i) m.set<int32_t>(S + 0x3EC + i * 4, i + 5);
    for (int i = 0; i < 120; ++i) m.set<int32_t>(S + 0x4CC + i * 4, i);
    SceneControl sc(SceneConfig::fromIni(Ini::parse(
        "[scene]\nchar_change=true\ninfo=$main+0xD0DDF0\nnet=$main+0x9153E0\nvs_ctr=$main+0x1490960\n"
        "tasks=$main+0xD0EF58\nload_task_vtable=0x599250\nselect=$main+0xEC1BC0\n")));
    Permissions perm;
    perm.category = ModeCategory::Training;
    perm.overlay = perm.trainingWrites = true;
    if (!sc.openMenu(m, perm)) std::puts("キャラ変更メニューを開けません");
    sc.onKey(MenuKey::Down);
    sc.onKey(MenuKey::Down);

    DummyConfig dc;
    dc.playState = dc.playSlot = dc.recordData = AddrExpr::parse("$main+0x10");
    dc.wakeup.commands = {{"BURST", 100}};
    dc.hit.commands = {{"ACD", 50}, {"2AC", 50}};
    dc.guard.slots.clear();
    dc.guard.commands = {{"BURST", 1}};

    dc.wakeup.chance = 80;
    bool on = true;
    DummyMenu dm;
    dm.handle(MenuKey::Toggle, dc, on);
    for (int i = 0; i < 4; ++i) dm.handle(MenuKey::Down, dc, on);

    // 情報パネル（値は見本）
    UiWindow blocked;
    UiWindow p;
    p.title = "P4U2 Improvement Mod";
    p.caption = trf("{0}（{1}）", tr("トレーニング"), 9);
    auto stat = [&](const char* l, const char* v, const char* sub, UiRow::Tone t) { UiRow r; r.label = l; r.value = v; r.sub = sub; r.tone = t; p.rows.push_back(r); };
    stat(tr("フレーム差"), "+3", trf("発生 {0} / 持続 {1} / 硬直 {2}", 7, 3, 14).c_str(), UiRow::Tone::Good);
    stat(tr("ダメージ"), "3120", trf("{0} ヒット / 前回 {1} / 一撃 {2} / 最大 {3}", 8, 2450, 640, 5210).c_str(), UiRow::Tone::Accent);
    stat(tr("コンボ補正"), "76%", trf("{0} / のけぞり -{1}F", trf("× シャドウ {0}%", 90) + " " + trf("× 相手が覚醒 {0}%", "62.5") + " " + trf("× コンボレート {0}%", 60) + " / " + tr("直前のコンボの最後"), 12).c_str(), UiRow::Tone::Accent);
    UiRow msg; msg.kind = UiRow::Kind::Text; msg.label = trf("状態 {0} に保存しました", 1); msg.tone = UiRow::Tone::Accent;
    p.rows.push_back(msg);
    p.hints = {{"F1", tr("閉じる")}, {"F2", tr("判定"), true}, {"F3", tr("フレーム"), true}, {"F5", tr("ダメージ"), true, false}, {"F11", tr("ダミー"), true, false}, {"HOME", tr("キャラ変更")}, {"TAB", tr("ツール")}};

    FrameMeter fm;
    for (int i = 0; i < 150; ++i) {
        PlayerFrame a, b;
        const int k = i % 50;
        a.actionable = k < 10 || k > 36; a.hitboxActive = k >= 17 && k < 21; a.invulnerable = k >= 10 && k < 16 ? kInvAll : k >= 36 && k < 44 ? kInvThrow : 0;
        b.actionable = k < 17 || k > 33; b.hitstun = !b.actionable && i < 100; b.blockstun = !b.actionable && i >= 100;
        fm.push(a, b);
    }
    // オンラインの見本（偽のメモリで、本物の Controller を動かす）
    constexpr uint64_t OM = 0x140000000ull, OD = OM + 0x8E0E50, OR = OM + 0x8E0E40, OQ = OM + 0x9153E0, ME = 0x300000000ull, OP = 0x300001000ull;
    FakeMemory om;
    for (int i = 0; i < 0x2F00; ++i) om.set<uint8_t>(OD + i, 0);
    for (int i = 0; i < 0x80; ++i) { om.set<uint8_t>(ME + i, 0); om.set<uint8_t>(OP + i, 0); }
    om.set<int32_t>(OQ + 0x240, 0); om.set<int32_t>(OQ + 0x2D4, 1); om.set<int32_t>(OQ + 0x2DC, 0);
    om.set<uint64_t>(OR + 0x18978, ME); om.set<uint64_t>(OR + 0x189B0, ME); om.set<uint64_t>(OR + 0x189B8, OP);
    om.set<uint32_t>(ME + 0x38, 2); om.set<uint32_t>(OP + 0x38, 3); om.set<uint8_t>(OP + 0x65, 13); om.set<uint8_t>(OP + 0x66, 3); om.set<uint16_t>(OP + 0x74, 512);
    om.set<int32_t>(OM + 0x1000, 4); om.set<int32_t>(OM + 0x1513514, 48); om.set<int32_t>(OM + 0x1513518, 2);
    om.set<uint8_t>(OD + 0x20, 3); om.set<uint8_t>(OD + 0x21, 53); om.set<uint8_t>(OD + 0x22, 120); om.set<uint16_t>(OD + 0x34, 13); om.set<int16_t>(OD + 0x38, 3);
    om.set<uint32_t>(OD + 0x2C, 3);
    om.set<uint16_t>(OD + 0x140 * 4 + 0x7C, 120); om.set<uint16_t>(OD + 0x140 * 4 + 0xDC, 63); om.set<uint16_t>(OD + 0x140 * 4 + 0x174, 508);
    const Ini oi = Ini::parse("[mode]\naddress=$main+0x1000\nonline=4\nmenu=13\n[online]\ndata=$main+0x8E0E50\nsession=$main+0x8E0E40\nmatch=$main+0x9153E0\nping=$main+0x1513514\n");
    Controller oc(Settings::fromIni(oi, nullptr), GameLayout::fromIni(oi, nullptr));
    {   // 40 試合ぶんの記録
        RankState rs{11, 1, 0};
        ColorState cs{4, 55, 60};
        std::string log = matchCsvHeader() + "\n";
        int psr = 480;
        for (int i = 0; i < 40; ++i) {
            MatchRecord mr;
            mr.time = "2026-12-26 12:00:00";
            const bool win = i < 8 ? i % 2 == 0 : i < 16 || i % 3 != 0;
            mr.result = win ? MatchRecord::Result::Win : MatchRecord::Result::Lose;
            mr.me = 4; mr.opp = (i * 7 + 1) % kNetChars;
            mr.rank0 = rs; mr.rank1 = rs = rankAfter(rs, rs.rank + i % 3 - 1, win);
            mr.color0 = cs; mr.color1 = cs = colorAfter(cs, i % 4 ? cs.color : 6, win);
            mr.psr0 = psr; mr.psr1 = psr = psr + (win ? 6 : -5);
            log += matchCsvLine(mr) + "\n";
        }
        oc.online().loadLog(log);
    }
    for (int i = 0; i < 3000; ++i) {
        om.set<int32_t>(OM + 0x1513514, i < 900 ? 48 : i < 1300 ? 92 : i < 1500 ? 164 : 55 + i / 180);
        om.set<int32_t>(OM + 0x1513518, i % 90 < 8 ? 5 : i > 1300 && i < 1500 ? 8 : (i / 30) % 3);
        oc.tick(om, i / 60.0, W, H);
    }

    // 記録がまだ無く、昇格に向けて 1 勝だけ積んだところ（師範・橙）
    om.set<uint8_t>(OD + 0x20, 2); om.set<uint16_t>(OD + 0x34, 23); om.set<int16_t>(OD + 0x38, 1);
    Controller first(Settings::fromIni(oi, nullptr), GameLayout::fromIni(oi, nullptr));
    om.set<int32_t>(OM + 0x1000, 13); om.set<int32_t>(OQ + 0x2D4, 0);
    for (int i = 0; i < 120; ++i) first.tick(om, i / 60.0, W, H);

    {   // ゲームの版が違うときの知らせ
        UiRow n;
        n.kind = UiRow::Kind::Text;
        n.tone = UiRow::Tone::Warn;
        n.label = tr("ゲームの版が想定と違うので、この mod は何もしません。新しい版の mod を待ってください");
        blocked.title = "P4U2 Improvement Mod";
        blocked.rows.push_back(n);
    }
    PreviewData pd;
    if (argc > 5) {
        std::ifstream f(argv[5], std::ios::binary);
        if (!pd.load(std::string(std::istreambuf_iterator<char>(f), {}))) std::puts("プレビューのデータを読めません");
    }
    int ng = 0;
    auto shot = [&](const wchar_t* name, const std::function<void(int, int)>& draw) {
        D3DRECT sky{0, 0, W, H * 6 / 10}, floor{0, H * 6 / 10, W, H}, light{W / 2, H / 5, W * 9 / 10, H / 2};  // 明るい所と暗い所で見え方を確かめる
        dev->Clear(1, &sky, D3DCLEAR_TARGET, 0xFF6E7FA8, 1, 0);
        dev->Clear(1, &floor, D3DCLEAR_TARGET, 0xFF4B3A33, 1, 0);
        dev->Clear(1, &light, D3DCLEAR_TARGET, 0xFFE8E2C8, 1, 0);
        int w = 0, h = 0;
        if (!o.begin(&w, &h)) { std::puts("描画を始められません"); ++ng; return; }
        draw(w, h);
        o.end();
        if (!saveBmp(dev, out + L"\\" + name)) ++ng;
    };
    auto common = [&](int w, int h) { drawFrameMeter(o, fm.view(true), w, h, s); drawPanel(o, p, 10 * s, 10 * s, s, theme); };
    shot(L"pause.bmp", [&](int w, int h) {
        UiWindow q = p;
        q.hints.push_back({"F8", tr("一時停止"), true, true});
        q.hints.push_back({"F9", tr("コマ送り")});
        drawFrameMeter(o, fm.view(true), w, h, s);
        drawPanel(o, q, 10 * s, 10 * s, s, theme);
        drawPauseBar(o, {{"F8", tr("再開")}, {"F9", tr("コマ送り")}}, w, h, s, theme);
    });
    {   // フレームメーター: 1 回の技・あとから出るペルソナ・長いコンボ（2 周目）・流し続けるほう
        auto run = [](const char* p1, const char* p2, int times = 1) {
            auto one = [](char c) {
                PlayerFrame f;
                f.actionable = c == '.' || c == 'a' || c == 't';
                f.hitboxActive = c == 'A' || c == 'a'; f.bodyActive = c == 'A';
                f.common = f.actionable || c == 'G' || c == 'H';
                f.blockstun = c == 'G'; f.hitstun = c == 'H';
                f.invulnerable = c == 'i' ? kInvAll : c == 't' ? kInvThrow : 0;
                return f;
            };
            FrameMeter m;
            for (int n = 0; n < times; ++n) for (size_t i = 0; p1[i]; ++i) m.push(one(p1[i]), one(p2[i]));
            for (int i = 0; i < 60; ++i) m.push(PlayerFrame{}, PlayerFrame{});
            return m;
        };
        const auto once = run("xxxxxxxxxAAAxxxxxxxxxxxxxxxxxx......", ".........GGGGGGGGGGGGGGGGGGGGGGG....");
        const auto late = run("iiiiixxxxxxxxxxxxxxx....................aaaa............", "........................................HHHHHHHHHHHHtttt");
        const auto combo = run("xxxxxxAxAxxxxxxxxxxxx..", ".......HHHHHHHHHHHHHHHH", 8);
        const wchar_t* names[] = {L"meter_once.bmp", L"meter_late.bmp", L"meter_wrap.bmp", L"meter_flow.bmp"};
        const MeterView views[] = {once.view(true), late.view(true), combo.view(true), once.view(false)};
        for (int i = 0; i < 4; ++i) shot(names[i], [&](int w, int h) { drawFrameMeter(o, views[i], w, h, s); });
    }
    shot(L"chara.bmp", [&](int w, int h) { common(w, h); UiAnim a; a.shown = 1; drawMenu(o, sc.menuWindow(), w, h, s, theme, a, 0.1f, &pd); });
    // いろいろなキャラと色（キャラ, 色, ペルソナ色, フラグ 4 = シャドウ, メガネ, ステージ, 曲）
    static const int cases[][7] = {{4, 0, 5, 4, 2, 20, 134}, {12, 3, 3, 0, -1, 32, 46}, {18, 1, 9, 4, 7, 17, 137}, {8, 27, 0, 0, 12, 22, 121},
                                   {16, 0, 0, 0, 3, 28, 55}, {21, 6, 6, 0, 1, 34, 89}, {11, 0, 20, 4, 0, 13, 45}, {2, 10, 2, 0, 27, 14, 152}};
    for (size_t i = 0; i < std::size(cases); ++i) {
        const uint64_t at[] = {0x454, 0x460, 0x464, 0x468, 0x46C, 0x4A8, 0x4AC};
        for (int k = 0; k < 7; ++k) m.set<int32_t>(G + at[k], cases[i][k]);
        sc.closeMenu();
        sc.openMenu(m, perm);
        if (i % 2) { sc.onKey(MenuKey::Up); sc.onKey(MenuKey::Up); }
        shot((L"pick" + std::to_wstring(i) + L".bmp").c_str(), [&](int w, int h) { UiAnim a; a.shown = 1; drawMenu(o, sc.menuWindow(), w, h, s, theme, a, 0.1f, &pd); });
    }
    {   // メインメニューから直接トレーニングを始める画面
        SceneConfig qc = SceneConfig::fromIni(defaultIni());
        qc.quick = true;
        qc.last = QuickPick::parse("0,1,3,3,-1, 4,0,2,2,7, 33,68,1");
        for (int i = 0; i < 40; ++i) qc.stagesOwned.push_back(i);
        FakeMemory qm;
        for (auto [at, v] : std::initializer_list<std::pair<uint64_t, int>>{{0x8C, 0}, {0x90, 13}, {0x94, 25}, {0x98, 0xFFFF}, {0xBD0, 0}, {0xBD4, 0}, {0x4A8, 0}, {0x4AC, 0}}) qm.set<int32_t>(G + at, v);
        qm.set<int32_t>(0x1409153E0ull, 0);
        qm.set<int32_t>(0x1409153E0ull + 0x2D4, 0);
        Permissions qp;
        qp.category = ModeCategory::Menu;
        qp.sound = true;
        SceneControl q(qc);
        if (!q.openMenu(qm, qp)) { std::puts("直接始める画面が開けません"); ++ng; }
        for (const wchar_t* name : {L"quick.bmp", L"quick_side.bmp"}) {
            shot(name, [&](int w, int h) { UiAnim a; a.shown = 1; drawMenu(o, q.menuWindow(), w, h, s, theme, a, 0.1f, &pd); });
            q.onKey(MenuKey::Down);
        }
    }
    shot(L"dummy.bmp", [&](int w, int h) { common(w, h); UiAnim a; a.shown = 1; drawMenu(o, dm.window(dc, on), w, h, s, theme, a, 0.1f); });
    dm.handle(MenuKey::Up, dc, on);
    dm.handle(MenuKey::Up, dc, on);
    dm.handle(MenuKey::Up, dc, on);                  // 起き上がりの行動 1
    dm.handle(MenuKey::Enter, dc, on);
    for (uint32_t g : {0u, 2u, 0u, 4u, 6u, 0x4006u}) dm.capture(g, dc);
    shot(L"dummy_edit.bmp", [&](int w, int h) { common(w, h); UiAnim a; a.shown = 1; drawMenu(o, dm.window(dc, on), w, h, s, theme, a, 0.1f); });
    dm.capture(0, dc);
    dc.hit.commands = {{"BURST", 1}};
    for (int i = 0; i < 15; ++i) dm.handle(MenuKey::Down, dc, on);
    shot(L"dummy_burst.bmp", [&](int w, int h) { common(w, h); UiAnim a; a.shown = 1; drawMenu(o, dm.window(dc, on), w, h, s, theme, a, 0.1f); });
    {   // 個別設定の案内（文の長さの確かめ）
        UiWindow tw = oc.panelWindow();
        auto row = [&](UiRow::Kind k, const char* l, const char* v, const char* sb) { UiRow r; r.kind = k; r.label = tr(l); r.value = v ? tr(v) : ""; r.sub = sb ? tr(sb) : ""; r.tone = UiRow::Tone::Warn; tw.rows.push_back(r); };
        row(UiRow::Kind::Stat, "個別設定", "通常", "ゲーム側の設定");
        for (const char* t : {"選んだ値は、この試合では使われません。2 人ともオンにして、キャラ選択からやり直してください", "ゲームのトレーニング設定で「キャラクター個別設定」を有効にして、仕切り直してください",
                              "変えた値は、次のキャラ選択から使います", "自分のキャラの値が選ばれていません。TAB の「トレーニングの個別設定」で選べます", "相手が、まだ値を選んでいません"}) row(UiRow::Kind::Text, t, nullptr, nullptr);
        shot(L"train_hints.bmp", [&](int, int) { drawPanel(o, tw, 10 * s, 10 * s, s, theme); });
    }
    shot(L"online_battle.bmp", [&](int w, int h) { drawPanel(o, oc.panelWindow(), 10 * s, 10 * s, s, theme); drawNetGraph(o, oc.net(), w, h, s); });
    shot(L"room_mods.bmp", [&](int, int) {
        UiWindow q;
        q.title = "P4U2 Improvement Mod";
        q.caption = categoryName(ModeCategory::Unknown);
        UiRow r;
        r.label = tr("同じ mod の人"); r.value = trf("{0} / {1} 人", 3, 5); r.sub = tr("自分を除く"); r.tone = UiRow::Tone::Good;
        q.rows.push_back(r);
        for (std::string name : {std::string("Player123"), std::string("\xE7\x95\xAA\xE9\x95\xB7"), std::string(tr("（名前が分かりません）"))}) {
            UiRow t;
            t.kind = UiRow::Kind::Text; t.label = "・" + name; t.tone = UiRow::Tone::Good;
            q.rows.push_back(t);
        }
        q.hints = {{"F1", tr("閉じる")}, {"TAB", tr("ツール")}};
        drawPanel(o, q, 10 * s, 10 * s, s, theme);
    });
    shot(L"join.bmp", [&](int w, int h) {
        drawNetGraph(o, oc.net(), w, h, s);
        drawJoins(o, {{"Player123", 45, false, false, true, 0}, {"\xE7\x95\xAA\xE9\x95\xB7", -1, false, false, false, 0}, {"", 230, true, false, false, 0}}, 10, w, s, theme);
    });
    {   // ランクマッチのエントリー
        FakeMemory rm;
        for (int i = 0; i < 0x320; i += 4) rm.set<int32_t>(0x150000000ull + i, 0);
        rm.set<int32_t>(0x150000000ull, 1); rm.set<int32_t>(0x151000000ull, 0);
        for (auto [o1, v] : {std::pair<int, int>{0xFC, 2}, {0x100, 4}, {0x104, 7}, {0x108, 9}, {0x10C, 12}, {0x110, 17}}) rm.set<int32_t>(0x150000000ull + o1, v);
        RankEntry r;
        r.setPick(RankPick::parse("0, 1, 27, 0, 15, 6"));
        RankEntry::In in;
        in.on = in.loggedIn = in.menu = true;
        const RankEntry::Where at{AddrExpr::parse("0x150000000"), AddrExpr::parse("0x151000000"), {}, {}};
        for (; in.now < 2; in.now += 0.1) r.tick(rm, &rm, at, in);
        auto page = [&](const wchar_t* n) { shot(n, [&](int w, int h) { UiAnim a; a.shown = 1; drawMenu(o, r.window(), w, h, s, theme, a, 0.1f, &pd); }); };
        page(L"rank_count.bmp");
        in.menu = false; r.tick(rm, &rm, at, in);
        page(L"rank_away.bmp");
        in.menu = true; for (; in.now < 4; in.now += 0.1) r.tick(rm, &rm, at, in);
        r.onKey(MenuKey::Enter);
        in.scene = true; in.menu = in.on = false;
        for (auto [o1, v] : {std::pair<int, int>{0, 4}, {4, 0x1C}, {0xDC, 7}, {0x1C, 1}}) rm.set<int32_t>(0x150000000ull + o1, v);
        rm.set<int32_t>(0x151000000ull, 1);
        RankEntry e;
        e.setPick(RankPick::parse("0, 1, 27, 0, 15, 6"));
        e.openPage(true); e.tick(rm, &rm, at, in);
        shot(L"rank_again.bmp", [&](int w, int h) { UiAnim a; a.shown = 1; drawMenu(o, e.window(), w, h, s, theme, a, 0.1f, &pd); });
        shot(L"rank_go.bmp", [&](int w, int) { drawNotice(o, r.notice(), 0, w, s, theme); });
    }
    {   // 再戦（部屋に 2 人いる偽のメモリ）
        constexpr uint64_t R = 0x150000000ull, Q = 0x151000000ull;
        FakeMemory rm;
        for (int i = 0; i < 0x700; ++i) rm.set<uint8_t>(R + 0x18400 + i, 0);
        for (int i = 0; i < 0x100; ++i) rm.set<uint8_t>(Q + i, 0);
        rm.set<int32_t>(R + 0x18430, 1); rm.set<uint8_t>(R + 0x18468, 2); rm.set<uint64_t>(R + 0x18978, R + 0x18478);
        rm.set<uint16_t>(R + 0x18478 + 2, 2); rm.set<uint16_t>(R + 0x18518 + 2, 2); rm.set<uint64_t>(R + 0x18518 + 8, 77);
        rm.set<int32_t>(Q, 7); rm.set<int32_t>(Q + 4, 0x53);
        Rematch::Where at;
        at.room = AddrExpr::parse("0x150000000"); at.match = at.select = AddrExpr::parse("0x151000000");
        Rematch r;
        Rematch::In in;
        in.on = in.usable = true; in.scene = 0x1C; in.peerSays = in.sent = 1; in.peer = 77;
        r.tick(rm, at, in);
        auto menu = [&](const wchar_t* n) { shot(n, [&](int w, int h) { UiAnim a; a.shown = 1; drawMenu(o, r.window(), w, h, s, theme, a, 0.1f); }); };
        auto line = [&](const wchar_t* n) { shot(n, [&](int w, int) { drawNotice(o, r.notice(), 0, w, s, theme); }); };
        in.now = 1; r.tick(rm, at, in);
        menu(L"rematch_ask.bmp");
        in.peerSays = 2; r.tick(rm, at, in);
        menu(L"rematch_peer.bmp");
        r.onKey(MenuKey::Enter, 1);
        menu(L"rematch_wait.bmp");
        in.sent = 2; r.tick(rm, at, in);
        line(L"rematch_go.bmp");
        at.popup = AddrExpr::parse("0x152000000");
        for (int i = 0; i < 9; ++i) rm.set<char>(0x152000020 + i, "RSLTPOP_"[i]);
        shot(L"rematch_cover0.bmp", [&](int w, int h) { drawRematchCover(o, r.notice(), r.stage(), 1, 0, w, h, s, theme); });
        rm.set<int32_t>(0x152000230, 1); in.now += 0.1; r.tick(rm, at, in);
        line(L"rematch_save.bmp");
        rm.set<int32_t>(0x152000230, 0);
        in.usable = false; in.scene = 0x19; rm.set<int32_t>(Q + 4, 0x4F); r.tick(rm, at, in);
        line(L"rematch_room.bmp");
        in.scene = 7; r.tick(rm, at, in);
        line(L"rematch_select.bmp");
        shot(L"rematch_cover3.bmp", [&](int w, int h) { drawRematchCover(o, r.notice(), r.stage(), 1, 0, w, h, s, theme); });
    }
    shot(L"blocked.bmp", [&](int, int) { drawPanel(o, blocked, 10 * s, 10 * s, s, theme); });
    shot(L"online_first.bmp", [&](int w, int h) { drawOnlineCard(o, first.online().card(), w, h, s, theme); });
    shot(L"online_menu.bmp", [&](int w, int h) { drawOnlineCard(o, oc.online().card(), w, h, s, theme); });
    {   // ツールの画面（テストと同じ偽のメモリで、本物の Controller を動かす）
        constexpr uint64_t M = 0x140000000ull, P1 = 0x210000000ull, P2 = 0x210100000ull;
        FakeMemory t;
        for (int i = 0; i < 0x40; i += 4) { t.set<int32_t>(P1 + i, 0); t.set<int32_t>(P2 + i, 0); }
        t.set<uint32_t>(P1 + 0x20, 1); t.set<uint32_t>(P2 + 0x20, 1);
        t.set<int32_t>(M + 0x1000, 9); t.set<int32_t>(M + 0x1004, 0);
        t.set<uint64_t>(M + 0x2000, P1); t.set<uint64_t>(M + 0x2008, P2);
        t.set<int32_t>(M + 0x3000, 0); t.set<int32_t>(M + 0x4000, 0); t.set<int32_t>(M + 0x4004, 1);
        for (int i = 0; i < 5 * 0x12D4; ++i) t.set<uint8_t>(M + 0x8000 + i, 0);
        const uint16_t rec[] = {5, 5, 5, 2, 2, 2, 3, 3, 6, 6 | 0x40, 6 | 0x40, 5, 5, 5, 5, 5, 5, 5, 5, 4, 4, 5, 2 | 0x10, 2 | 0x10, 5};
        t.set<int32_t>(M + 0x8000 + 16, static_cast<int32_t>(std::size(rec)));
        for (size_t i = 0; i < std::size(rec); ++i) t.set<uint16_t>(M + 0x8000 + 20 + 2 * i, rec[i]);
        const Ini ini = Ini::parse("[mode]\naddress=$main+0x1000\ntraining=9\nmenu=13\nonline_flag=$main+0x1004\noverlay_allowed=training\ndebounce_frames=1\n"
            "[players]\np1=$main+0x2000, 0\np2=$main+0x2008, 0\npos_x=0x10:i32\npos_y=0x14:i32\nfacing=0x18:i32\nhp=0x1C:i32\nactionable=0x20:u32&1\nhitstun=0x24:i32\nblockstun=0x28:i32\n"
            "[dummy]\nplay_state=$main+0x5000\nplay_slot=$main+0x5004\nrecord_data=$main+0x8000\n"
            "[tools]\npause_flag=$main+0x3000\nstate_manager=$main+0x20000\npad_slots=$main+0x40C64\nowner_side=$main+0x404A4\nhud_flag=$main+0x3004\nbgm_live=true\n"
            "[scene]\ninfo=$main+0x40000\nselect=$main+0x50000\n[color]\ntextures=$main+0x60000\nbanks=$main+0x70000\n"
            "[online]\ndata=$main+0x90000\nsession=$main+0xA0000\nmatch=$main+0xC0000\nrank_state=$main+0xD0000\nauto_login=true\nrank_entry=true\nrank_pick=0, 1, 27, 0, 15, 6\nbgm=88\n[input]\nbuffers=0x100\ncommands=0x200\nnames=236:0xAC\n[keys]\npad_save_state=0x2001000\npad_load_state=0x2004000\n");
        t.set<int32_t>(M + 0x40C64, 0); t.set<int32_t>(M + 0x40C68, 1); t.set<int32_t>(M + 0x404A4, 0); t.set<uint32_t>(M + 0x3004, 0);
        t.set<int32_t>(M + 0x40000 + 0x4AC, 88); t.set<int32_t>(M + 0x50000 + 0x740, 2); t.set<int32_t>(M + 0x50000 + 0x4CC, 88); t.set<int32_t>(M + 0x50000 + 0x4D0, 16);
        t.set<int32_t>(M + 0x40000 + 0x454, 0); t.set<int32_t>(M + 0x40000 + 0x460, 2); t.set<int32_t>(M + 0x40000 + 0x464, 2);
        t.set<uint64_t>(M + 0x60000, M + 0x61000); t.set<int32_t>(M + 0x6000C, 4); t.set<uint64_t>(M + 0x61000 + 8, M + 0x62000);
        t.set<int32_t>(M + 0x70000 + 0x18, 256); t.set<int32_t>(M + 0x70000 + 0x824, 1);
        t.set<uint64_t>(M + 0x62000 + 8, M + 0x63000); t.set<int32_t>(M + 0x62000 + 0x14, 256); t.set<uint64_t>(M + 0x63000 + 128, M + 0x64000);
        t.set<int32_t>(M + 0x64000 + 0x14, 0); t.set<int32_t>(M + 0x64000 + 0x1048, 256); t.set<int32_t>(M + 0x64000 + 0x104C, 32);
        for (uint32_t i = 0; i < 256; ++i) for (uint64_t at : {uint64_t{0x48}, uint64_t{0x848}})
            t.set<uint32_t>(M + 0x64000 + at + 4 * i, i ? 0xFF000000u | (250 - i % 12 * 18) << 16 | (200 - i % 12 * 14) << 8 | (i / 12 * 9 & 255) : 0xFF00u);
        Controller c(Settings::fromIni(ini, nullptr), GameLayout::fromIni(ini, nullptr));
        c.setBgmUsable(true);
        const auto pals = std::filesystem::path(out) / L"palettes";
        c.setPaletteDir(pals, nullptr);
        {   // 見本のパレット
            PaletteFile f;
            f.chara = 0;
            f.creator = "Creator";
            auto& q = f.pal[0].emplace();
            for (uint32_t i = 0; i < 256; ++i) q[i] = i ? 0xFF000000u | (240 - i % 12 * 16) | (60 + i / 12 * 7) << 8 | (i % 12 * 9) << 16 : 0xFF00u;
            std::ofstream(pals / "Yu" / "Midnight Blue.p4pl", std::ios::binary) << serializePalette(f);
            c.setPaletteDir(pals, nullptr);
            c.loadColors("[files]\n0.2.body = Yu/Midnight Blue.p4pl\n");
        }
        for (int i = 0; i < 5; ++i) c.tick(t, i / 60.0, W, H, &t);
        auto page = [&](const wchar_t* name) {
            shot(name, [&](int w, int h) { common(w, h); UiAnim a; a.shown = 1; drawMenu(o, c.toolsWindow(), w, h, s, theme, a, 0.1f); });
        };
        c.onToolAction(Action::ToggleTools, t, &t);
        if (!c.toolsOpen()) { std::puts("ツールの画面を開けません"); ++ng; }
        c.onToolKey(MenuKey::Down, t, &t);
        page(L"tools.bmp");
        auto press = [&](const char* label) {
            for (int i = 0; i < 30; ++i) {
                for (auto& r : c.toolsWindow().rows) if (r.selected && r.label == label) { c.onToolKey(MenuKey::Enter, t, &t); return; }
                c.onToolKey(MenuKey::Down, t, &t);
            }
            std::printf("行がありません: %s\n", label);
            ++ng;
        };
        press(tr("入力遅延"));
        page(L"tools_delay.bmp");
        press(tr("判定"));
        for (int i = 0; i < 4; ++i) c.onToolKey(MenuKey::Down, t, &t);
        c.onToolKey(MenuKey::Right, t, &t);
        page(L"tools_hit.bmp");
        c.onToolKey(MenuKey::Backspace, t, &t);
        press(tr("カラー"));
        for (int i = 0; i < 15; ++i) c.tick(t, 1 + i / 60.0, W, H, &t);
        for (int i = 0; i < 2; ++i) c.onToolKey(MenuKey::Down, t, &t);
        for (int i = 0; i < 2; ++i) c.onToolKey(MenuKey::Right, t, &t);
        for (int i = 0; i < 2; ++i) c.onToolKey(MenuKey::Down, t, &t);
        c.onToolKey(MenuKey::K9, t, &t);
        c.onToolKey(MenuKey::K9, t, &t);
        page(L"tools_color.bmp");
        c.onToolKey(MenuKey::Backspace, t, &t);
        press(tr("編集"));
        for (int i = 0; i < 4; ++i) c.onToolKey(MenuKey::Down, t, &t);
        page(L"tools_edit.bmp");
        c.switchMenu(t);
        press(tr("ボタン"));
        page(L"tools_pad.bmp");
        c.switchMenu(t);
        press(tr("ゲームを再起動"));
        page(L"tools_restart.bmp");
        // メニューで開いたとき。キャラを選んで色を直す画面には、横に絵が出る
        Controller mc(Settings::fromIni(ini, nullptr), GameLayout::fromIni(ini, nullptr));
        mc.setBgmUsable(true);
        mc.setPaletteDir(pals, nullptr);
        mc.loadColors("[colors]\n0.0.body = all:90:0:0\n");
        mc.setPaletteSource([&](int ch, int col, bool persona, PaletteColors& q) { return pd.palette(ch, col, persona, q); });
        t.set<int32_t>(M + 0x1000, 13);
        for (int i = 0; i < 130; ++i) mc.tick(t, 10 + i / 60.0, W, H, &t);
        auto menuPage = [&](const wchar_t* name) {
            shot(name, [&](int w, int h) {
                UiAnim a;
                a.shown = 1;
                auto win = mc.toolsWindow();
                win.preview.stamp = mc.colorStamp();
                drawMenu(o, win, w, h, s, theme, a, 0.1f, &pd, [&](int ch, int col, bool persona, PaletteColors& q) { mc.tintPreview(ch, col, persona, q); });
            });
        };
        mc.onToolAction(Action::ToggleTools, t, &t);
        // 新しい版のお知らせ
        UpdateInfo up;
        up.version = "19";
        for (int i = 0; i < 40 && !mc.updateOpen(); ++i) {
            for (auto& r : mc.toolsWindow().rows) if (r.selected && r.label == tr("アップデート")) { mc.onToolKey(MenuKey::Enter, t, &t); break; }
            if (!mc.updateOpen()) mc.onToolKey(MenuKey::Down, t, &t);
        }
        auto updatePage = [&](const wchar_t* name, UpdateStage st) {
            mc.setUpdate(st, up);
            shot(name, [&](int w, int h) { UiAnim a; a.shown = 1; drawMenu(o, mc.updateWindow(), w, h, s, theme, a, 0.1f); });
        };
        updatePage(L"update_found.bmp", UpdateStage::Found);
        updatePage(L"update_checkfailed.bmp", UpdateStage::CheckFailed);
        mc.onUpdateKey(MenuKey::Backspace);
        for (int i = 0; i < 30 && mc.updateOpen(); ++i) { mc.tick(t, 13 + i / 60.0, W, H, &t); mc.onUpdateKey(MenuKey::Backspace); }
        mc.setUpdate(UpdateStage::Found, up);
        mc.onToolAction(Action::ToggleTools, t, &t);
        menuPage(L"anywhere.bmp");
        // 個別設定（練習）
        auto goTo = [&](const char* label) { for (int i = 0; i < 40; ++i) { for (auto& r : mc.toolsWindow().rows) if (r.selected && r.label == tr(label)) return; mc.onToolKey(MenuKey::Down, t, &t); } };
        goTo("トレーニングの個別設定");
        mc.onToolKey(MenuKey::Right, t, &t);
        menuPage(L"train_row.bmp");
        mc.onToolKey(MenuKey::Enter, t, &t);
        goTo("キャラクター");
        for (int i = 0; i < 3; ++i) mc.onToolKey(MenuKey::Right, t, &t);
        goTo("初期アイテム 1");
        for (int i = 0; i < 7; ++i) mc.onToolKey(MenuKey::Right, t, &t);
        menuPage(L"train_teddie.bmp");
        goTo("キャラクター");
        for (int i = 0; i < 5; ++i) mc.onToolKey(MenuKey::Right, t, &t);
        goTo("得点");
        for (int i = 0; i < 3; ++i) mc.onToolKey(MenuKey::K9, t, &t);
        menuPage(L"train.bmp");
        mc.onToolKey(MenuKey::Backspace, t, &t);
        for (int i = 0; i < 40; ++i) {
            bool at = false;
            for (auto& r : mc.toolsWindow().rows) at = at || (r.selected && r.label == tr("カラー"));
            if (at) break;
            mc.onToolKey(MenuKey::Down, t, &t);
        }
        mc.onToolKey(MenuKey::Enter, t, &t);
        for (int i = 0; i < 5; ++i) mc.onToolKey(MenuKey::Down, t, &t);
        mc.onToolKey(MenuKey::Right, t, &t);
        menuPage(L"anywhere_color.bmp");
    }
    {   // 判定の重ね表示（大きさは報告された画面に合わせた例）
        std::vector<ScreenRect> v;
        auto add = [&](float l, float t, float r, float b, BoxKind k, int p, uint8_t inv = 0) { const float q = s; v.push_back({l * q, t * q, r * q, b * q, k, p, inv}); };
        add(620, 500, 900, 600, BoxKind::Hit, 0);
        add(486, 682, 654, 948, BoxKind::Push, 0);
        add(458, 438, 655, 972, BoxKind::Hurt, 0);
        add(600, 520, 760, 640, BoxKind::Hurt, 0);
        add(1266, 682, 1436, 946, BoxKind::Push, 1, kInvThrow);
        add(1256, 383, 1443, 949, BoxKind::Hurt, 1);
        layerBoxes(v);
        shot(L"boxes.bmp", [&](int, int) { drawHitboxes(o, v, {{570 * s, 947 * s}, {1350 * s, 947 * s}}, Colors{}, s); });
        // 一部の攻撃だけの無敵の名前
        std::vector<ScreenRect> q;
        q.push_back({458 * s, 438 * s, 655 * s, 972 * s, BoxKind::Hurt, 0, kInvHead});
        q.push_back({600 * s, 520 * s, 760 * s, 640 * s, BoxKind::Hurt, 0, kInvHead});
        q.push_back({1256 * s, 383 * s, 1443 * s, 949 * s, BoxKind::Hurt, 1, kInvAll | kInvNotThrow});
        shot(L"boxes_inv.bmp", [&](int, int) { drawHitboxes(o, q, {{570 * s, 947 * s}, {1350 * s, 947 * s}}, Colors{}, s); });
    }
    {   // 16:9 でない画面の、余りの帯には何も描かないこと（帯はゲームが塗り直さないので、描くと残る）
        const GameRect g = gameRect(W, H);
        dev->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF123456, 1, 0);
        for (int i = 0; i < 5; ++i) {
            int w = 0, h = 0;
            if (!o.begin(&w, &h)) { ++ng; break; }
            if (w != g.w || h != g.h) ++ng;
            o.fill(-9999, -9999, 9999, 9999, 0x4000FF00);
            o.text("はみ出す文字 はみ出す文字", static_cast<float>(w) - 40, 100, 30, true, 0xFFFFFFFF);
            o.round(-30, -30, 60, 60, 10, 0xFFFF0000);
            o.end();
        }
        IDirect3DSurface9 *bb = nullptr, *sys = nullptr;
        D3DLOCKED_RECT lr{};
        dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb);
        D3DSURFACE_DESC de{};
        bb->GetDesc(&de);
        dev->CreateOffscreenPlainSurface(de.Width, de.Height, de.Format, D3DPOOL_SYSTEMMEM, &sys, nullptr);
        dev->GetRenderTargetData(bb, sys);
        int outside = 0, inside = 0;
        if (SUCCEEDED(sys->LockRect(&lr, nullptr, D3DLOCK_READONLY))) {
            for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                const bool same = (reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(lr.pBits) + y * lr.Pitch)[x] & 0xFFFFFF) == 0x123456;
                const bool in = x >= g.x && x < g.x + g.w && y >= g.y && y < g.y + g.h;
                if (in && same) ++inside;
                if (!in && !same) ++outside;
            }
            sys->UnlockRect();
        } else ++ng;
        std::printf("帯に描いた点 %d、絵の中で描けなかった点 %d\n", outside, inside);
        ng += outside != 0 || inside != 0;
        sys->Release();
        bb->Release();
    }
    // 描画の重さ（CPU 時間）。何も描かないときとの差も見る
    auto cost = [&](const std::function<void(int, int)>& draw) {
        FILETIME c, e, k0, u0, k1, u1;
        auto ms = [](FILETIME a, FILETIME b) {
            auto v = [](FILETIME f) { return static_cast<uint64_t>(f.dwHighDateTime) << 32 | f.dwLowDateTime; };
            return (v(b) - v(a)) / 10000.0;
        };
        GetThreadTimes(GetCurrentThread(), &c, &e, &k0, &u0);
        for (int i = 0; i < 500; ++i) {
            int w, h;
            if (!o.begin(&w, &h)) break;
            draw(w, h);
            o.end();
        }
        GetThreadTimes(GetCurrentThread(), &c, &e, &k1, &u1);
        return (ms(k0, k1) + ms(u0, u1)) / 500;
    };
    const double none = cost([](int, int) {}), usual = cost(common);
    const double full = cost([&](int w, int h) { common(w, h); UiAnim a; a.shown = 1; drawMenu(o, sc.menuWindow(), w, h, s, theme, a, 0.1f, &pd); });
    std::printf("CPU 時間 1 回: 空 %.3f / パネルとメーター %.3f / メニューも %.3f ms、失敗 %d\n", none, usual, full, ng);
    dev->Release();
    d3d->Release();
    return ng ? 1 : 0;
}
