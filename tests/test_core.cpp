// Windows に依存しない部分の単体テスト。g++ / clang / MSVC のどれでもビルドできます。
//   Linux:   g++ -std=c++17 -O1 -Wall -Wextra tests/test_core.cpp src/core/*.cpp -o test_core && ./test_core
//   Windows: build.bat test
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../src/core/perf_log.hpp"
#include "../src/core/version.hpp"
#include "../src/core/input_delay.hpp"
#include "../src/core/bgm_pack.hpp"
#include "../src/core/config.hpp"
#include "../src/core/controller.hpp"
#include "../src/core/defaults.hpp"
#include "../src/core/dummy_menu.hpp"
#include "../src/core/frame_meter.hpp"
#include "../src/core/game_layout.hpp"
#include "../src/core/hitbox.hpp"
#include "../src/core/i18n.hpp"
#include "../src/core/mode_gate.hpp"
#include "../src/core/net_meter.hpp"
#include "../src/core/preview.hpp"
#include "../src/core/preview_make.hpp"
#include "../src/core/recording.hpp"
#include "../src/core/sigscan.hpp"
#include "../src/core/state_save.hpp"
#include "fake_memory.hpp"

using namespace p4im;

static int g_fail = 0, g_pass = 0;
static std::vector<std::pair<std::string, std::function<void()>>>& registry() {
    static std::vector<std::pair<std::string, std::function<void()>>> r;
    return r;
}
struct Reg { Reg(const char* n, std::function<void()> f) { registry().push_back({n, f}); } };
#define TEST(name) static void name(); static Reg reg_##name(#name, name); static void name()
#define CHECK(cond) do { if (!(cond)) { ++g_fail; std::printf("  NG %s:%d  %s\n", __FILE__, __LINE__, #cond); } else ++g_pass; } while (0)
#define NEAR(a, b) CHECK(std::fabs((a) - (b)) < 1e-3)

// ---------------------------------------------------------------- config
TEST(parse_numbers) {
    CHECK(parseInt("0x1A") == 26);
    CHECK(parseInt("-12") == -12);
    CHECK(parseInt(" 0X10 ") == 16);
    CHECK(!parseInt("12z"));
    CHECK(!parseInt(""));
    NEAR(*parseDouble("1.5"), 1.5);
    NEAR(*parseDouble("0x10"), 16.0);
}

TEST(addr_expr) {
    auto e = AddrExpr::parse("$main+0x2000, 0x10, 0x8");
    CHECK(e.valid);
    CHECK(e.module == "$main");
    CHECK(e.base == 0x2000);
    CHECK(e.offsets.size() == 2);
    CHECK(!AddrExpr::parse("$main+zz").valid);
    CHECK(!AddrExpr::parse("").valid);
    auto abs = AddrExpr::parse("0x7FF000");
    CHECK(abs.valid && abs.module.empty() && abs.base == 0x7FF000);
    CHECK(AddrExpr::parse("P4U2.exe+0x10").module == "p4u2.exe");

    FakeMemory m;
    m.set<uint64_t>(0x140002000ull, 0x300000000ull);
    m.set<uint64_t>(0x300000010ull, 0x400000000ull);
    auto r = resolve(e, m);
    CHECK(r && *r == 0x400000008ull);
    m.set<uint64_t>(0x300000010ull, 0);  // ヌルポインタ
    CHECK(!resolve(e, m));
    CHECK(!resolve(AddrExpr::parse("nosuch.dll+0x10"), m));
    // 32bit
    FakeMemory m32;
    m32.psize = 4;
    m32.modules["$main"] = 0x400000;
    m32.set<uint32_t>(0x402000, 0x10000000);
    auto r32 = resolve(AddrExpr::parse("$main+0x2000, 0x4"), m32);
    CHECK(r32 && *r32 == 0x10000004);
}

TEST(ini_parse_and_set) {
    const char* text =
        "\xEF\xBB\xBF; comment\n[Mode]\naddress = $main+0x10 ; モード\ntraining = 1, 2,0x3\n\n[net]\nlevels=\"4:青:3080FF\"\n";
    auto ini = Ini::parse(text);
    CHECK(ini.get("mode", "address") == "$main+0x10");
    CHECK(ini.getIntList("mode", "training") == (std::vector<int64_t>{1, 2, 3}));
    CHECK(ini.get("NET", "LEVELS") == "4:青:3080FF");
    CHECK(ini.getBool("x", "y", true));
    std::string t2 = Ini::setValue(text, "mode", "address", "$main+0x20");
    CHECK(t2.find("address = $main+0x20  ; モード") != std::string::npos);
    std::string t3 = Ini::setValue(t2, "net", "sample_hz", "5");
    CHECK(Ini::parse(t3).getInt("net", "sample_hz", 0) == 5);
    std::string t4 = Ini::setValue(t3, "hitbox", "offset_x", "3");
    CHECK(Ini::parse(t4).getInt("hitbox", "offset_x", 0) == 3);
    CHECK(Ini::parse(t4).get("mode", "address") == "$main+0x20");
}

// ---------------------------------------------------------------- sigscan
TEST(sigscan) {
    CHECK(!Pattern::parse("?? ??"));
    CHECK(!Pattern::parse("4"));
    auto p = Pattern::parse("48 8B 05 ?? ?? ?? ?? 48 85 C0");
    CHECK(p.has_value());
    std::vector<uint8_t> code = {0x90, 0x90, 0x48, 0x8B, 0x05, 0x10, 0x00, 0x00, 0x00, 0x48, 0x85, 0xC0, 0xC3};
    auto hit = findPattern(code.data(), code.size(), *p);
    CHECK(hit && *hit == 2);
    CHECK(countPattern(code.data(), code.size(), *p) == 1);
    auto tgt = ripRelative(code.data(), code.size(), 2, 0x140001002ull, 3, 7);
    CHECK(tgt && *tgt == 0x140001002ull + 7 + 0x10);
}

// ---------------------------------------------------------------- gate
static GateConfig gateCfg() {
    GateConfig g;
    g.modes.training = {5};
    g.modes.replay = {6};
    g.modes.offlineVersus = {3};
    g.modes.offlineOther = {2};
    g.modes.online = {8, 9};
    g.modes.menu = {0};
    g.debounceFrames = 3;
    return g;
}

static Permissions run(Gate& g, GateInputs in, int frames) {
    Permissions p;
    for (int i = 0; i < frames; ++i) p = g.update(in);
    return p;
}

TEST(gate_unknown_and_unreadable_mode_block) {
    Gate g(gateCfg());
    GateInputs in;
    auto p = run(g, in, 100);  // モードが読めない
    CHECK(!p.overlay && !p.trainingWrites && p.netMeter);
    in.modeRaw = 77;           // 一覧に無い値
    p = run(g, in, 100);
    CHECK(!p.overlay);
    CHECK(p.category == ModeCategory::Unknown);
}

TEST(gate_training_needs_debounce) {
    Gate g(gateCfg());
    GateInputs in;
    in.modeRaw = 5;
    auto p = run(g, in, 2);
    CHECK(!p.overlay);
    p = run(g, in, 1);
    CHECK(p.overlay && p.trainingWrites);
}

TEST(gate_replay_and_versus) {
    Gate g(gateCfg());
    GateInputs in;
    in.modeRaw = 6;
    auto p = run(g, in, 5);
    CHECK(p.overlay && !p.trainingWrites);
    in.modeRaw = 3;
    p = run(g, in, 1);
    CHECK(!p.overlay);  // モードが変わったら数え直し
    p = run(g, in, 5);
    CHECK(p.overlay && !p.trainingWrites);
    in.modeRaw = 2;     // オフライン（その他）は既定では表示しない
    p = run(g, in, 10);
    CHECK(!p.overlay);
}

TEST(gate_online_evidence_blocks) {
    Gate g(gateCfg());
    GateInputs in;
    in.modeRaw = 8;
    auto p = run(g, in, 50);
    CHECK(!p.overlay && p.netMeter && p.category == ModeCategory::Online);

    Gate g2(gateCfg());
    in.modeRaw = 5;
    in.onlineFlagConfigured = true;
    in.onlineFlag = 1;  // トレーニングの値でもオンラインの印があれば止める
    p = run(g2, in, 50);
    CHECK(!p.overlay && !p.trainingWrites);
    in.onlineFlag.reset();  // 設定したのに読めない
    p = run(g2, in, 50);
    CHECK(!p.overlay);
    in.onlineFlag = 0;
    p = run(g2, in, 50);
    CHECK(p.overlay);
    CHECK(g2.onlineSeenThisSession());

    Gate g3(gateCfg());
    GateInputs in3;
    in3.modeRaw = 5;
    in3.netValueLooksActive = true;
    p = run(g3, in3, 50);
    CHECK(!p.overlay);
    // 一瞬オンラインの印が出たら、また数え直し
    Gate g4(gateCfg());
    GateInputs ok;
    ok.modeRaw = 5;
    run(g4, ok, 10);
    GateInputs bad = ok;
    bad.netValueLooksActive = true;
    g4.update(bad);
    p = g4.update(ok);
    CHECK(!p.overlay);
}

TEST(gate_duplicate_values_and_allowed_list) {
    GateConfig c = gateCfg();
    c.modes.training.push_back(8);  // オンラインの値をトレーニングにも入れてしまった
    CHECK(c.modes.classify(8) == ModeCategory::Online);
    CHECK(c.modes.conflicts() == std::vector<int64_t>{8});
    c.modes.replay.push_back(3);    // 対戦とリプレイの二重登録は不明
    CHECK(c.modes.classify(3) == ModeCategory::Unknown);

    std::string err;
    CHECK(parseOverlayAllowed("training,online", &err).empty() && !err.empty());
    err.clear();
    CHECK(parseOverlayAllowed("unknown", &err).empty() && !err.empty());
    err.clear();
    auto ok = parseOverlayAllowed("training, replay", &err);
    CHECK(err.empty() && ok.size() == 2);

    GateConfig c2 = gateCfg();
    c2.overlayAllowed = {ModeCategory::Online, ModeCategory::Training};  // 直接入れても取り除かれる
    Gate g(c2);
    GateInputs in;
    in.modeRaw = 8;
    CHECK(!run(g, in, 50).overlay);
}

// ---------------------------------------------------------------- net
TEST(net_stats) {
    NetMeter m(10);
    double t = 0;
    auto add = [&](std::optional<double> ping, std::optional<double> rb, std::optional<double> peak) { m.add(NetSample{t, ping, rb, peak}); t += 0.5; };
    add(30, 1, 2); add(60, 2, 5); add(std::nullopt, 0, 0);
    auto st = m.matchStats();
    CHECK(st.samples == 3);
    NEAR(*st.pingAvg, 45); NEAR(*st.pingMin, 30); NEAR(*st.pingMax, 60);
    NEAR(*st.rollbackAvg, 1); NEAR(*st.rollbackMax, 5);
    for (int i = 0; i < 100; ++i) add(30, 0, 0);  // 履歴は 10 秒ぶんだけ
    CHECK(m.history().back().t - m.history().front().t <= 10.0);
    m.startMatch();
    CHECK(m.matchStats().samples == 0 && !m.matchStats().pingAvg && !m.history().empty());
}

// ---------------------------------------------------------------- 段位・カラー
TEST(online_rank_rules) {
    // 1級まで: 昇格だけ。相手の段位は問わない。負けると連勝が切れる
    auto s = rankAfter({2, 0, 0}, 20, true);
    CHECK(s.rank == 2 && s.ups == 1 && winsToPromote(s) == 1 && lossesToDemote(s) == -1);
    CHECK(rankAfter(s, 0, false).ups == 0 && rankAfter(s, 0, false).rank == 2);
    CHECK(rankAfter(s, 0, true).rank == 3 && rankAfter(s, 0, true).ups == 0);
    // 初段: 勝ちは段位が 2 つ以内の相手だけ。負けても下がらない
    CHECK(rankAfter({10, 1, 0}, 13, true).ups == 1 && rankAfter({10, 1, 0}, 12, true).ups == 2);
    CHECK(rankAfter({10, 1, 0}, 12, false).ups == 0 && rankAfter({10, 1, 0}, 12, false).downs == 0);
    // 2段〜12段: 3 連敗などで降格。離れた相手との試合は何も動かない
    CHECK(rankAfter({12, 0, 2}, 13, false).rank == 11 && rankAfter({12, 0, 1}, 13, false).downs == 2);
    const auto far = rankAfter({12, 2, 1}, 20, true);
    CHECK(far.rank == 12 && far.ups == 2 && far.downs == 1);
    CHECK(rankAfter({12, 2, 1}, 12, true).rank == 13);
    // 師範代から上: 勝ちは同じか上の相手だけ。負けは 2 つ下の相手まで。1 つ下に勝つと連敗だけ消える
    CHECK(rankAfter({22, 1, 2}, 21, true).ups == 1 && rankAfter({22, 1, 2}, 21, true).downs == 0);
    CHECK(rankAfter({22, 1, 0}, 22, true).ups == 2 && rankAfter({22, 1, 0}, 19, false).downs == 0 && rankAfter({22, 1, 0}, 20, false).downs == 1);
    CHECK(rankAfter({25, 0, 2}, 22, false).downs == 2 && rankAfter({25, 0, 2}, 23, false).rank == 24 && rankAfter({25, 0, 1}, 25, true).rank == 25);
    CHECK(winsToPromote({25, 0, 0}) == -1 && rankAfter({5, 0, 0}, 26, true).ups == 1);
    CHECK(rankScore({12, 0, 0}) == 12 && rankScore({12, 1, 0}) > 12 && rankScore({12, 0, 1}) < 12);
    // カラー
    auto c = colorAfter({4, 59, 40}, 4, true);
    CHECK(c.color == 3 && c.point == 50 && c.games == 41);
    CHECK(colorScore({4, 60, 0}) == colorScore({3, 50, 0}) && colorScore({4, 40, 0}) == colorScore({5, 50, 0}));
    c = colorAfter({4, 41, 40}, 4, false);
    CHECK(c.color == 5 && c.point == 50);
    c = colorAfter({4, 55, 255}, 3, true);
    CHECK(c.point == 55 && c.games == 255);
    CHECK(colorAfter({1, 60, 99}, 1, true).point == 60 && colorAfter({7, 40, 99}, 7, false).color == 7);
    CHECK(netCharName(4) == "巽 完二" && netCharName(22) == "鳴上 悠（シャドウ）" && netCharName(36) == "天田 乾＆コロマル（シャドウ）" && netCharName(37) == "？");
}

TEST(online_csv_roundtrip) {
    MatchRecord m;
    m.time = "2026-12-26 12:34:56";
    m.result = MatchRecord::Result::Lose;
    m.me = 4; m.opp = 23;
    m.rank0 = {12, 2, 0}; m.rank1 = {12, 0, 1};
    m.color0 = {3, 51, 80}; m.color1 = {3, 50, 81};
    m.psr0 = 500; m.psr1 = 492;
    m.oppRank = 11; m.oppColor = 3; m.oppPsr = 480;
    m.ping = 48; m.rollback = 1.5;
    const auto line = matchCsvLine(m);
    CHECK(splitList(line).size() == splitList(matchCsvHeader()).size());
    auto r = parseMatchCsv(line + "\r");
    CHECK(r.has_value());
    if (r) CHECK(matchCsvLine(*r) == line);
    m.oppRank = m.oppColor = m.oppPsr = m.opp = -1; m.ping = m.rollback = -1;
    r = parseMatchCsv(matchCsvLine(m));
    CHECK(r && r->oppRank == -1 && r->oppPsr == -1 && r->opp == -1 && r->ping < 0 && r->me == 4);
    CHECK(!parseMatchCsv(matchCsvHeader()) && !parseMatchCsv("") && !parseMatchCsv("a,b,c"));
}


// ---------------------------------------------------------------- hitbox
TEST(hitbox_projection) {
    Projection pr;
    pr.pixelsPerUnit = 1;
    pr.baseWidth = 1000;
    pr.groundY = 0.5;
    Camera cam{0, 0, 1};
    CharSnapshot c;
    c.valid = true;
    c.posX = 100;
    c.posY = 0;
    c.facingRight = true;
    c.boxes.push_back(Box{BoxKind::Hurt, -10, 0, 20, 50});  // 足元から上へ 50
    c.boxes.push_back(Box{BoxKind::Hit, 20, 10, 30, 10});
    auto r = projectBoxes(c, 0, cam, pr, 1000, 600);
    CHECK(r.size() == 2);
    NEAR(r[0].left, 590); NEAR(r[0].right, 610);
    NEAR(r[0].top, 250);  NEAR(r[0].bottom, 300);
    NEAR(r[1].left, 620); NEAR(r[1].right, 650);
    // 左向き：攻撃判定は左に出る
    c.facingRight = false;
    r = projectBoxes(c, 0, cam, pr, 1000, 600);
    NEAR(r[1].left, 550); NEAR(r[1].right, 580);
    // ズーム 2 倍・解像度 2 倍
    c.facingRight = true;
    cam.zoom = 2;
    r = projectBoxes(c, 0, cam, pr, 2000, 1200);
    NEAR(r[0].left, 1000 + (90) * 4); NEAR(r[0].right, 1000 + 110 * 4);
    NEAR(r[0].top, 600 - 50 * 4);
    // 判定の y が下向きの場合
    pr.boxYDown = true;
    cam.zoom = 1;
    CharSnapshot d;
    d.valid = true;
    d.boxes.push_back(Box{BoxKind::Hurt, 0, -50, 10, 50});  // y=-50（上）から下へ 50
    r = projectBoxes(d, 1, cam, pr, 1000, 600);
    NEAR(r[0].top, 250); NEAR(r[0].bottom, 300);
    // 壊れた値は捨てる
    d.boxes = {Box{BoxKind::Hurt, NAN, 0, 10, 10}, Box{BoxKind::Hurt, 0, 0, 0, 10}};
    CHECK(projectBoxes(d, 1, cam, pr, 1000, 600).empty());
    // 画面外
    std::vector<ScreenRect> rs = {{-50, 10, -10, 20, BoxKind::Hurt, 0}, {990, 10, 1100, 20, BoxKind::Hurt, 0}};
    auto cl = clipToScreen(rs, 1000, 600);
    CHECK(cl.size() == 1);
    NEAR(cl[0].right, 1000);
}

// ---------------------------------------------------------------- frame meter
TEST(frame_meter_block_advantage) {
    FrameMeter fm(200);
    // P1: 発生前 4F（0-3）→ 持続 3F（4-6）→ 硬直 10F（7-16）→ 17 から動ける
    // P2: 4-19 ガード硬直 → 20 から動ける
    for (int f = 0; f < 30; ++f) {
        PlayerFrame a, b;
        if (f <= 3) a.actionable = false;
        else if (f <= 6) { a.actionable = false; a.hitboxActive = true; }
        else if (f <= 16) a.actionable = false;
        if (f >= 4 && f <= 19) { b.actionable = false; b.blockstun = true; }
        fm.push(a, b);
    }
    auto mv = fm.lastMove(0);
    CHECK(mv.has_value());
    CHECK(mv->startup == 5);
    CHECK(mv->active == 3);
    CHECK(mv->recovery == 10);
    CHECK(fm.advantage() == 3);
    const auto& row = fm.row(0);
    CHECK(row.size() == 30);
    CHECK(row[0] == FrameKind::Startup && row[4] == FrameKind::Active && row[7] == FrameKind::Recovery &&
          row[17] == FrameKind::Idle);
    CHECK(fm.row(1)[4] == FrameKind::Blockstun && fm.row(1)[20] == FrameKind::Idle);
}

TEST(frame_meter_late_persona_attack) {
    // 本人が先に動けるようになってから出るペルソナの攻撃は、元の技の続き。
    // x 動けない / . 動ける / A 本人の判定 / P ペルソナの判定（動けない） / a ペルソナの判定（動ける） / j ジャンプ中 / J ジャンプ中にペルソナの判定 / G ガード硬直
    auto run = [](const char* s) {
        FrameMeter m(400);
        for (; *s; ++s) {
            PlayerFrame f;
            const char c = *s;
            f.actionable = c == '.' || c == 'a';
            f.hitboxActive = c == 'A' || c == 'P' || c == 'a' || c == 'J';
            f.bodyActive = c == 'A';
            f.common = f.actionable || c == 'j' || c == 'J' || c == 'G';
            f.blockstun = c == 'G';
            m.push(f, PlayerFrame{});
        }
        return m;
    };
    auto is = [](const FrameMeter& m, int s, int a, int r) { const auto v = m.lastMove(0); return v && v->startup == s && v->active == a && v->recovery == r; };
    CHECK(is(run("xxxxx....aaa...."), 10, 3, 0));       // 動けるようになった 4F 後に攻撃
    CHECK(run("xxxxx....aaa..").row(0)[2] == FrameKind::Startup && run("xxxxx....aaa..").row(0)[6] == FrameKind::Idle && run("xxxxx....aaa..").row(0)[9] == FrameKind::Active);
    CHECK(is(run("xxxxx..jjJJJjj.."), 10, 3, 0));       // ジャンプしている間に攻撃
    CHECK(is(run("xxxPPxxx...aaa.."), 4, 5, 3));        // 2 段目があとから出る（硬直は 1 段目のまま）
    CHECK(is(run("xxxPPaa....a...."), 4, 5, 0));        // 出ている途中で動けるようになった
    CHECK(is(run("xxxxx...xxAAxxx."), 3, 2, 3));        // 次の技を出したら、そちらを数える
    CHECK(is(run("xxxxx..jjxxAAxxx."), 3, 2, 3));       // ジャンプから出した技は、技になった所から数える
    CHECK(!run("....aaa....").lastMove(0));             // どの技のものか分からない飛び道具では、発生を出さない
    CHECK(!run("xxxxx..GGGG...aaa..").lastMove(0));     // ガードさせられたら続きとはみなさない
    CHECK(!run((std::string("xxxxx") + std::string(301, '.') + "aaa..").c_str()).lastMove(0));
    CHECK(run("xxxxx.....").row(0)[1] == FrameKind::Busy);
}

TEST(frame_meter_stops_and_counts) {
    // . 動ける / x 動けない / A 本人の判定 / a 動けるがペルソナの判定 / G ガード硬直
    auto feed = [](FrameMeter& m, const std::string& p1, const std::string& p2 = "") {
        auto one = [](char c) {
            PlayerFrame f;
            f.actionable = c == '.' || c == 'a';
            f.hitboxActive = c == 'A' || c == 'a';
            f.bodyActive = c == 'A';
            f.common = f.actionable || c == 'G';
            f.blockstun = c == 'G';
            return f;
        };
        for (size_t i = 0; i < p1.size(); ++i) m.push(one(p1[i]), one(i < p2.size() ? p2[i] : '.'));
    };
    auto idle = [](int n) { return std::string(static_cast<size_t>(n), '.'); };
    // 並び（1 文字 = 1 マス。小文字 = 前の周）と、数字の一覧
    auto show = [](const MeterView& v, int p = 0) {
        std::string s;
        for (auto& c : v.cells[p]) {
            const char k = ".SARBHG"[static_cast<int>(c.kind)];
            s += !c.used ? ' ' : c.old ? static_cast<char>(k == '.' ? ',' : k + 32) : k;
        }
        while (!s.empty() && s.back() == ' ') s.pop_back();
        for (int i = 0; i < MeterView::kCells; ++i) if (v.cells[p][i].count) s += " " + std::to_string(i) + ":" + std::to_string(v.cells[p][i].count);
        return s;
    };
    FrameMeter m;
    CHECK(!m.view(true).ready);
    feed(m, idle(30));
    CHECK(m.view(true).ready && m.view(true).fixed && show(m.view(true)).empty());
    feed(m, "xxxxAAxxx", "....GGGGGGG");
    const std::string first = "SSSSAARRR 3:5 5:2 8:3";       // 発生は、攻撃が出るフレームを含む
    CHECK(show(m.view(true)) == first && show(m.view(true), 1) == "....GGGGG 8:5");
    feed(m, "..", "GG");
    CHECK(show(m.view(true)) == "SSSSAARRR.. 3:5 5:2 8:3" && show(m.view(true), 1) == "....GGGGGGG 10:7");
    feed(m, idle(1000));                                     // 何もしなければ、ずっと残る
    CHECK(show(m.view(true)) == "SSSSAARRR.. 3:5 5:2 8:3" && show(m.view(true), 1) == "....GGGGGGG 10:7");
    feed(m, "xx");                                           // 次の動きで、左端から描き直す
    CHECK(show(m.view(true)) == "SS 1:2");
    feed(m, "...xAx");                                       // すぐ次の動きなら続き（攻撃の出ない動きは後で直る）
    CHECK(show(m.view(true)) == "BB...SAR 1:2 5:2 6:1 7:1");
    feed(m, idle(20)); feed(m, "x"); CHECK(m.view(true).cells[0][28].used);
    feed(m, idle(21)); feed(m, "x"); CHECK(show(m.view(true)) == "S 0:1");
    // あとから出るペルソナの攻撃は、間が空いても同じ棒に並べる
    m.clear(); feed(m, "xxxxx" + idle(50));
    CHECK(show(m.view(true)) == "BBBBB 4:5");
    feed(m, "aaa" + idle(40));
    CHECK(show(m.view(true)) == "SSSSS" + idle(50) + "AAA 4:5 57:3");
    // 右端まで行ったら左端から。前の周のマスは残し、始まりの数え方は周をまたいでも変わらない
    m.clear(); feed(m, std::string(118, 'x') + "AAAAxx");
    auto v = m.view(true);
    CHECK(show(v).substr(0, 6) == "AARRss" && show(v).size() > 120 && show(v)[119] == 'a' && v.cells[0][1].count == 4 && v.cells[0][3].count == 2 && v.cells[0][117].count == 119 && v.cells[0][117].old);
    feed(m, std::string(600, 'x'));                          // とても長い動き: 始まりを捨てたら数字を出さない
    v = m.view(true);
    int numbers = 0;
    for (auto& c : v.cells[0]) numbers += c.count != 0;
    CHECK(numbers == 0 && v.cells[0][0].used);
    // 流し続けるほう: 右端が今
    m.clear(); feed(m, "xxAAx...");
    v = m.view(false);
    CHECK(!v.fixed && !v.cells[0][111].used && v.cells[0][112].kind == FrameKind::Startup && v.cells[0][113].count == 3 && v.cells[0][115].count == 2 && v.cells[0][116].count == 1 && v.cells[0][119].kind == FrameKind::Idle);
    feed(m, idle(500));
    v = m.view(false);
    CHECK(v.cells[0][0].used && v.cells[0][0].kind == FrameKind::Idle);
    // 容量が小さくても壊れない
    FrameMeter tiny(10);
    feed(tiny, "xxAAx" + idle(15) + "xx" + std::string(40, 'x') + idle(30) + "x");
    CHECK(tiny.view(true).ready && tiny.view(false).ready);
}

TEST(perf_log_line) {
    PerfLog p;
    PerfInfo i;
    i.clock = "2026-12-27 12:34:56"; i.scene = "X"; i.delay = 2; i.net.pingAvg = 40; i.net.pingMax = 55; i.net.rollbackAvg = 1.25; i.net.rollbackMax = 4;
    double t = 0;
    for (int f = 0; f < 720; ++f) { p.tick(true, t, f == 100 ? 0.002 : 0.0001, i); t += f % 100 == 50 ? 0.050 : 1 / 60.0; }
    CHECK(p.take().empty());
    t += 30;                     // 窓の切り替えなどの長い空きは数えない
    p.tick(true, t, 0.0001, i);
    p.tick(false, t + 1, 0, i);
    const auto line = p.take();
    CHECK(line == "2026-12-27 12:34:56," P4IM_VERSION ",X,12,58.9,7,50.0,0.10,2.00,40,55,1.2,4,2" || line == "2026-12-27 12:34:56," P4IM_VERSION ",X,12,58.9,7,50.0,0.10,2.00,40,55,1.3,4,2");
    CHECK((splitList(line).size() == splitList(perfCsvHeader()).size()));
    CHECK(p.take().empty());
    const auto slow = p.takeSlow();
    CHECK(slow.size() == 7 && p.takeSlow().empty());
    for (auto& l : slow) CHECK((splitList(l).size() == splitList(perfSlowHeader()).size()));
    // 遅れたコマの内訳: 前の tick の mod と表示、残りがゲーム
    PerfLog q; double u = 0;
    for (int f = 0; f < 700; ++f) {
        const bool hit = f == 300;
        q.tick(true, u, hit ? 0.100 : 0.001, i, hit ? StageClock::Item{"曲", 0.090} : StageClock::Item{"描画", 0.001});
        q.presented(hit ? 0.005 : 0.010);
        u += hit ? 0.120 : 1 / 60.0;
    }
    q.tick(false, u, 0, i);
    const auto one = q.takeSlow();
    CHECK(one.size() == 1);
    if (one.size() == 1) CHECK(one[0] == "2026-12-27 12:34:56," P4IM_VERSION ",X,5.1,120.0,15.0,5.0,100.0," + std::string(tr("曲")) + ",90.0");
    StageClock sc;
    sc.start(); CHECK(!sc.longest().name);
    for (int k = 0; k < 40; ++k) { const std::string n = "s" + std::to_string(k); static std::vector<std::string> keep(40); keep[k] = n; sc.mark(keep[k].c_str()); }  // 数が多すぎても壊れない
    CHECK(sc.longest().name && sc.longest().sec >= 0);
    sc.split("s0", "x", 1);                       // 空きが無ければ何もしない
    CHECK(std::string(sc.longest().name) != "x");
    sc.start(); sc.mark("a"); sc.split("無い", "x", 1); sc.split("a", "x", 1e9);  // 元の時間より多くは分けない
    CHECK(sc.longest().sec < 1);
    for (int f = 0; f < 300; ++f) p.tick(true, t += 1 / 60.0, 0, PerfInfo{});  // 10 秒より短い対戦は残さない
    p.tick(false, t, 0, PerfInfo{});
    CHECK(p.take().empty());
}

TEST(frame_meter_minus_and_busy) {
    FrameMeter fm(50);
    // P1 の技: 発生 3、持続 2、硬直 20。P2 は 8F だけガード硬直 → P1 が -?
    for (int f = 0; f < 40; ++f) {
        PlayerFrame a, b;
        if (f <= 1) a.actionable = false;
        else if (f <= 3) { a.actionable = false; a.hitboxActive = true; }
        else if (f <= 23) a.actionable = false;
        if (f >= 2 && f <= 9) { b.actionable = false; b.blockstun = true; }
        fm.push(a, b);
    }
    CHECK(fm.advantage() == 10 - 24);  // P2 は 10、P1 は 24 から動ける
    // 攻撃判定の出ない行動（ダッシュなど）は Busy
    FrameMeter fm2(50);
    for (int f = 0; f < 10; ++f) {
        PlayerFrame a, b;
        a.actionable = f >= 5;
        fm2.push(a, b);
    }
    CHECK(fm2.row(0)[0] == FrameKind::Busy && fm2.row(0)[4] == FrameKind::Busy);
    CHECK(!fm2.lastMove(0).has_value());
    // 容量を超えたら古いものから消える
    for (int i = 0; i < 100; ++i) fm2.push(PlayerFrame{}, PlayerFrame{});
    CHECK(fm2.row(0).size() == 50);
}

namespace {
// 1 文字 1 フレーム。攻撃側: . 動ける / x 動けない / A 本人の判定 / a 判定が出ていて動ける（ペルソナ・飛び道具）
//                   防御側: . 動ける / x 動けない / G ガード硬直 / H のけぞり / h のけぞり（このフレームで体力が減った）/ A 反撃の判定
std::optional<int> advOf(const std::string& atk, const std::string& def, bool swap = false) {
    FrameMeter fm(400);
    int64_t hp = 10000;
    for (size_t i = 0; i < atk.size(); ++i) {
        PlayerFrame a, b;
        a.actionable = atk[i] == '.' || atk[i] == 'a';
        a.hitboxActive = atk[i] == 'A' || atk[i] == 'a';
        const char d = i < def.size() ? def[i] : '.';
        b.actionable = d == '.';
        b.blockstun = d == 'G';
        b.hitstun = d == 'H' || d == 'h';
        b.hitboxActive = d == 'A';
        if (d == 'h') hp -= 500;
        a.hp = 10000;
        b.hp = hp;
        swap ? fm.push(b, a) : fm.push(a, b);
    }
    return fm.advantage();
}
std::string rep(char c, int n) { return std::string(static_cast<size_t>(n), c); }
}  // namespace

TEST(frame_meter_advantage_cases) {
    // 数百になっていた形: 当てたあと一度動けてから、攻撃をつないでいく。最後の攻撃からの差だけを出す
    std::string atk, def;
    for (int i = 0; i < 12; ++i) { atk += "xxxAAxxxxx....."; def += "...hHHHHHHHHHHH"; if (i) for (int k = 0; k < 3; ++k) def[def.size() - 15 + static_cast<size_t>(k)] = 'H'; }
    atk += rep('.', 40); def += "HHHHH";
    CHECK(advOf(atk, def) == 10);                     // 最後の攻撃: 10 で動けて、相手は 20 で動ける
    CHECK(advOf(atk, def, true) == -10);              // 2P 側が攻めたときは符号が逆
    for (auto& c : def) if (c == 'h') c = 'H';
    CHECK(advOf(atk, def) == 10);                     // 体力が減らなくても（ガードなど）、次の判定が出たことで分かる
    // ペルソナの判定が残っていても、本人が動けるようになったところから数える
    CHECK(advOf("xxxxAAAxxaaaaaa" + rep('.', 20), "...." + rep('G', 16)) == 20 - 9);
    // 本人が動けるようになったあとで、ペルソナ・飛び道具が当たる: 当たったときから数える
    CHECK(advOf("xxxxx.......aaa" + rep('.', 30), rep('.', 12) + rep('G', 15)) == 15);
    // 連係の 2 段目が、本人が動けるあとで当たる
    CHECK(advOf("xxAAxxxx......aaa" + rep('.', 40), "..GGGGGGGGGGGG" + rep('G', 15)) == 15);
    CHECK(advOf("xxAAxxxx..aaaaaaa" + rep('.', 40), "..HHHHHHHHHHHHhHHHHHHHHH") == 10);  // 飛んでいた弾が 14 で当たる
    // ダウンを奪ったあとに動き回っても、最初に動けたところからの差のまま（起き上がりまで）
    CHECK(advOf("xxAAxxxx...xxxxxxxx....xxxxxx....." + rep('.', 20), "..HHHHHH" + rep('x', 32)) == 40 - 8);
    CHECK(advOf("xxAAxxxx...xxAAxxxx" + rep('.', 40), "..HHHHHH" + rep('x', 32)) == 40 - 8);  // ダウン中の空振り
    // ガードのあと、すぐに反撃した
    CHECK(advOf("xxAAxxxxxxxxxxxxxx" + rep('.', 40), "..GGGGGGGGxxxxxAAxxxxxxxxxxxxxxxxxxx") == 10 - 18);
    CHECK(advOf("xxAAxxxx" + rep('.', 40), "..GGGGGGGGxxxxx") == 15 - 8);  // 攻撃でない行動は、動けたところまで待つ
    // ふつうの打ち合い・何も当たっていないとき
    CHECK(advOf("xxAAxxxxxx" + rep('.', 10), "..GGGGG") == 7 - 10);
    CHECK(!advOf("xxAAxxxxxx" + rep('.', 10), "").has_value());
    // 途中で当て返されたら、その打ち合いの差になる
    {
        FrameMeter fm(100);
        const std::string p1 = "xxAAxxxxxxHHHHHHHHHHHH........", p2 = "..GGGGxxxxAAxxxxxx............";
        for (size_t i = 0; i < p1.size(); ++i) {
            PlayerFrame q[2];
            for (int p = 0; p < 2; ++p) { const char c = (p ? p2 : p1)[i]; q[p].actionable = c == '.'; q[p].hitstun = c == 'H'; q[p].blockstun = c == 'G'; q[p].hitboxActive = c == 'A'; }
            fm.push(q[0], q[1]);
        }
        CHECK(fm.advantage() == 18 - 22);
    }
}

TEST(damage_tracker) {
    DamageTracker d;
    d.push(10000, true);
    d.push(9000, false);
    d.push(9000, false);
    d.push(8500, false);
    CHECK(d.comboDamage() == 1500 && d.hitsInCombo() == 2 && d.lastHitDamage() == 500);
    d.push(8500, true);  // 動けるようになった＝コンボ終わり
    CHECK(d.lastComboDamage() == 1500 && d.bestComboDamage() == 1500);
    d.push(8000, false);
    d.push(10000, false);  // 体力回復（トレーニング）
    CHECK(d.lastComboDamage() == 500 && d.bestComboDamage() == 1500);
    d.push(std::nullopt, false);  // 読めないフレームは無視
    d.push(9900, false);
    CHECK(d.comboDamage() == 100);
}

// ---------------------------------------------------------------- 結合（偽のゲーム）
struct FakeGame {
    FakeMemory m;
    static constexpr uint64_t MAIN = 0x140000000ull;
    static constexpr uint64_t P1 = 0x200000000ull, P2 = 0x200001000ull;
    static constexpr uint64_t BOXES = 0x210000000ull;  // ここから判定の配列
    static constexpr uint64_t DATA = MAIN + 0x100000, ROOM = MAIN + 0x110000, MATCH = MAIN + 0x130000, PENDING = MAIN + 0x140000;  // オンラインの戦績など
    std::string ini = R"(
[mode]
address = $main+0x1000
training = 5
replay = 6
offline_versus = 3
online = 8, 9
menu = 0
online_flag = $main+0x1004
debounce_frames = 2
[net]
sample_hz = 60
[online]
data = $main+0x100000
session = $main+0x110000
match = $main+0x130000
train_setting = $main+0x135000
ping = $main+0x1008
pending = $main+0x140000
[players]
p1 = $main+0x2000, 0
p2 = $main+0x2008, 0
pos_x = 0x10:i32
pos_y = 0x14:i32
facing = 0x18:i32
facing_right_value = 0
hp = 0x1C:i32
actionable = 0x20:u32&0x1
hitstun = 0x24:i32==1
blockstun = 0x24:i32==2
[boxes]
hurt_ptr = 0x40:u64
hurt_count = 0x48:i32
hit_ptr = 0x50:u64
hit_count = 0x58:i32
stride = 0x10
x = 0x0:f32
y = 0x4:f32
w = 0x8:f32
h = 0xC:f32
[camera]
x = $main+0x3000
x_type = f32
y = $main+0x3004
y_type = f32
zoom = $main+0x3008
zoom_type = f32
[hitbox]
pixels_per_unit = 1
base_width = 1920
ground_y = 0.8
[training]
)";
    FakeGame() {
        m.set<int32_t>(MAIN + 0x1000, 5);
        m.set<int32_t>(MAIN + 0x1004, 0);
        m.set<int32_t>(MAIN + 0x1008, -1);  // ping（-1 = 測っていない）
        m.set<int32_t>(MAIN + 0x100C, 0);   // ロールバック
        for (int i = 0; i < 0x2F00; ++i) m.set<uint8_t>(DATA + i, 0);
        m.set<int32_t>(MATCH + 0x240, 0);
        m.set<int32_t>(MATCH + 0x2D4, 0);
        m.set<int32_t>(MATCH + 0x2DC, 0);
        m.set<uint64_t>(MAIN + 0x2000, P1);
        m.set<uint64_t>(MAIN + 0x2008, P2);
        m.set<float>(MAIN + 0x3000, 0.f);
        m.set<float>(MAIN + 0x3004, 0.f);
        m.set<float>(MAIN + 0x3008, 1.f);
        setChar(P1, -200, 0, 0, 11000);
        setChar(P2, 200, 0, 1, 11000);
    }
    void setChar(uint64_t base, int x, int y, int facing, int hp) {
        m.set<int32_t>(base + 0x10, x);
        m.set<int32_t>(base + 0x14, y);
        m.set<int32_t>(base + 0x18, facing);
        m.set<int32_t>(base + 0x1C, hp);
        m.set<uint32_t>(base + 0x20, 1);
        m.set<int32_t>(base + 0x24, 0);
        uint64_t arr = BOXES + (base - P1);
        m.set<uint64_t>(base + 0x40, arr);
        m.set<int32_t>(base + 0x48, 1);
        m.set<float>(arr + 0, -20.f); m.set<float>(arr + 4, 0.f);
        m.set<float>(arr + 8, 40.f);  m.set<float>(arr + 12, 120.f);
        m.set<uint64_t>(base + 0x50, arr + 0x100);
        m.set<int32_t>(base + 0x58, 0);
    }
};

// 判定の配列を読んだ回数を数えるメモリ
struct CountingMemory : IMemory {
    const FakeMemory& inner;
    mutable int boxReads = 0;
    explicit CountingMemory(const FakeMemory& m) : inner(m) {}
    bool read(uint64_t a, void* o, size_t n) const override {
        if (a >= FakeGame::BOXES && a < FakeGame::BOXES + 0x100000) ++boxReads;
        // キャラのデータのうち判定のポインタ・個数（0x40〜0x5F）を読んだ回数も数える
        for (uint64_t base : {FakeGame::P1, FakeGame::P2})
            if (a >= base + 0x40 && a < base + 0x60) ++boxReads;
        return inner.read(a, o, n);
    }
    uint64_t moduleBase(const std::string& s) const override { return inner.moduleBase(s); }
    int pointerSize() const override { return inner.pointerSize(); }
};

static void dummyMenuToggleOn(Controller& c) {
    c.onAction(Action::ToggleDummy);  // メニューを開く
    c.onMenuKey(MenuKey::K5);             // 1 行目: オン・オフ
    c.onAction(Action::ToggleDummy);  // 閉じる
}

static Controller makeController(const FakeGame& g, std::vector<std::string>* warn) {
    auto ini = Ini::parse(g.ini);
    auto layout = GameLayout::fromIni(ini, warn);
    auto s = Settings::fromIni(ini, warn);
    return Controller(s, layout);
}

TEST(integration_training_draws_online_never_reads_boxes) {
    FakeGame g;
    std::vector<std::string> warn;
    Controller c = makeController(g, &warn);
    for (auto& w : warn) std::printf("  warn: %s\n", w.c_str());
    CHECK(warn.empty());
    CountingMemory cm(g.m);
    double t = 0;
    for (int i = 0; i < 5; ++i) { c.tick(cm, t, 1920, 1080); t += 1.0 / 60; }
    CHECK(c.perm().overlay);
    CHECK(c.perm().category == ModeCategory::Training);
    CHECK(c.rects().size() == 2);
    CHECK(c.origins().size() == 2);
    // P1 の喰らい判定: x = -200-20 .. -200+20 → 画面 960-220 .. 960-180, y: 864-120 .. 864
    if (c.rects().size() == 2) {
        NEAR(c.rects()[0].left, 740); NEAR(c.rects()[0].right, 780);
        NEAR(c.rects()[0].top, 744);  NEAR(c.rects()[0].bottom, 864);
    }
    CHECK(cm.boxReads > 0);

    // オンラインへ（モードの値がオンライン）
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 8);
    g.m.set<int32_t>(FakeGame::MATCH + 0x2D4, 1);
    g.m.set<int32_t>(FakeGame::MAIN + 0x1008, 48);  // ping
    g.m.set<int32_t>(FakeGame::MAIN + 0x100C, 2);
    cm.boxReads = 0;
    for (int i = 0; i < 120; ++i) { c.tick(cm, t, 1920, 1080); t += 1.0 / 60; }
    CHECK(!c.perm().overlay);
    CHECK(c.rects().empty());
    CHECK(cm.boxReads == 0);  // 判定は読みもしない
    CHECK(c.online().battle() && c.net().matchStats().samples > 50);
    NEAR(*c.net().matchStats().pingAvg, 48);
    NEAR(*c.net().matchStats().rollbackAvg, 2);
    CHECK(g.m.writes == 0);  // オンラインでは何も書かない

    // トレーニングの値に戻っても、対戦の状態が「接続中」なら出さない
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 5);
    for (int i = 0; i < 30; ++i) { c.tick(cm, t, 1920, 1080); t += 1.0 / 60; }
    CHECK(!c.perm().overlay);
    CHECK(cm.boxReads == 0);
    // 接続が切れて、オンラインの印も 0 なら、また出せる
    g.m.set<int32_t>(FakeGame::MATCH + 0x2D4, 0);
    for (int i = 0; i < 5; ++i) { c.tick(cm, t, 1920, 1080); t += 1.0 / 60; }
    CHECK(c.perm().overlay);
    // オンラインの印が立てば止まる
    g.m.set<int32_t>(FakeGame::MAIN + 0x1004, 1);
    c.tick(cm, t, 1920, 1080);
    CHECK(!c.perm().overlay && c.rects().empty());
    // パネルの文字が作れる
    CHECK(!c.panelLines().empty());
}

// 計測用の記録: 試合と試合の間の場面と時間。既定ではオフで、ゲームには何も書かない
TEST(flow_log_between_matches) {
    CHECK(!OnlineConfig::fromIni(defaultIni(), nullptr).flow && OnlineConfig::fromIni(defaultIni(), nullptr).scene.valid);
    FakeGame g;
    constexpr uint64_t R = FakeGame::ROOM, Q = FakeGame::MATCH, SC = FakeGame::MAIN + 0x1500, ME = 0x220000000ull, OPP = 0x220001000ull;
    OnlineConfig cfg;
    cfg.data = AddrExpr::parse("$main+0x100000");
    cfg.session = AddrExpr::parse("$main+0x110000");
    cfg.match = AddrExpr::parse("$main+0x130000");
    cfg.scene = AddrExpr::parse("$main+0x1500");
    double t = 100;
    for (uint64_t a : {Q, Q + 4, Q + 0xBC, Q + 0xDC, R + 0x18460, R + 0x18464}) g.m.set<int32_t>(a, 0);
    g.m.set<uint8_t>(R + 0x18468, 2);
    g.m.set<uint64_t>(R + 0x18978, ME); g.m.set<uint64_t>(R + 0x189B0, ME); g.m.set<uint64_t>(R + 0x189B8, OPP);
    for (int i = 0; i < 0x80; ++i) { g.m.set<uint8_t>(ME + i, 0); g.m.set<uint8_t>(OPP + i, 0); }
    g.m.set<uint32_t>(ME + 0x38, 0x100A); g.m.set<uint32_t>(OPP + 0x38, 0x100B);
    auto scene = [&](int n) { g.m.set<int32_t>(SC, n); };
    auto play = [&](FlowLog& f, double seconds, bool press = false) {
        for (int i = 0; i < static_cast<int>(seconds * 10 + 0.5); ++i) { f.tick(g.m, t, "T", press && i == 0); t += 0.1; }
    };
    auto join = [](const std::vector<std::string>& v) { std::string s; for (auto& l : v) s += l + "\n"; return s; };
    auto match = [&](FlowLog& f) {  // 試合 → 勝利画面 → 結果 → 部屋 → キャラ選択 → 対戦カード → 試合
        g.m.set<int32_t>(Q, 7); g.m.set<int32_t>(Q + 0x2D4, 1);
        scene(0xC); play(f, 5, true);
        CHECK(f.takeLines().empty());  // 試合中は渡さない
        scene(0xD); play(f, 3, true);
        scene(0x1C); play(f, 4);
        g.m.set<int32_t>(Q + 0x2D4, 0);
        g.m.set<uint32_t>(ME + 0x38, 0x2); g.m.set<uint32_t>(OPP + 0x38, 0x3);
        scene(0x19); play(f, 2);
        g.m.set<uint32_t>(ME + 0x38, 0xA); play(f, 1, true);
        g.m.set<uint32_t>(OPP + 0x38, 0xB); play(f, 1);
        g.m.set<int32_t>(Q + 0x2D4, 1);
        scene(7); play(f, 6, true);
        scene(0xB); play(f, 2);
        scene(0xC); play(f, 1);
    };
    // オフなら何も残さない
    FlowLog off(cfg);
    match(off);
    g.m.set<int32_t>(Q, 0); play(off, 0.1);
    CHECK(off.takeLines().empty());
    // オン
    cfg.flow = true;
    FlowLog f(cfg);
    match(f);
    CHECK(f.takeLines().empty());
    scene(0xD); play(f, 0.1);
    const std::string s = join(f.takeLines());
    CHECK(s.find("まとめ\t次の試合へ\t合計 19.00 秒 / 勝利画面 3.00 秒（ボタン 1 回） / 試合結果 4.00 秒（ボタン 0 回） / メニュー・部屋 4.00 秒（ボタン 1 回）"
                 " / キャラ選択 6.00 秒（ボタン 1 回） / 対戦カード 2.00 秒（ボタン 0 回） / 自分の準備完了 9.00 秒後 / 相手の準備完了 10.00 秒後") != std::string::npos);
    CHECK(s.find("ボタン\t試合\n") == std::string::npos && s.find("ボタン\t勝利画面") != std::string::npos);  // 試合中のボタンは残さない
    // オンラインを抜けたら、途中でまとめて終わる
    g.m.set<int32_t>(Q, 0); play(f, 0.2);
    const std::string e = join(f.takeLines());
    CHECK(e.find("まとめ\t次の試合なし") != std::string::npos && e.find("オンライン終了") != std::string::npos);
    // 観戦は数えない
    g.m.set<int32_t>(Q, 7); g.m.set<int32_t>(Q + 0x2D4, 1); g.m.set<int32_t>(Q + 0x2DC, 2);
    scene(0xC); play(f, 1); scene(0xD); play(f, 1); scene(0xC); play(f, 1); g.m.set<int32_t>(Q, 0); play(f, 0.1);
    CHECK(join(f.takeLines()).find("まとめ") == std::string::npos);
    // 読めない値があっても落ちない
    g.m.set<int32_t>(Q, 7); g.m.set<uint64_t>(R + 0x18978, 0x7FF000000000ull); scene(7); play(f, 0.2);
    CHECK(join(f.takeLines()).find("-/-") != std::string::npos);
}

TEST(online_match_recorded) {
    FakeGame g;
    std::vector<std::string> warn;
    Controller c = makeController(g, &warn);
    CHECK(warn.empty());
    constexpr uint64_t D = FakeGame::DATA, R = FakeGame::ROOM, Q = FakeGame::MATCH, ME = 0x220000000ull, OPP = 0x220001000ull;
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    auto has = [&](const std::string& what) { for (auto& l : c.panelLines()) if (l.find(what) != std::string::npos) return true; return false; };
    c.online().setClock("2026-12-26 12:00:00");
    // トレーニングでは何も出さない
    run(60);
    CHECK(!c.onlineView() && !c.online().loaded() && !has("ping") && !has("段位"));
    // メニュー: まだ読み込まれていない → 読み込まれたら戦績が出る。読み込みは試合として数えない
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 0);
    run(60);
    CHECK(c.onlineView() && !c.online().loaded() && has("オンラインに入ると"));
    const uint64_t me = D + 0x140 * 4;  // 完二
    g.m.set<uint8_t>(D + 0x20, 4); g.m.set<uint8_t>(D + 0x21, 59); g.m.set<uint8_t>(D + 0x22, 80);
    g.m.set<uint16_t>(D + 0x34, 12); g.m.set<int16_t>(D + 0x38, 2);
    g.m.set<uint16_t>(me + 0x7C + 2 * 1, 9); g.m.set<uint16_t>(me + 0xDC + 2 * 1, 5); g.m.set<uint16_t>(me + 0x174, 500);
    run(60);
    CHECK(c.online().loaded() && c.online().log().empty());
    auto k = c.online().card();
    CHECK(k.rank == "3段" && k.rankSub == "昇格まで あと 1 連勝 / 降格まで あと 3 連敗");
    CHECK(k.color == "黄緑（59 ポイント）" && k.colorSub == "同じ色の相手に あと 1 勝で黄 / あと 19 敗で緑");
    CHECK(k.ranks.size() == 1 && k.colors.size() == 1 && k.recent.empty());
    CHECK(k.foot == "巽 完二  PSR 500  ランクマ 9 戦 5 勝（56%）");
    // ランクマッチ（自分は 2P 側。相手は 花村 のシャドウ、3段、黄緑）
    g.m.set<uint64_t>(R + 0x18978, ME); g.m.set<uint64_t>(R + 0x189B0, OPP); g.m.set<uint64_t>(R + 0x189B8, ME);
    for (int i = 0; i < 0x80; ++i) { g.m.set<uint8_t>(ME + i, 0); g.m.set<uint8_t>(OPP + i, 0); }
    g.m.set<uint32_t>(ME + 0x38, 3); g.m.set<uint32_t>(OPP + 0x38, 2);
    g.m.set<uint8_t>(OPP + 0x65, 12); g.m.set<uint8_t>(OPP + 0x66, 4); g.m.set<uint16_t>(OPP + 0x74, 480);
    g.m.set<uint8_t>(R + 0x6A27, 1); g.m.set<uint8_t>(R + 0x6A29, 1);
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 8); g.m.set<int32_t>(Q + 0x2D4, 1);
    g.m.set<int32_t>(FakeGame::MAIN + 0x1008, 48);
    // 毎フレームのロールバック: 今のフレーム 100、届いていない一番古いフレーム 96
    g.m.set<uint64_t>(FakeGame::PENDING, 0x230000000ull); g.m.set<uint64_t>(FakeGame::PENDING + 8, 4); g.m.set<uint8_t>(FakeGame::PENDING + 0x2D, 0);
    g.m.set<uint64_t>(0x230000000ull, 0x230000100ull); g.m.set<int32_t>(0x23000011Cull, 96);
    g.m.set<uint16_t>(R + 0x1839C, 100); g.m.set<int32_t>(R + 0x183CC, 1);
    run(120);
    CHECK(c.online().battle() && has("ping: 48 ms") && has("ロールバック: 4 F") && has("段位: 3段") && has("相手: 3段 / 黄緑  PSR 480"));
    CHECK(has("勝つと 4段 に昇格・カラーが黄に / 負けると 降格まで あと 2・カラー -1"));
    // 勝って値が変わる（書きかけの 1 回だけの値は拾わない）
    g.m.set<int32_t>(Q + 0x2D4, 0);
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 0);
    g.m.set<uint16_t>(me + 0x7C + 2 * 23, 1); g.m.set<uint16_t>(me + 0xDC + 2 * 23, 1);
    run(1);
    CHECK(c.online().log().empty());
    g.m.set<uint16_t>(D + 0x34, 13); g.m.set<int16_t>(D + 0x38, 0); g.m.set<uint8_t>(D + 0x20, 3); g.m.set<uint8_t>(D + 0x21, 50); g.m.set<uint8_t>(D + 0x22, 81);
    g.m.set<uint16_t>(me + 0x174, 508); g.m.set<uint32_t>(D + 0x2C, 3);
    run(60);
    CHECK(c.online().log().size() == 1);
    auto fresh = c.online().takeMatches();
    CHECK(fresh.size() == 1 && c.online().takeMatches().empty());
    CHECK(fresh.size() == 1 && matchCsvLine(fresh[0]) ==
          "2026-12-26 12:00:00,ランクマッチ,勝ち,巽 完二,花村 陽介（シャドウ）,3段,2,0,4段,0,0,黄緑,59,80,黄,50,81,500,508,3段,黄緑,480,48,4.0");
    k = c.online().card();
    CHECK(k.ranks.size() == 2 && k.colors.size() == 2 && k.recent.size() == 1);
    CHECK(k.recent.size() == 1 && k.recent[0].sub == "昇格 3段→4段 / カラー 黄緑→黄 / PSR 508（+8）");
    CHECK(k.foot.find("3 連勝中") != std::string::npos);
    // 対戦していないのに値が変わっても記録しない。0 に戻っても（オンラインを抜けた）前の値を残す
    g.m.set<uint16_t>(me + 0x7C + 2 * 23, 2);
    run(60);
    CHECK(c.online().log().size() == 1);
    for (int i = 0; i < 0x2F00; ++i) g.m.set<uint8_t>(D + i, 0);
    run(60);
    CHECK(c.online().loaded() && c.online().card().rank == "4段");
    // 観戦は対戦に数えないが、安全ゲートには効く
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 5); g.m.set<int32_t>(Q + 0x2D4, 1); g.m.set<int32_t>(Q + 0x2DC, 2);
    run(60);
    CHECK(!c.online().battle() && c.online().connected() && !c.perm().overlay);
    // F4 で消える。オフラインの対戦・リプレイでも出ない
    g.m.set<int32_t>(Q + 0x2D4, 0); g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 0);
    run(5);
    CHECK(c.onlineView());
    c.onAction(Action::ToggleNet);
    CHECK(!c.onlineView());
    c.onAction(Action::ToggleNet);
    for (int mode : {3, 5, 6}) { g.m.set<int32_t>(FakeGame::MAIN + 0x1000, mode); run(5); CHECK(!c.onlineView()); }
    CHECK(g.m.writes == 0);
    // 記録を読み直しても同じ推移になる
    Controller c2 = makeController(g, nullptr);
    c2.online().loadLog("\xEF\xBB\xBF" + matchCsvHeader() + "\r\n" + matchCsvLine(fresh[0]) + "\r\nこわれた行\r\n");
    CHECK(c2.online().log().size() == 1 && c2.online().log()[0].rank1.rank == 13);
}

TEST(online_player_match_and_graph) {
    // プレイヤーマッチ: 番号札の段位と PSR は 0 のまま。ゲームが受け取った相手の戦績から読む
    FakeGame g;
    Controller c = makeController(g, nullptr);
    constexpr uint64_t D = FakeGame::DATA, R = FakeGame::ROOM, Q = FakeGame::MATCH, ME = 0x220000000ull, OPP = 0x220001000ull, LOAD = 0x220002000ull, P = R + 0x189E8;
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    auto has = [&](const std::string& what) { for (auto& l : c.panelLines()) if (l.find(what) != std::string::npos) return true; return false; };
    g.m.set<uint8_t>(D + 0x20, 2); g.m.set<uint8_t>(D + 0x21, 53); g.m.set<uint8_t>(D + 0x22, 255); g.m.set<uint16_t>(D + 0x34, 23);
    g.m.set<uint64_t>(R + 0x18978, ME); g.m.set<uint64_t>(R + 0x189B0, ME); g.m.set<uint64_t>(R + 0x189B8, OPP);
    for (int i = 0; i < 0x80; ++i) { g.m.set<uint8_t>(ME + i, 0); g.m.set<uint8_t>(OPP + i, 0); }
    g.m.set<uint32_t>(ME + 0x38, 2); g.m.set<uint32_t>(OPP + 0x38, 3); g.m.set<uint8_t>(OPP + 0x66, 2);
    g.m.set<uint8_t>(R + 0x6A27 + 0xF, 10); g.m.set<uint8_t>(R + 0x6A29 + 0xF, 0);
    g.m.set<uint64_t>(P + 0x68C0, LOAD); g.m.set<int32_t>(LOAD + 8, 0);
    g.m.set<uint16_t>(P + 0x34, 13); g.m.set<uint16_t>(P + 0x140 * 10 + 0x174, 217);
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 8); g.m.set<int32_t>(Q + 0x240, 1); g.m.set<int32_t>(Q + 0x2D4, 1);
    run(60);
    CHECK(c.online().battle() && has("相手: 橙") && !has("初級") && !has("PSR"));  // 届く前は、分からないものを出さない
    g.m.set<int32_t>(LOAD + 8, 4);
    run(60);
    CHECK(has("相手: 4段 / 橙  PSR 217"));
    // F4: 全部 → グラフなし → 出さない → 全部。グラフの有無は設定に残す
    CHECK(c.view().net && c.view().netGraph);
    c.onAction(Action::ToggleNet);
    auto ini = c.takeToolIni();
    CHECK(c.view().net && !c.view().netGraph && has("相手") && ini.size() == 1 && ini[0].section == "online" && ini[0].key == "graph" && ini[0].value == "false");
    c.onAction(Action::ToggleNet);
    CHECK(!c.view().net && !has("相手") && c.takeToolIni().empty());
    c.onAction(Action::ToggleNet);
    ini = c.takeToolIni();
    CHECK(c.view().net && c.view().netGraph && ini.size() == 1 && ini[0].value == "true");
    // 対戦していないときは、入・切だけ
    g.m.set<int32_t>(Q + 0x2D4, 0); g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 0);
    run(5);
    c.onAction(Action::ToggleNet);
    CHECK(!c.view().net && c.view().netGraph);
    c.onAction(Action::ToggleNet);
    CHECK(c.view().net && c.takeToolIni().empty());
    g.ini += "\n[online]\ngraph = false\n";
    CHECK(!makeController(g, nullptr).view().netGraph);
    CHECK(g.m.writes == 0);
}

TEST(online_card_shows_neighbours) {
    // 推移のグラフの目盛り: 今の段位・カラーのすぐ上とすぐ下が、勝ち負けの途中でも必ず範囲に入り、上下の順も正しい
    FakeGame g;
    Controller c = makeController(g, nullptr);
    constexpr uint64_t D = FakeGame::DATA;
    double t = 0;
    auto show = [&](int rank, int ups, int downs, int color, int point) {
        g.m.set<uint16_t>(D + 0x34, static_cast<uint16_t>(rank));
        g.m.set<uint8_t>(D + 0x20, static_cast<uint8_t>(color)); g.m.set<uint8_t>(D + 0x21, static_cast<uint8_t>(point)); g.m.set<uint8_t>(D + 0x22, 80);
        g.m.set<int16_t>(D + 0x38, static_cast<int16_t>(ups)); g.m.set<int16_t>(D + 0x3A, static_cast<int16_t>(downs));
        for (int i = 0; i < 60; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; }
        return c.online().card();
    };
    auto y = [](const OnlineCard::Scale& s, const std::string& name) {  // 0 = 下の端、1 = 上の端。出ていなければ -1
        for (auto& k : s.ticks) if (k.name == name && k.y >= s.lo && k.y <= s.hi) return (k.y - s.lo) / (s.hi - s.lo);
        return -1.0;
    };
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 0);
    auto k = show(23, 1, 0, 2, 53);  // 師範、昇格まであと 5 連勝。橙 53 ポイント
    CHECK(k.rank == "師範" && k.rankSub == "昇格まで あと 5 連勝 / 降格まで あと 3 連敗" && k.color == "橙（53 ポイント）");
    CHECK(y(k.rankScale, "師範代") >= 0 && y(k.rankScale, "師範代") < y(k.rankScale, "師範") && y(k.rankScale, "師範") < y(k.rankScale, "王者"));
    CHECK(y(k.colorScale, "黄") >= 0 && y(k.colorScale, "黄") < y(k.colorScale, "橙") && y(k.colorScale, "橙") < y(k.colorScale, "赤"));
    for (int r = 0; r < 26; ++r)
        for (int way = 0; way < 3; ++way) {
            k = show(r, way == 1 ? 1 : 0, way == 2 ? 2 : 0, 1 + r % 7, way == 0 ? 50 : way == 1 ? 59 : 41);
            for (int n : {r - 1, r, r + 1}) if (n >= 0 && n < 26) CHECK(y(k.rankScale, skillRankName(n)) >= 0);
            for (int n : {r % 7, r % 7 + 1, r % 7 + 2}) if (n >= 1 && n <= 7) CHECK(y(k.colorScale, netColorName(n)) >= 0);
            CHECK(k.rankScale.ticks[0].name == std::string(skillRankName(r)) && k.colorScale.ticks[0].name == std::string(netColorName(1 + r % 7)));
        }
}

TEST(input_log_results) {
    InputLog l;
    InputObs o;
    o.state = "CmnActStand";
    auto step = [&](int n = 1) { for (int i = 0; i < n; ++i) { for (int& b : o.buffer) b = std::max(0, b - 1); ++o.stateTime; l.push(o); } };
    auto press = [&](int i) { for (int& b : o.buffer) b = std::max(0, b - 1); ++o.stateTime; o.buffer[i] = 4; l.push(o); };
    step(3);
    CHECK(l.entries().empty());
    // その場で出た技
    o.dir = 2;
    press(0);
    CHECK(l.entries().size() == 1 && l.entries()[0].result == InputLog::Result::Waiting && l.entries()[0].text() == "2A");
    o.state = "NmlAtk2A"; o.stateTime = -1; step();
    CHECK(l.entries()[0].result == InputLog::Result::Out && l.entries()[0].waited == 1);
    // コマンドつき。硬直の終わりに 3F 先行で出た
    step(5);
    o.dir = 6; o.command = "236";
    press(1); o.command = ""; step(2);
    CHECK(l.entries()[0].result == InputLog::Result::Waiting && l.entries()[0].text() == "236B");
    o.state = "Atk236B"; o.stateTime = -1; step();
    CHECK(l.entries()[0].result == InputLog::Result::Out && l.entries()[0].waited == 3);
    // 早すぎて出なかった
    o.dir = 5;
    press(2); step(8);
    CHECK(l.entries()[0].result == InputLog::Result::Lost && l.entries()[0].text() == "5C");
    // 移動や立ちは「出た」に数えない。避けは数える
    press(0); press(1);  // 1F ずれた同時押し
    CHECK(l.entries()[0].buttons == "AB" && l.entries().size() == 4);
    o.state = "CmnActStand"; o.stateTime = -1; step();
    CHECK(l.entries()[0].result == InputLog::Result::Waiting);
    o.state = "CmnActSurinuke"; o.stateTime = -1; step();
    CHECK(l.entries()[0].result == InputLog::Result::Out);
    // 同じ技の出し直し（名前が同じでも経過時間が戻る）
    o.state = "NmlAtk5A"; o.stateTime = 10; step();
    press(0);
    o.stateTime = -1; step();
    CHECK(l.entries()[0].result == InputLog::Result::Out);
    // ヒットストップ中（残りが減らない）は待ち続ける
    press(3);
    for (int i = 0; i < 20; ++i) l.push(o);
    CHECK(l.entries()[0].result == InputLog::Result::Waiting);
    for (int i = 0; i < 12; ++i) { press(i % 2); step(4); }
    CHECK(l.entries().size() <= 6);
    UiWindow w; l.addRows(w);
    CHECK(w.rows.size() == 2 && w.rows[0].label == "入力");
    l.clear();
    CHECK(l.entries().empty());

    // 読み取り: 向きで表が変わる
    FakeMemory m;
    std::vector<std::string> warn;
    auto c = InputLogConfig::fromIni(Ini::parse("[input]\nbuffers = 0x100\ncommands = 0x200\nside = 0x80\nside_stride = 0x40\nstate_name = 0x10\nstate_time = 0x84\n"
                                                "direction_base = 0x20\ndirection_step = 2\nnames = 623:0x3 236:0x2, x\n"), &warn);
    CHECK(warn.size() == 1 && c.list.size() == 2 && c.configured());
    const uint64_t B = 0x10000;
    for (int i = 0; i < 0x300; ++i) m.set<uint8_t>(B + i, 0);
    m.set<int32_t>(B + 0x80, 1); m.set<int32_t>(B + 0x84, 7); m.set<int32_t>(B + 0x104, 3);
    m.set<uint8_t>(B + 0x10, 'N');
    m.set<uint8_t>(B + 0x200 + 3, 1);
    m.set<uint8_t>(B + 0x240 + 2, 1); m.set<uint8_t>(B + 0x240 + 0x20 + 2 * 5, 1);
    auto r = InputLog::read(m, B, c);
    CHECK(r && r->command == "236" && r->dir == 6 && r->buffer[1] == 3 && r->state == "N" && r->stateTime == 7);
    m.set<int32_t>(B + 0x80, 0);
    r = InputLog::read(m, B, c);
    CHECK(r && r->command == "623" && r->dir == 5);
    CHECK(!InputLog::read(m, 0, c) && !InputLog::read(m, 0x900000, c));
}

// 押し合い判定・投げ間合い・無敵の種類・コンボの補正（P4U2 と同じ並び: 判定のデータは左向き、向き 0 = 右）
TEST(integration_push_throw_invuln_combo) {
    FakeGame g;
    std::string text = g.ini + R"(
[push]
width = 0x60:i32
up = 0x64:i32
down = 0x68:i32
front = 0x6C:i32
low = 0x70:u32&0x4
crouch = 0x70:u32&0x1
wide = 0x70:u32&0x80
throw_range = 0x74:i32
[combo]
points = 0x78:i32
rate_table = $main+0x4000
stun_table = $main+0x4100
entries = 4
step = 100
)";
    text = Ini::setValue(text, "players", "invuln", "0x70:u32&0x80000, 0x7C:i32<0");
    text = Ini::setValue(text, "players", "invuln_throw", "0x80:i32>0");
    text = Ini::setValue(text, "players", "invuln_point", "0x84:i32>0");
    text = Ini::setValue(text, "hitbox", "boxes_face_left", "true");
    std::vector<std::string> warn;
    Ini ini = Ini::parse(text);
    auto layout = GameLayout::fromIni(ini, &warn);
    auto st = Settings::fromIni(ini, &warn);
    CHECK(warn.empty());
    CHECK(layout.push.configured() && layout.combo.configured());
    for (uint64_t p : {FakeGame::P1, FakeGame::P2}) {
        g.m.set<int32_t>(p + 0x60, 100); g.m.set<int32_t>(p + 0x64, 200); g.m.set<int32_t>(p + 0x68, 0); g.m.set<int32_t>(p + 0x6C, 10);
        g.m.set<uint32_t>(p + 0x70, 0); g.m.set<int32_t>(p + 0x74, -1); g.m.set<int32_t>(p + 0x78, 0); g.m.set<int32_t>(p + 0x7C, 0);
        g.m.set<int32_t>(p + 0x80, 0); g.m.set<int32_t>(p + 0x84, 0);
    }
    const int rate[4] = {100, 80, 60, 40}, stun[4] = {0, 0, 2, 99999999};
    for (int i = 0; i < 4; ++i) { g.m.set<int32_t>(FakeGame::MAIN + 0x4000 + i * 4, rate[i]); g.m.set<int32_t>(FakeGame::MAIN + 0x4100 + i * 4, stun[i]); }
    // 左向きのデータ: 前（左）に 30、後ろに 10
    const uint64_t arr = FakeGame::BOXES;
    for (uint64_t a : {arr, arr + (FakeGame::P2 - FakeGame::P1)}) g.m.set<float>(a, -30.f);

    Controller c(st, layout);
    double t = 0;
    auto run = [&] { t += 1.0 / 60; c.tick(g.m, t, 1920, 1080); };
    for (int i = 0; i < 5; ++i) run();
    auto find = [&](int player, BoxKind k) -> const ScreenRect* {
        for (auto& r : c.rects()) if (r.player == player && r.kind == k) return &r;
        return nullptr;
    };
    // 1P（X -200・右向き）: 前は右。喰らい判定は -10〜+30、押し合いは -50〜+60
    auto* hurt = find(0, BoxKind::Hurt);
    auto* push = find(0, BoxKind::Push);
    CHECK(hurt && push);
    if (!hurt || !push) return;
    NEAR(hurt->left, 960 - 200 - 10); NEAR(hurt->right, 960 - 200 + 30);
    NEAR(push->left, 960 - 200 - 50); NEAR(push->right, 960 - 200 + 60);
    NEAR(push->bottom, 1080 * 0.8); NEAR(push->top, 1080 * 0.8 - 200);
    // 2P（X +200・左向き）は左右が逆
    push = find(1, BoxKind::Push);
    CHECK(push);
    if (push) { NEAR(push->left, 960 + 200 - 60); NEAR(push->right, 960 + 200 + 50); }
    CHECK(!find(0, BoxKind::Throw));
    // しゃがみは 8 割、寝ていると 1/4、幅 2 倍
    g.m.set<uint32_t>(FakeGame::P1 + 0x70, 1); run();
    push = find(0, BoxKind::Push); CHECK(push); if (push) NEAR(push->bottom - push->top, 160);
    g.m.set<uint32_t>(FakeGame::P1 + 0x70, 5); run();
    push = find(0, BoxKind::Push); CHECK(push); if (push) NEAR(push->bottom - push->top, 50);
    g.m.set<uint32_t>(FakeGame::P1 + 0x70, 0x80); run();
    push = find(0, BoxKind::Push); CHECK(push); if (push) NEAR(push->right - push->left, 220);
    g.m.set<uint32_t>(FakeGame::P1 + 0x70, 0);
    // 投げ間合い: 攻撃判定が出ていて、距離の上限がある技だけ。押し合い判定の両側に広がる
    g.m.set<int32_t>(FakeGame::P1 + 0x74, 40000); run();
    CHECK(!find(0, BoxKind::Throw));
    g.m.set<int32_t>(FakeGame::P1 + 0x58, 1); g.m.set<float>(arr + 0x100, 0.f); g.m.set<float>(arr + 0x104, 0.f); g.m.set<float>(arr + 0x108, 10.f); g.m.set<float>(arr + 0x10C, 10.f); run();
    auto* thr = find(0, BoxKind::Throw);
    CHECK(thr);
    if (thr) { NEAR(thr->left, 960 - 200 - 50 - 40); NEAR(thr->right, 960 - 200 + 60 + 40); }
    CHECK(find(0, BoxKind::Hit));
    g.m.set<int32_t>(FakeGame::P1 + 0x58, 0); g.m.set<int32_t>(FakeGame::P1 + 0x74, -1);
    // 壊れた大きさは描かない
    g.m.set<int32_t>(FakeGame::P1 + 0x60, 900000); run();
    CHECK(!find(0, BoxKind::Push) && find(0, BoxKind::Hurt));
    g.m.set<int32_t>(FakeGame::P1 + 0x60, 100);
    // 無敵の種類
    g.m.set<int32_t>(FakeGame::P2 + 0x80, 5); run();
    CHECK(c.frame().players[1].frame.invulnerable == kInvThrow);
    CHECK(c.frameMeter().invulnRow(1).back() == kInvThrow && c.frameMeter().invulnRow(0).back() == 0);
    push = find(1, BoxKind::Push); CHECK(push && push->inv == kInvThrow);
    g.m.set<int32_t>(FakeGame::P2 + 0x7C, -5); g.m.set<int32_t>(FakeGame::P2 + 0x84, 1); run();
    CHECK(c.frame().players[1].frame.invulnerable == (kInvAll | kInvThrow));  // 全身無敵なら、受け止めの印は重ねない
    hurt = find(1, BoxKind::Hurt); CHECK(hurt && (hurt->inv & kInvAll));
    g.m.set<int32_t>(FakeGame::P2 + 0x7C, 0); g.m.set<uint32_t>(FakeGame::P2 + 0x70, 0x80000); g.m.set<int32_t>(FakeGame::P2 + 0x80, 0); g.m.set<int32_t>(FakeGame::P2 + 0x84, 0); run();
    CHECK(c.frame().players[1].frame.invulnerable == kInvAll);
    g.m.set<uint32_t>(FakeGame::P2 + 0x70, 0); run();
    // 補正: 食らっている側の値で表を引く。終わっても直前の値が残る
    auto panel = [&] { std::string s; for (auto& l : c.panelLines()) s += l + "\n"; return s; };
    CHECK(panel().find("コンボ補正") == std::string::npos);
    g.m.set<int32_t>(FakeGame::P2 + 0x24, 1); g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x78, 250); run();
    CHECK(panel().find("コンボ補正: 60%") != std::string::npos && panel().find("のけぞり -2F") != std::string::npos);
    g.m.set<int32_t>(FakeGame::P2 + 0x78, 90000); run();
    CHECK(panel().find("コンボ補正: 40%") != std::string::npos && panel().find("つながらない") != std::string::npos);
    g.m.set<int32_t>(FakeGame::P2 + 0x24, 0); g.m.set<uint32_t>(FakeGame::P2 + 0x20, 1); g.m.set<int32_t>(FakeGame::P2 + 0x78, 0); run();
    CHECK(panel().find("コンボ補正: 40%") != std::string::npos && panel().find("直前のコンボ") != std::string::npos);
    CHECK(c.frame().players[1].combo && c.frame().players[1].combo->rate == 100);
}

TEST(integration_combo_char_rate) {
    FakeGame g;
    std::vector<std::string> warn;
    Ini ini = Ini::parse(g.ini + "\n[combo]\npoints = 0x78:i32\nrate_table = $main+0x4000\nstun_table = $main+0x4100\nentries = 2\nstep = 100\nchar_rate = 0x7D:u8\n");
    auto layout = GameLayout::fromIni(ini, &warn);
    auto st = Settings::fromIni(ini, &warn);
    CHECK(warn.empty() && layout.combo.charRate.valid);
    for (uint64_t p : {FakeGame::P1, FakeGame::P2}) { g.m.set<int32_t>(p + 0x78, 0); g.m.set<int32_t>(p + 0x7C, 0); }
    g.m.set<uint8_t>(FakeGame::P1 + 0x7D, 70);
    g.m.set<uint8_t>(FakeGame::P2 + 0x7D, 65);
    for (int i = 0; i < 2; ++i) { g.m.set<int32_t>(FakeGame::MAIN + 0x4000 + i * 4, i ? 92 : 100); g.m.set<int32_t>(FakeGame::MAIN + 0x4100 + i * 4, 0); }
    Controller c(st, layout);
    double t = 0;
    auto run = [&] { t += 1.0 / 60; c.tick(g.m, t, 1920, 1080); };
    auto has = [&](const char* s) { std::string all; for (auto& l : c.panelLines()) all += l + "\n"; return all.find(s) != std::string::npos; };
    for (int i = 0; i < 5; ++i) run();
    CHECK(has("コンボレート 1P 70% / 2P 65%"));  // コンボの前は両方のキャラ
    g.m.set<int32_t>(FakeGame::P2 + 0x24, 1); g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x78, 100); run();
    CHECK(has("コンボ補正: 92%") && has("× コンボレート 70%") && !has("65%"));  // 2P が食らっている → 1P の値
    g.m.set<int32_t>(FakeGame::P2 + 0x24, 0); g.m.set<uint32_t>(FakeGame::P2 + 0x20, 1); run();
    CHECK(has("× コンボレート 70% / 直前のコンボの最後"));
    g.m.set<int32_t>(FakeGame::P1 + 0x24, 1); g.m.set<uint32_t>(FakeGame::P1 + 0x20, 0); run();
    CHECK(has("× コンボレート 65%") && !has("70%"));  // 逆なら 2P の値
    g.m.set<uint8_t>(FakeGame::P2 + 0x7D, 0); run();
    CHECK(!has("コンボレート") && has("コンボ補正") && has("次の攻撃のダメージ"));  // 読めない・変な値なら前と同じ表示
    CHECK(!has("覚醒") && !has("シャドウ"));  // 設定が無ければ出さない
}

// 相手の覚醒と、攻撃側のシャドウタイプの補正
TEST(integration_combo_awake_and_shadow) {
    const auto def = GameLayout::fromIni(defaultIni(), nullptr).combo;
    CHECK(def.awake.valid && def.awakeRate == 62.5 && def.shadow.valid && def.shadowRate == 90 && def.shadowStride == 0x28);
    FakeGame g;
    std::vector<std::string> warn;
    const std::string base = g.ini + "\n[combo]\npoints = 0x78:i32\nrate_table = $main+0x4000\nstun_table = $main+0x4100\nentries = 2\nstep = 100\nchar_rate = 0x7D:u8\n"
                                     "awake = 0x80:u32&0x400\nawake_rate = 62.5\nshadow = $main+0x4200\n";
    for (uint64_t p : {FakeGame::P1, FakeGame::P2}) { g.m.set<int32_t>(p + 0x78, 0); g.m.set<int32_t>(p + 0x7C, 0); g.m.set<uint8_t>(p + 0x7D, 60); g.m.set<uint32_t>(p + 0x80, 0x110); }
    for (int i = 0; i < 2; ++i) { g.m.set<int32_t>(FakeGame::MAIN + 0x4000 + i * 4, i ? 92 : 100); g.m.set<int32_t>(FakeGame::MAIN + 0x4100 + i * 4, 0); }
    g.m.set<int32_t>(FakeGame::MAIN + 0x4200, 4);
    g.m.set<int32_t>(FakeGame::MAIN + 0x4228, 0);
    double t = 0;
    for (const bool withShadow : {false, true}) {
        Ini ini = Ini::parse(base + (withShadow ? "shadow_rate = 90\n" : ""));
        Controller c(Settings::fromIni(ini, &warn), GameLayout::fromIni(ini, &warn));
        CHECK(warn.empty());
        auto run = [&](int n = 1) { for (int i = 0; i < n; ++i) { t += 1.0 / 60; c.tick(g.m, t, 1920, 1080); } };
        auto has = [&](const char* s) { std::string all; for (auto& l : c.panelLines()) all += l + "\n"; return all.find(s) != std::string::npos; };
        auto hit = [&](uint64_t p, bool on) { g.m.set<int32_t>(p + 0x24, on); g.m.set<uint32_t>(p + 0x20, !on); };
        run(5);
        hit(FakeGame::P2, true); run();
        CHECK(has("× コンボレート 60%") && !has("覚醒") && has("× シャドウ 90%") == withShadow);  // 1P がシャドウ
        g.m.set<uint32_t>(FakeGame::P2 + 0x80, 0x510); run();
        CHECK(has(withShadow ? "× シャドウ 90% × 相手が覚醒 62.5% × コンボレート 60%" : "× 相手が覚醒 62.5% × コンボレート 60%"));
        hit(FakeGame::P2, false); run();
        g.m.set<uint32_t>(FakeGame::P2 + 0x80, 0x110); run();
        CHECK(has("× 相手が覚醒 62.5%"));  // コンボの後は、そのコンボの間の状態を残す
        hit(FakeGame::P1, true); run();
        CHECK(!has("覚醒") && !has("シャドウ"));  // 攻撃側が逆なら出ない
        g.m.set<uint32_t>(FakeGame::P2 + 0x80, 0x510); run();
        CHECK(!has("覚醒"));                       // 攻撃している側が覚醒していても、与えるダメージには関係しない
        g.m.set<uint32_t>(FakeGame::P2 + 0x80, 0x110); hit(FakeGame::P1, false); run();
    }
}

TEST(integration_calibration) {
    FakeGame g;
    Controller c = makeController(g, nullptr);
    double t = 0;
    for (int i = 0; i < 5; ++i) { c.tick(g.m, t, 1920, 1080); t += 1.0 / 60; }
    float before = c.rects()[0].left;
    c.onAction(Action::CalibRight);  // 合わせ込みモードでなければ何も起きない
    c.tick(g.m, t, 1920, 1080);
    NEAR(c.rects()[0].left, before);
    c.onAction(Action::CalibToggle);
    c.onAction(Action::CalibRight);
    c.onAction(Action::CalibRight);
    c.tick(g.m, t, 1920, 1080);
    NEAR(c.rects()[0].left, before + 4);
    auto vals = c.projectionIniValues();
    CHECK(vals.size() == 5 && vals[1].first == "offset_x" && vals[1].second == "4");
    // オンラインになったら合わせ込みも効かない
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 8);
    c.tick(g.m, t, 1920, 1080);
    c.onAction(Action::CalibRight);
    CHECK(c.projectionIniValues()[1].second == "4");
}

TEST(integration_bad_layout_values_are_safe) {
    FakeGame g;
    g.m.set<int32_t>(FakeGame::P1 + 0x48, 100000);  // 判定の個数が異常
    Controller c = makeController(g, nullptr);
    for (int i = 0; i < 5; ++i) c.tick(g.m, i / 60.0, 1920, 1080);
    CHECK(c.perm().overlay);
    CHECK(c.rects().size() == 1);  // P1 は描かず、P2 だけ
    // 間違った書き方の設定は警告になる
    std::vector<std::string> warn;
    auto ini = Ini::parse("[players]\npos_x = 0x10\n[mode]\naddress = $main+\noverlay_allowed = online\n");
    GameLayout::fromIni(ini, &warn);
    Settings::fromIni(ini, &warn);
    CHECK(warn.size() == 3);
}

TEST(camera_zoom_inverse) {
    FakeGame g;
    g.m.set<float>(FakeGame::MAIN + 0x3008, 1.25f);
    auto ini = Ini::parse(g.ini);
    GameReader plain(GameLayout::fromIni(ini, nullptr));
    auto f1 = plain.read(g.m, false);
    CHECK(f1.camera.has_value());
    if (f1.camera) NEAR(f1.camera->zoom, 1.25);
    auto ini2 = Ini::parse(g.ini + "\n[camera]\nzoom_inverse = true\n");
    GameReader inv(GameLayout::fromIni(ini2, nullptr));
    auto f2 = inv.read(g.m, false);
    CHECK(f2.camera.has_value());
    if (f2.camera) NEAR(f2.camera->zoom, 0.8);
}

TEST(entities_active_and_owner) {
    FakeGame g;
    const uint64_t LIST = 0x220000000ull, E1 = 0x230000000ull, E2 = 0x230001000ull;
    g.m.set<uint64_t>(FakeGame::MAIN + 0x4000, LIST);
    g.m.set<uint64_t>(LIST + 0, FakeGame::P1);
    g.m.set<uint64_t>(LIST + 8, E1);
    g.m.set<uint64_t>(LIST + 16, E2);
    for (uint64_t e : {E1, E2}) {
        g.setChar(e, 0, 0, 0, 0);
        uint64_t arr = 0x240000000ull + (e - E1);
        g.m.set<uint64_t>(e + 0x50, arr);
        g.m.set<int32_t>(e + 0x58, 1);
        g.m.set<float>(arr + 0, 0.f); g.m.set<float>(arr + 4, 0.f);
        g.m.set<float>(arr + 8, 10.f); g.m.set<float>(arr + 12, 10.f);
        g.m.set<uint64_t>(e + 0x60, FakeGame::P1);
    }
    g.m.set<uint32_t>(E1 + 0x68, 1);  // E1 は使われている
    g.m.set<uint32_t>(E2 + 0x68, 0);  // E2 は終わったもの（古い判定が残っている）
    std::string base = g.ini + "\n[entities]\nlist = $main+0x4000, 0\ncount = 3\n";
    {
        GameReader r(GameLayout::fromIni(Ini::parse(base), nullptr));
        auto f = r.read(g.m, true);
        CHECK(f.entities.size() == 2);            // 印が無ければ全部読む（従来どおり）
        CHECK(!f.players[0].frame.hitboxActive);  // 持ち主を設定していなければ数えない
    }
    {
        std::vector<std::string> warn;
        GameReader r(GameLayout::fromIni(Ini::parse(base + "active = 0x68:u32&0x1\nowner = 0x60:u64\n"), &warn));
        CHECK(warn.empty());
        auto f = r.read(g.m, true);
        CHECK(f.entities.size() == 1 && f.entities[0].owner == 0);
        g.m.set<uint64_t>(E1 + 0x60, FakeGame::P2); CHECK(r.read(g.m, true).entities[0].owner == 1);
        g.m.set<uint64_t>(E1 + 0x60, 0); CHECK(r.read(g.m, true).entities[0].owner == 2);
        g.m.set<uint64_t>(E1 + 0x60, FakeGame::P1);
        CHECK(f.players[0].frame.hitboxActive);
        CHECK(!f.players[1].frame.hitboxActive);
        g.m.set<uint32_t>(E1 + 0x68, 0);
        auto f2 = r.read(g.m, true);
        CHECK(f2.entities.empty());
        CHECK(!f2.players[0].frame.hitboxActive);
        auto f3 = r.read(g.m, false);              // 判定を読まないときはオブジェクトも読まない
        CHECK(f3.entities.empty());
    }
}

TEST(frame_meter_dash_cancel) {
    // 実機の記録: 5C をガードさせて 12F 後にダッシュキャンセル。ダッシュの 21F 後から技が出せ、相手は当たってから 28F 後に動ける = 5F 不利
    for (int side : {0, 1}) for (int act : {0, 1, 2}) for (int run : {23, 28, 29}) {
        FrameMeter m(200);
        std::optional<int> seen;
        for (int i = 0; i < 160; ++i) {
            PlayerFrame a, d;
            const int hit = 13, dash = hit + 12, ready = dash + 21, stop = dash + run, end = stop + 8;
            a.actionable = i >= end || i < 0;
            a.dashing = i >= dash && i < end;
            a.dashReady = a.dashing && i >= ready;
            if (act && i >= ready) { a.dashing = a.dashReady = false; a.actionable = i >= ready + 29; }    // 最速で技を出した
            if (act == 2) a.hitboxActive = i >= ready + 4 && i < ready + 19;
            d.blockstun = (i >= hit && i < hit + 28) || (act == 2 && i >= ready + 5 && i < ready + 27);
            d.actionable = !d.blockstun;
            side ? m.push(d, a) : m.push(a, d);
            if (i == ready) seen = m.advantage();
        }
        CHECK(seen && *seen == (side ? 5 : -5));
        const int last = act == 2 ? -2 : -5;             // そのまま 5A をガードさせたら、5A の差になる
        CHECK(m.advantage() && *m.advantage() == (side ? -last : last));
    }
    // ふつうのダッシュ（すぐ技が出せる）は、ダッシュし始めたところで動けたことになる
    FrameMeter m(200);
    for (int i = 0; i < 60; ++i) {
        PlayerFrame a, d;
        a.actionable = i >= 50; a.dashing = a.dashReady = i >= 20 && i < 50;
        d.blockstun = i >= 5 && i < 23; d.actionable = !d.blockstun;
        m.push(a, d);
    }
    CHECK(m.advantage() && *m.advantage() == 3);
    // ダッシュ中に殴られたら、動けたことにしない
    FrameMeter h(200);
    for (int i = 0; i < 80; ++i) {
        PlayerFrame a, d;
        a.actionable = i >= 40; a.dashing = i >= 10 && i < 20; a.hitstun = i >= 20 && i < 40;
        d.blockstun = i >= 5 && i < 12; d.actionable = !d.blockstun && !(i >= 15 && i < 35); d.hitboxActive = i >= 19 && i < 22;
        h.push(a, d);
    }
    CHECK(h.advantage() && *h.advantage() == -5);
}

TEST(reads_dash_state) {
    FakeGame g;
    GameReader r(GameLayout::fromIni(Ini::parse(g.ini + "\n[players]\nstate_name = 0x200:u8\nattack_ready = 0x230:u32&0x10000000\n"), nullptr));
    auto is = [&](const char* name, uint32_t flag) {
        char b[32] = {};
        for (size_t i = 0; name[i] && i < 31; ++i) b[i] = name[i];
        g.m.put(FakeGame::P1 + 0x200, b, sizeof b); g.m.set<uint32_t>(FakeGame::P1 + 0x230, flag);
        const auto f = r.read(g.m, false).players[0].frame;
        return (f.dashing ? 1 : 0) + (f.dashReady ? 2 : 0);
    };
    CHECK(is("CmnActFDash", 0) == 1 && is("CmnActFDash", 0x10003300) == 3 && is("CmnActFDashStop", 0x10413300) == 3);
    CHECK(is("CmnActStand", 0x1601716e) == 0 && is("CmnActBDash", 0x10003300) == 0 && is("", 0) == 0);
    const auto def = GameLayout::fromIni(defaultIni(), nullptr).players;
    CHECK(def.stateName.valid && def.stateName.offset == 0x20E0 && def.attackReady.valid);
}

TEST(objects_follow_links_and_active_flags) {
    FakeGame g;
    const uint64_t LIST = 0x220000000ull, E = 0x230000000ull, F = 0x230010000ull;
    // 判定の読み方は FakeGame のもの、つながりは本物の既定の番地
    Ini cfg = defaultIni();
    cfg.overlay(Ini::parse(g.ini + "\n[entities]\nlist = $main+0x4000, 0\ncount = 3\nactive = 0x68:u32&0x1\nowner = 0x60:u64\n"));
    std::vector<std::string> warn;
    GameReader r(GameLayout::fromIni(cfg, &warn));
    CHECK(warn.empty() && r.layout().object.configured);
    g.m.set<uint64_t>(FakeGame::MAIN + 0x4000, LIST);
    g.m.set<uint64_t>(LIST, E); g.m.set<uint64_t>(LIST + 8, F); g.m.set<uint64_t>(LIST + 16, FakeGame::P1);
    for (uint64_t e : {E, F, FakeGame::P1, FakeGame::P2}) {
        for (uint64_t o : {0x2A8, 0x2D0, 0x5D8, 0x2B0, 0x2D8, 0x298, 0x2E8}) g.m.set<uint64_t>(e + o, 0);
        for (uint64_t o : {0x30, 0x3CC, 0x5F8, 0x19C, 0x22FC, 0x2300}) g.m.set<int32_t>(e + o, 0);
        g.m.set<int32_t>(e + 0x3D8, 1000); g.m.set<int32_t>(e + 0x3DC, 1000); g.m.set<int32_t>(e + 0x5FC, 1);
        g.m.set<uint32_t>(e + 0x3A0, 0x100); g.m.set<uint32_t>(e + 0x3A8, 0x200);
        g.m.set<int32_t>(e + 0x4970, 130); g.m.set<int32_t>(e + 0x4974, 80); g.m.set<int32_t>(e + 0x4978, 40);
    }
    for (uint64_t e : {E, F}) {
        g.setChar(e, 10, 5, 0, 0);
        const uint64_t arr = 0x240000000ull + (e - E);
        for (uint64_t o : {0x50, 0x40}) g.m.set<uint64_t>(e + o, arr);
        g.m.set<int32_t>(e + 0x58, 1);
        g.m.set<float>(arr, 20.f); g.m.set<float>(arr + 4, 30.f); g.m.set<float>(arr + 8, 10.f); g.m.set<float>(arr + 12, 4.f);
        g.m.set<uint64_t>(e + 0x60, FakeGame::P1); g.m.set<uint32_t>(e + 0x68, e == E);
    }
    auto one = [&] { auto f = r.read(g.m, true); return f.entities.empty() ? CharSnapshot{} : f.entities[0]; };
    auto hits = [&](const CharSnapshot& s) { return std::count_if(s.boxes.begin(), s.boxes.end(), [](const Box& x) { return x.kind == BoxKind::Hit; }); };
    const auto plain = one();
    CHECK(plain.valid && plain.posX == 10 && plain.posY == 5 && hits(plain) == 1);
    const double px = r.read(g.m, true).players[0].snap.posX, py = r.read(g.m, true).players[0].snap.posY;
    // 位置: くっついている相手の位置を足す。中心につくものは、相手の体の高さも
    g.m.set<uint64_t>(E + 0x2A8, FakeGame::P1); CHECK(one().posX == px + 10 && one().posY == py + 5);
    g.m.set<uint64_t>(E + 0x2A8, 0); g.m.set<uint64_t>(E + 0x2D0, FakeGame::P1); g.m.set<int32_t>(FakeGame::P1 + 0x30, 1);
    CHECK(one().posX == px + 10 && one().posY == py + 5 + 130);
    g.m.set<uint32_t>(FakeGame::P1 + 0x22FC, 1); CHECK(one().posY == py + 5 + 80);
    g.m.set<uint32_t>(FakeGame::P1 + 0x22FC, 4); CHECK(one().posY == py + 5 + 40);
    g.m.set<uint32_t>(FakeGame::P1 + 0x2300, 0x1000); CHECK(one().posY == py + 5 + 105);
    g.m.set<uint64_t>(E + 0x2D0, 0); g.m.set<uint64_t>(E + 0x5D8, FakeGame::P2);
    CHECK(one().posX == 10);
    g.m.set<uint32_t>(E + 0x3A8, 0x40002200); CHECK(one().posX == r.read(g.m, true).players[1].snap.posX + 10);
    g.m.set<uint32_t>(E + 0x3A8, 0x200);
    g.m.set<uint64_t>(E + 0x2A8, E); CHECK(std::isfinite(one().posX)); g.m.set<uint64_t>(E + 0x2A8, 0);  // 輪になっていても止まる
    // 向き: たどった先のもの
    const bool right = one().facingRight;
    g.m.set<uint64_t>(E + 0x2B0, F); g.setChar(F, 0, 0, 1, 0); const bool f1 = one().facingRight; g.setChar(F, 0, 0, 0, 0); const bool f0 = one().facingRight;
    CHECK(f1 != f0 && f0 == right);
    g.m.set<uint64_t>(E + 0x2B0, 0);
    // 大きさと回転（四角の中心だけが回り、横倒しなら縦横が入れ替わる）
    const Box o = plain.boxes.back();
    g.m.set<int32_t>(E + 0x3D8, 2000); g.m.set<int32_t>(E + 0x3DC, 500);
    { const Box q = one().boxes.back(); CHECK(q.x == o.x * 2 && q.w == o.w * 2 && q.y == o.y / 2 && q.h == o.h / 2); }
    g.m.set<int32_t>(E + 0x3D8, 1000); g.m.set<int32_t>(E + 0x3DC, 1000); g.m.set<int32_t>(E + 0x3CC, 90000);
    { const Box q = one().boxes.back(); const double cx = o.x + o.w / 2, cy = -(o.y + o.h / 2);
      NEAR(q.w, o.h); NEAR(q.h, o.w); NEAR(q.x + q.w / 2, -cy); NEAR(-(q.y + q.h / 2), cx); }
    g.m.set<int32_t>(E + 0x3CC, 0);
    // 絵のずらし量: ゲームは絵にも四角にも足す（大きさを変える前）
    g.m.set<int32_t>(E + 0x17C, 120); g.m.set<int32_t>(E + 0x180, -30);
    for (const auto& c : {one()}) for (size_t i = 0; i < c.boxes.size(); ++i) CHECK(c.boxes[i].x == plain.boxes[i].x + 120 && c.boxes[i].y == plain.boxes[i].y - 30 && c.boxes[i].w == plain.boxes[i].w);
    g.m.set<int32_t>(E + 0x3D8, 2000); CHECK(one().boxes.back().x == (o.x + 120) * 2); g.m.set<int32_t>(E + 0x3D8, 1000);
    g.m.set<int32_t>(E + 0x17C, 0x7F000000); g.m.set<int32_t>(E + 0x180, 0); CHECK(one().boxes.back().x == o.x);  // 読む場所の間違い
    g.m.set<int32_t>(E + 0x17C, 0);
    // 効いていない攻撃判定は出さない。もう当てたものは印を付ける
    g.m.set<int32_t>(E + 0x5F8, 1); CHECK(hits(one()) == 1 && one().boxes.back().spent && !plain.boxes.back().spent);
    g.m.set<int32_t>(E + 0x5F8, 0);
    for (uint32_t bad : {0u, 0x600u, 0x280u, 0x4000200u}) { g.m.set<uint32_t>(E + 0x3A8, bad); CHECK(hits(one()) == 0 && !r.read(g.m, true).players[0].frame.hitboxActive); }
    g.m.set<uint32_t>(E + 0x3A8, 0x200); g.m.set<uint32_t>(E + 0x3A0, 0); CHECK(hits(one()) == 0);
    // もう当てた相手の一覧に載っていれば、当てられる回数が残っていても、その相手には当たらない
    g.m.set<uint32_t>(E + 0x3A0, 0x100); g.m.set<int32_t>(E + 0x5FC, 10); g.m.set<int32_t>(E + 0x5F8, 1);
    g.m.set<uint64_t>(E + 0x588, F); CHECK(hits(one()) == 1 && !one().boxes.back().spent);
    g.m.set<uint64_t>(E + 0x588, FakeGame::P2); CHECK(hits(one()) == 1 && one().boxes.back().spent);
    g.m.set<int32_t>(E + 0x5F8, 0); CHECK(!one().boxes.back().spent);
    g.m.set<int32_t>(E + 0x5FC, 1);
    // 喰らい判定: 当たらない間は無敵の色。引っ込んだあとの残りは出さない（+0x19C の印は、このゲームでは関係ない）
    auto hurts = [&](const CharSnapshot& c) { return std::count_if(c.boxes.begin(), c.boxes.end(), [](const Box& x) { return x.kind == BoxKind::Hurt; }); };
    g.m.set<uint32_t>(E + 0x19C, 0x80020000); CHECK(hurts(one()) == 1 && one().inv == 0);
    g.m.set<uint32_t>(E + 0x3A8, 0xA00); CHECK(hurts(one()) == 1 && one().inv == kInvAll && hits(one()) == 1);
    g.m.set<uint32_t>(E + 0x3A0, 2); CHECK(r.read(g.m, true).entities.empty());
    g.m.set<int32_t>(E + 0x19C, 0); g.m.set<uint32_t>(E + 0x3A8, 0x200); g.m.set<uint32_t>(E + 0x3A0, 0);
    // 一部の攻撃だけの無敵（鳴上の 2B の頭属性など）。0xB94: 2 = 効いている、0x40 投げ・0x80 打撃・0x100 飛び道具
    auto inv = [&](uint32_t flags, int type, int attr) {
        for (uint64_t at : {E, uint64_t(FakeGame::P1)}) { g.m.set<uint32_t>(at + 0xB94, flags); g.m.set<int32_t>(at + 0xB98, type); g.m.set<int32_t>(at + 0xBB4, attr); }
        const auto f = r.read(g.m, true);
        CHECK(f.players[0].frame.invulnerable == one().inv);  // 本人もペルソナも同じ決まり
        return static_cast<int>(one().inv);
    };
    CHECK(inv(0x1BBFC1, 0, 0) == 0 && inv(0x1BBFC1, 0, 1) == 0);
    CHECK((inv(0x1BBFC3, 0, 1) == kInvHead && inv(0x1BBFC3, 0, 2) == kInvFoot && inv(0x1BBFC3, 0, 3) == kInvChest));
    CHECK((inv(0x1BBFC3, 0, 0) == kInvAll && inv(0x1BBF83, 0, 0) == (kInvAll | kInvNotThrow)));
    CHECK(inv(0x0BBFC3, 0, 0) == kInvThrow);  // 投げだけに無敵
    CHECK((inv(0x1BBF43, 0, 0) == kInvShot && inv(0x1BBFC3, 1, 0) == kInvPoint && inv(0x1BBFC3, 1, 1) == kInvPoint));
    g.m.set<uint32_t>(FakeGame::P1 + 0x19C, 0x80000000); CHECK(inv(0x1BBFC1, 0, 0) == 0); g.m.set<uint32_t>(FakeGame::P1 + 0x19C, 0);
    g.m.set<int32_t>(FakeGame::P1 + 0xB90, 3); CHECK(r.read(g.m, true).players[0].frame.invulnerable == kInvAll); g.m.set<int32_t>(FakeGame::P1 + 0xB90, 0);
    g.m.set<int32_t>(FakeGame::P1 + 0xBA0, 1); CHECK(r.read(g.m, true).players[0].frame.invulnerable == kInvPoint); g.m.set<int32_t>(FakeGame::P1 + 0xBA0, 0);
    CHECK(invLabel(kInvHead) == "頭" && invLabel(kInvFoot) == "足" && invLabel(kInvChest) == "牽制" && invLabel(kInvShot) == "飛" && invLabel(kInvAll | kInvNotThrow) != "" && invLabel(kInvAll) == "" && invLabel(kInvPoint) == "" && invLabel(kInvAll | kInvNotThrow | kInvThrow) == "");
    // ほかが判定を借りているなら、借りているほうの印で決める
    g.m.set<uint64_t>(FakeGame::P1 + 0x2E8, E); CHECK(hits(one()) == 1 && !one().boxes.back().spent);
    g.m.set<int32_t>(FakeGame::P1 + 0x5F8, 1); CHECK(one().boxes.back().spent);
    g.m.set<uint64_t>(FakeGame::P1 + 0x2E8, 0);
}

TEST(dummy_slots_parse_and_pick) {
    std::string err;
    auto v = parseDummySlots("1:50, 2:25 ,4", &err);
    CHECK(err.empty());
    CHECK(v.size() == 3);
    if (v.size() == 3) { CHECK(v[0] == std::make_pair(1, 50)); CHECK(v[1] == std::make_pair(2, 25)); CHECK(v[2] == std::make_pair(4, 1)); }
    auto bad = parseDummySlots("6, 0:3, 2:x, 3", &err);
    CHECK(!err.empty());
    CHECK(bad.size() == 1);
    std::mt19937 rng(1);
    DummyTrigger t;
    t.slots = {{3, 1}};
    for (int i = 0; i < 20; ++i) CHECK(pickDummySlot(t, rng) == 3);
    t.chance = 0;
    CHECK(!pickDummySlot(t, rng));
    t.chance = 50;
    t.slots = {{1, 1}, {2, 3}};
    int none = 0, one = 0, two = 0;
    for (int i = 0; i < 4000; ++i) {
        auto r = pickDummySlot(t, rng);
        if (!r) ++none; else if (*r == 1) ++one; else if (*r == 2) ++two;
    }
    CHECK(none > 1700 && none < 2300);
    CHECK(two > one * 2);  // 重み 3:1
}

TEST(dummy_watcher_events) {
    DummyConfig c;
    c.wakeup.slots = {{1, 1}};
    c.guard.slots = {{2, 1}};
    c.hit.slots = {{3, 1}};
    DummyWatcher w;
    auto obs = [](bool act, bool hit, bool blk, bool wake) {
        DummyObs o; o.valid = true; o.actionable = act; o.hitstun = hit; o.blockstun = blk; o.wakeupState = wake; return o;
    };
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::None);
    for (int i = 0; i < 5; ++i) CHECK(w.step(obs(false, false, true, false), c) == DummyEvent::None);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::Guard);   // 動けるようになった瞬間
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::None);    // 続けては出さない
    for (int i = 0; i < 5; ++i) w.step(obs(false, true, false, false), c);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::Hit);
    // のけぞり → ダウン → 受け身。ダウンが優先
    for (int i = 0; i < 3; ++i) w.step(obs(false, true, false, false), c);
    for (int i = 0; i < 3; ++i) w.step(obs(false, true, false, true), c);
    for (int i = 0; i < 3; ++i) w.step(obs(false, false, false, true), c);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::Wakeup);
    // 技を出して戻っただけ（のけぞり・ガードなし）では何もしない
    for (int i = 0; i < 5; ++i) w.step(obs(false, false, false, false), c);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::None);
    // 設定の無い場面は出さない
    c.hit.slots.clear();
    for (int i = 0; i < 5; ++i) w.step(obs(false, true, false, false), c);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::None);
    // 遅らせる
    c.guard.delay = 2;
    for (int i = 0; i < 5; ++i) w.step(obs(false, false, true, false), c);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::None);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::None);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::Guard);
    // 待っている間にまた固められたら取り消す
    for (int i = 0; i < 5; ++i) w.step(obs(false, false, true, false), c);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::None);
    for (int i = 0; i < 5; ++i) CHECK(w.step(obs(false, false, true, false), c) == DummyEvent::None);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::None);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::None);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::Guard);
    // 読めなくなったら忘れる
    for (int i = 0; i < 5; ++i) w.step(obs(false, false, true, false), c);
    DummyObs bad; CHECK(w.step(bad, c) == DummyEvent::None);
    CHECK(w.step(obs(true, false, false, false), c) == DummyEvent::None);
}

TEST(integration_dummy_actions_training_only) {
    FakeGame g;
    g.ini += "\n[dummy]\nplay_state = $main+0x5000\nplay_slot = $main+0x5004\nguard_slots = 2\n"
             "wakeup_slots = 4\nstate_name = 0x100\nwakeup_states = CmnActDown, CmnActUkemi\n";
    const uint64_t ST = FakeGame::MAIN + 0x5000, SL = FakeGame::MAIN + 0x5004;
    g.m.set<int32_t>(ST, 0);
    g.m.set<int32_t>(SL, 0);
    std::vector<std::string> warn;
    Controller c = makeController(g, &warn);
    for (auto& w : warn) std::printf("  warn: %s\n", w.c_str());
    CHECK(warn.empty());
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    auto guardOnce = [&]() {
        g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 2); run(5);
        g.m.set<uint32_t>(FakeGame::P2 + 0x20, 1); g.m.set<int32_t>(FakeGame::P2 + 0x24, 0); run(1);
    };
    run(5);
    CHECK(c.perm().trainingWrites);
    // 初期値はオフ: 何も書かない
    g.m.writes = 0;
    guardOnce();
    CHECK(g.m.writes == 0);
    dummyMenuToggleOn(c);
    CHECK(c.dummyOn());
    guardOnce();
    CHECK(g.m.get<int32_t>(SL) == 1);  // メモリー2 は 0 始まりで 1
    CHECK(g.m.get<int32_t>(ST) == 3);
    CHECK(c.dummyFired() == 1);
    // 起き上がり（ステート名で判定）
    g.m.set<int32_t>(ST, 0);
    for (size_t i = 0; i < 40; ++i) g.m.set<uint8_t>(FakeGame::P2 + 0x100 + i, 0);
    const char down[] = "CmnActDownFront";
    for (size_t i = 0; i < sizeof down; ++i) g.m.set<uint8_t>(FakeGame::P2 + 0x100 + i, static_cast<uint8_t>(down[i]));
    g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 1); run(5);
    const char stand[] = "CmnActStand\0\0\0\0";
    for (size_t i = 0; i < sizeof stand; ++i) g.m.set<uint8_t>(FakeGame::P2 + 0x100 + i, static_cast<uint8_t>(stand[i]));
    g.m.set<uint32_t>(FakeGame::P2 + 0x20, 1); g.m.set<int32_t>(FakeGame::P2 + 0x24, 0); run(1);
    CHECK(g.m.get<int32_t>(SL) == 3);
    CHECK(g.m.get<int32_t>(ST) == 3);
    // 録画中（2）なら触らない
    g.m.set<int32_t>(ST, 2);
    g.m.writes = 0;
    guardOnce();
    CHECK(g.m.writes == 0);
    CHECK(g.m.get<int32_t>(ST) == 2);
    // リプレイ・オンラインでは書かない
    g.m.set<int32_t>(ST, 0);
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 6);
    run(5);
    CHECK(!c.perm().trainingWrites);
    g.m.writes = 0;
    guardOnce();
    CHECK(g.m.writes == 0);
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 9);
    run(5);
    guardOnce();
    CHECK(g.m.writes == 0);
    // writer を渡さなければ書かない
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 5);
    for (int i = 0; i < 5; ++i) { c.tick(g.m, t, 1920, 1080); t += 1.0 / 60; }
    g.m.writes = 0;
    g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 2);
    for (int i = 0; i < 5; ++i) { c.tick(g.m, t, 1920, 1080); t += 1.0 / 60; }
    g.m.set<uint32_t>(FakeGame::P2 + 0x20, 1); g.m.set<int32_t>(FakeGame::P2 + 0x24, 0);
    c.tick(g.m, t, 1920, 1080);
    CHECK(g.m.writes == 0);
}

TEST(dummy_command_parse_and_mirror) {
    std::string err;
    auto dp = parseDummyCommand("623C", &err);
    CHECK(dp && *dp == (std::vector<uint16_t>{6, 2, 3 | 0x40, 5}));
    auto a = parseDummyCommand("5a", &err);
    CHECK(a && *a == (std::vector<uint16_t>{5 | 0x10, 5}));
    // 方向が 1 つだけの技は、どのフレームでもその方向が入っている（2A が 5A にならない）
    for (auto [cmd, d] : {std::pair{"2A", 2}, {"1B", 1}, {"3C", 3}, {"6D", 6}, {"4CD", 4}, {"8A", 8}}) {
        auto one = parseDummyCommand(cmd, &err);
        CHECK(one.has_value());
        for (uint16_t v : buildCommandFrames(*one, true, 50)) CHECK((v & 0x0F) == d);
    }
    auto down = buildCommandFrames(*parseDummyCommand("2B", &err), true, 4);
    CHECK(down == (std::vector<uint16_t>{2 | 0x20, 2, 2 | 0x20, 2}));   // ボタンは押し直す
    auto fwd = buildCommandFrames(*parseDummyCommand("6A", &err), false, 2);
    CHECK(fwd == (std::vector<uint16_t>{4 | 0x10, 4}));
    auto ab = parseDummyCommand("AB", &err);
    CHECK(ab && *ab == (std::vector<uint16_t>{5 | 0x30, 5}));
    auto sd = parseDummyCommand("236236D", &err);
    CHECK(sd && sd->size() == 7 && (*sd)[5] == (6 | 0x80));
    CHECK(!parseDummyCommand("623", &err));
    CHECK(!parseDummyCommand("C623", &err));
    CHECK(!parseDummyCommand("62x3C", &err));
    CHECK(!parseDummyCommand("0C", &err));
    auto f = buildCommandFrames(*dp, false, 9);
    CHECK(f == (std::vector<uint16_t>{4, 2, 1 | 0x40, 5, 4, 2, 1 | 0x40, 5, 4}));
    auto r = buildCommandFrames(*dp, true, 5);
    CHECK(r == (std::vector<uint16_t>{6, 2, 3 | 0x40, 5, 6}));
}

TEST(dummy_director_mash) {
    DummyConfig c;
    c.playState = AddrExpr::parse("$main+0x10");
    c.playSlot = AddrExpr::parse("$main+0x14");
    c.recordData = AddrExpr::parse("$main+0x100");
    c.guard.commands = {{"623C", 1}};
    c.wakeup.slots = {{1, 1}};
    std::mt19937 rng(3);
    DummyDirector d;
    auto obs = [](bool act, bool hit, bool blk, bool wake, bool face = true, bool move = false) {
        DummyObs o; o.valid = true; o.actionable = act; o.hitstun = hit; o.blockstun = blk;
        o.wakeupState = wake; o.facingRight = face; o.moveStarted = move; return o;
    };
    CHECK(d.step(obs(true, false, false, false), c, rng).kind == DummyOrder::None);
    auto o1 = d.step(obs(false, false, true, false), c, rng);  // ガード硬直に入った瞬間から入力を流す
    CHECK(o1.kind == DummyOrder::StartMash && o1.command == "623C" && o1.event == DummyEvent::Guard);
    CHECK(d.mashing());
    CHECK(d.step(obs(false, false, true, false), c, rng).kind == DummyOrder::None);
    auto o2 = d.step(obs(false, false, true, false, false), c, rng);  // 向きが変わった
    CHECK(o2.kind == DummyOrder::StartMash && !o2.facingRight);
    auto o3 = d.step(obs(false, false, false, false, false, true), c, rng);  // 1F 目に技が出た
    CHECK(o3.kind == DummyOrder::StopMash && o3.fired);
    CHECK(!d.mashing());
    // 動ける隙間ができてから技が出た場合も止める
    d.step(obs(true, false, false, false), c, rng);
    CHECK(d.step(obs(false, false, true, false), c, rng).kind == DummyOrder::StartMash);
    CHECK(d.step(obs(true, false, false, false), c, rng).kind == DummyOrder::None);
    CHECK(d.step(obs(true, false, false, false), c, rng).kind == DummyOrder::None);
    auto o4 = d.step(obs(false, false, false, false, true, true), c, rng);
    CHECK(o4.kind == DummyOrder::StopMash && o4.fired);
    // 出ないまま 30F 過ぎたらやめる
    CHECK(d.step(obs(false, false, true, false), c, rng).kind == DummyOrder::StartMash);
    DummyOrder last;
    int n = 0;
    for (; n < 40; ++n) { last = d.step(obs(true, false, false, false), c, rng); if (last.kind != DummyOrder::None) break; }
    CHECK(last.kind == DummyOrder::StopMash && !last.fired);
    CHECK(n > 25 && n < 35);
    // のけぞりの設定は無い → 連続入力しない。ガード中にのけぞったら止める
    CHECK(d.step(obs(false, false, true, false), c, rng).kind == DummyOrder::StartMash);
    auto o5 = d.step(obs(false, true, false, false), c, rng);
    CHECK(o5.kind == DummyOrder::StopMash);
    // そのままダウン → 起き上がりはスロット 1（動けるようになった瞬間）
    CHECK(d.step(obs(false, false, false, true), c, rng).kind == DummyOrder::None);
    auto o6 = d.step(obs(true, false, false, false), c, rng);
    CHECK(o6.kind == DummyOrder::PlaySlot && o6.slot == 1 && o6.event == DummyEvent::Wakeup);
    // record_data が無ければコマンドは使わない
    c.recordData = AddrExpr{};
    d.reset();
    d.step(obs(true, false, false, false), c, rng);
    CHECK(d.step(obs(false, false, true, false), c, rng).kind == DummyOrder::None);
    CHECK(d.step(obs(true, false, false, false), c, rng).kind == DummyOrder::None);
}

TEST(integration_dummy_command_writes_and_restores) {
    FakeGame g;
    g.ini += "\n[dummy]\nplay_state = $main+0x5000\nplay_slot = $main+0x5004\nguard_commands = 236A\n"
             "state_name = 0x100\nrecord_data = $main+0x8000\nrecord_stride = 0x12D4\nrecord_frames = 2400\ncommand_slot = 5\n";
    const uint64_t ST = FakeGame::MAIN + 0x5000, SL = FakeGame::MAIN + 0x5004;
    const uint64_t REC5 = FakeGame::MAIN + 0x8000 + 4 * 0x12D4;
    g.m.set<int32_t>(ST, 0);
    g.m.set<int32_t>(SL, 0);
    for (int i = 0; i < 0x12D4; ++i) g.m.set<uint8_t>(REC5 + i, static_cast<uint8_t>(i * 7));
    for (int i = 0; i < 40; ++i) g.m.set<uint8_t>(FakeGame::P2 + 0x100 + i, 0);
    const char stand[] = "CmnActStand\0\0\0\0\0\0\0\0\0";
    for (size_t i = 0; i < sizeof stand; ++i) g.m.set<uint8_t>(FakeGame::P2 + 0x100 + i, static_cast<uint8_t>(stand[i]));
    std::vector<std::string> warn;
    Controller c = makeController(g, &warn);
    for (auto& w : warn) std::printf("  warn: %s\n", w.c_str());
    CHECK(warn.empty());
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    run(5);
    dummyMenuToggleOn(c);
    CHECK(c.dummyOn());
    g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 2);
    run(1);
    // 2P は左向き: 236A は 214A に入れ替えて書く
    CHECK(g.m.get<int32_t>(REC5 + 16) == 2399);
    CHECK(g.m.get<uint16_t>(REC5 + 20) == 2);
    CHECK(g.m.get<uint16_t>(REC5 + 22) == 1);
    CHECK(g.m.get<uint16_t>(REC5 + 24) == (4 | 0x10));
    CHECK(g.m.get<uint16_t>(REC5 + 26) == 5);
    CHECK(g.m.get<uint16_t>(REC5 + 28) == 2);
    CHECK(g.m.get<uint8_t>(REC5 + 5) == static_cast<uint8_t>(5 * 7));  // 先頭 16 バイトは元のまま
    CHECK(g.m.get<int32_t>(SL) == 4);
    CHECK(g.m.get<int32_t>(ST) == 3);
    // ゲームが再生を止めたら、もう一度始める
    g.m.set<int32_t>(ST, 0);
    run(1);
    CHECK(g.m.get<int32_t>(ST) == 3);
    // 技が出た: 止めて、録画スロットを元に戻す
    const char sp[] = "SpecialWalkA";
    for (size_t i = 0; i < sizeof sp; ++i) g.m.set<uint8_t>(FakeGame::P2 + 0x100 + i, static_cast<uint8_t>(sp[i]));
    g.m.set<int32_t>(FakeGame::P2 + 0x24, 0);
    run(1);
    CHECK(g.m.get<int32_t>(ST) == 0);
    bool same = true;
    for (int i = 0; i < 0x12D4; ++i) same &= g.m.get<uint8_t>(REC5 + i) == static_cast<uint8_t>(i * 7);
    CHECK(same);
    CHECK(c.dummyFired() == 1);
    // オフにしたら途中でも戻す
    for (size_t i = 0; i < sizeof stand; ++i) g.m.set<uint8_t>(FakeGame::P2 + 0x100 + i, static_cast<uint8_t>(stand[i]));
    g.m.set<uint32_t>(FakeGame::P2 + 0x20, 1); run(2);
    g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 2); run(1);
    CHECK(g.m.get<int32_t>(ST) == 3);
    dummyMenuToggleOn(c);
    CHECK(!c.dummyOn());
    run(1);
    CHECK(g.m.get<int32_t>(ST) == 0);
    same = true;
    for (int i = 0; i < 0x12D4; ++i) same &= g.m.get<uint8_t>(REC5 + i) == static_cast<uint8_t>(i * 7);
    CHECK(same);
    // オンラインでは書かない
    dummyMenuToggleOn(c);
    g.m.set<uint32_t>(FakeGame::P2 + 0x20, 1); g.m.set<int32_t>(FakeGame::P2 + 0x24, 0); run(2);
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 9);
    run(5);
    g.m.writes = 0;
    g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 2); run(3);
    CHECK(g.m.writes == 0);
}

// 名前で出る行動: 正しい入力を流し、出たと分かったら止める（クイックエスケープとミニジャンプは、技の動作名にならない）
TEST(integration_dummy_named_moves) {
    struct Case { const char* cmd; int press, release; const char* state; bool actionable; };
    const Case cases[] = {{"AB", 5 | 0x30, 5, "Chudan", false}, {"2AB", 2 | 0x30, 2, "Ashibarai", false}, {"CD", 5 | 0xC0, 5, "NmlAtkThrow", false},
                          {"AC", 5 | 0x50, 5, "CmnActSurinuke", false}, {"2AC", 2 | 0x50, 2, "CmnActJumpExTakeOff", false},
                          {"2AC", 2 | 0x50, 2, "CmnActJumpExUpper", true}, {"BD", 5 | 0xA0, 5, "ReversalAction", false}};
    for (const auto& k : cases) {
        FakeGame g;
        g.ini += std::string("\n[dummy]\nplay_state = $main+0x5000\nplay_slot = $main+0x5004\nguard_commands = ") + k.cmd +
                 "\nstate_name = 0x100\nrecord_data = $main+0x8000\nrecord_stride = 0x12D4\nrecord_frames = 2400\ncommand_slot = 5\n";
        const uint64_t ST = FakeGame::MAIN + 0x5000, REC5 = FakeGame::MAIN + 0x8000 + 4 * 0x12D4;
        g.m.set<int32_t>(ST, 0); g.m.set<int32_t>(ST + 4, 0);
        for (int i = 0; i < 0x12D4; ++i) g.m.set<uint8_t>(REC5 + i, 0);
        auto name = [&](const std::string& n) { for (size_t i = 0; i < 40; ++i) g.m.set<uint8_t>(FakeGame::P2 + 0x100 + i, i < n.size() ? static_cast<uint8_t>(n[i]) : 0); };
        name("CmnActStand");
        std::vector<std::string> warn;
        Controller c = makeController(g, &warn);
        double t = 0;
        auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
        run(5);
        dummyMenuToggleOn(c);
        name("CmnActMidGuardLoop"); g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 2); run(3);
        CHECK(g.m.get<int32_t>(ST) == 3 && g.m.get<uint16_t>(REC5 + 20) == k.press && g.m.get<uint16_t>(REC5 + 22) == k.release && g.m.get<uint16_t>(REC5 + 24) == k.press);
        name(k.state); g.m.set<uint32_t>(FakeGame::P2 + 0x20, k.actionable ? 1 : 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 0); run(1);
        CHECK(g.m.get<int32_t>(ST) == 0 && c.dummyFired() == 1);
    }
}
TEST(dummy_named_moves_labels) {
    CHECK(menuActionLabel("2AB") == "足払い" && menuActionLabel("AC") == "クイックエスケープ" && menuActionLabel("BD") == "逆ギレアクション");
    CHECK(menuActionLabel("CD") == "投げ" && menuActionLabel("AB") == "ボコスカアタック" && menuActionLabel("5AB") == "ボコスカアタック" && menuActionLabel("2AC") == "ミニジャンプ");
    CHECK(menuActionLabel("623C") == "623C" && menuActionLabel("2A") == "2A" && menuActionLabel("5A") == "5A" && menuActionLabel("S1") == "メモリー1" && menuActionLabel("236ACD") == "236ACD");
    DummyTrigger tr;
    tr.commands = {{"2AB", 1}, {"236A", 1}};
    CHECK(tr.describe().find("足払い:1 236A:1") == 0);
    // 左右で選べて、ini にはコマンドのまま残る（前の版の ini もそのまま読める）
    const auto& p = DummyMenu::presets();
    for (const char* k : {"AB", "2AB", "CD", "AC", "2AC", "BD"}) CHECK(std::count(p.begin(), p.end(), k) == 1 && parseDummyCommand(k, nullptr));
    DummyConfig c;
    c.wakeup.commands = {{"BD", 1}};
    bool saved = false;
    for (auto& [k, v] : DummyMenu::iniValues(c)) saved |= k == "wakeup_commands" && v == "BD:1";
    CHECK(saved);
}

TEST(dummy_menu_edit_and_save) {
    DummyConfig c;
    c.playState = AddrExpr::parse("$main+0x10");
    c.playSlot = AddrExpr::parse("$main+0x14");
    c.recordData = AddrExpr::parse("$main+0x100");
    bool on = false;
    DummyMenu m;
    CHECK(!m.handle(MenuKey::K6, c, on));  // 閉じているときは何もしない
    m.handle(MenuKey::Toggle, c, on);
    CHECK(m.open());
    CHECK(m.handle(MenuKey::K5, c, on) && on);  // 1 行目: オン・オフ
    m.handle(MenuKey::K2, c, on);              // 起き上がり 行動1
    CHECK(m.handle(MenuKey::K6, c, on));
    CHECK(c.wakeup.slots == (std::vector<std::pair<int, int>>{{1, 1}}));
    // 手入力: 6 2 3 C
    m.handle(MenuKey::K5, c, on);
    CHECK(m.editing());
    for (auto k : {MenuKey::K6, MenuKey::K2, MenuKey::K3, MenuKey::BtnC, MenuKey::K1}) m.handle(k, c, on);  // ボタンの後の方向は無視
    CHECK(m.handle(MenuKey::Enter, c, on));
    CHECK(!m.editing());
    CHECK(c.wakeup.slots.empty());
    CHECK(c.wakeup.commands == (std::vector<std::pair<std::string, int>>{{"623C", 1}}));
    // ボタンの無い入力は決定できない
    m.handle(MenuKey::K5, c, on);
    m.handle(MenuKey::K2, c, on);
    CHECK(!m.handle(MenuKey::Enter, c, on));
    CHECK(m.editing());
    m.handle(MenuKey::K0, c, on);
    CHECK(!m.editing() && m.open());
    // 行動2 にメモリー2、割合 70:30
    m.handle(MenuKey::K2, c, on);
    m.handle(MenuKey::K6, c, on); m.handle(MenuKey::K6, c, on);
    m.handle(MenuKey::K2, c, on);
    m.handle(MenuKey::K6, c, on); m.handle(MenuKey::K6, c, on);
    CHECK(c.wakeup.slots == (std::vector<std::pair<int, int>>{{2, 30}}));
    CHECK(c.wakeup.commands == (std::vector<std::pair<std::string, int>>{{"623C", 70}}));
    // 確率・遅らせる
    m.handle(MenuKey::K2, c, on);
    m.handle(MenuKey::K4, c, on);
    CHECK(c.wakeup.chance == 90);
    m.handle(MenuKey::K2, c, on);
    m.handle(MenuKey::K6, c, on); m.handle(MenuKey::K6, c, on);
    CHECK(c.wakeup.delay == 2);
    m.handle(MenuKey::K2, c, on);
    m.handle(MenuKey::K6, c, on); m.handle(MenuKey::K9, c, on);
    CHECK(c.wakeup.delay == 2 && c.wakeup.delayRandom == 11);
    CHECK(c.wakeup.describe().find("2～13F") != std::string::npos);
    auto vals = DummyMenu::iniValues(c);
    bool sawCmd = false, sawSlot = false;
    for (auto& [k, v] : vals) {
        if (k == "wakeup_commands") sawCmd = v == "623C:70";
        if (k == "wakeup_slots") sawSlot = v == "2:30";
    }
    CHECK(sawCmd && sawSlot);
    // 保存した値を読み直すと同じになる
    std::string text = "[dummy]\nwakeup_slots = 1\n";
    for (auto& [k, v] : vals) text = Ini::setValue(text, "dummy", k, v);
    auto c2 = DummyConfig::fromIni(Ini::parse(text), nullptr);
    CHECK(c2.wakeup.commands == c.wakeup.commands && c2.wakeup.slots == c.wakeup.slots);
    CHECK(c2.wakeup.chance == 90 && c2.wakeup.delay == 2);
    CHECK(!m.lines(c, on).empty());
    m.handle(MenuKey::K0, c, on);
    CHECK(!m.open());
}

TEST(dummy_menu_pad_capture) {
    DummyConfig c;
    c.playState = AddrExpr::parse("$main+0x10");
    c.playSlot = AddrExpr::parse("$main+0x14");
    c.recordData = AddrExpr::parse("$main+0x100");
    bool on = false;
    DummyMenu m;
    constexpr uint32_t UP = 1, R = 2, DN = 4, L = 8, A = 0x1000, B = 0x2000, C = 0x4000, D = 0x8000, BD = 0x20000,
                       ACD = 0x200000, START = 0x1000000, SEL = 0x2000000;
    auto feed = [&](std::initializer_list<uint32_t> gs) { bool changed = false; for (uint32_t g : gs) changed |= m.capture(g, c); return changed; };
    auto first = [&] { return c.wakeup.commands.empty() ? std::string("-") : c.wakeup.commands[0].first; };
    m.handle(MenuKey::Toggle, c, on);
    CHECK(!feed({A, 0}));                             // 入力中でなければ何もしない
    m.handle(MenuKey::Down, c, on);
    m.handle(MenuKey::Enter, c, on);
    CHECK(m.editing());
    // 入力を始めた A を押しっぱなし → 離す。これは技に数えない
    CHECK(!feed({A, A, 0}));
    CHECK(m.editing());
    // 236C: 同じ向きを何フレーム入れても 1 回
    CHECK(!feed({DN, DN, DN | R, DN | R, R, R, R | C, R | C}));
    CHECK(m.editing());                               // 離すまで決まらない
    CHECK(feed({R}));
    CHECK(!m.editing() && first() == "236C");
    // 623D（6 のあとニュートラルをはさむ）
    m.handle(MenuKey::Enter, c, on);
    CHECK(feed({0, R, 0, DN, DN | R, DN | R | D, 0}) && first() == "623D");
    // 1 フレームずれた同時押し、ボタンのあとの方向は足さない
    m.handle(MenuKey::Enter, c, on);
    CHECK(!feed({0, D, D | B, B, B | L}));
    CHECK(feed({L}) && first() == "BD");
    // 同時押しボタンと、バーストのボタン
    m.handle(MenuKey::Enter, c, on);
    CHECK(feed({0, BD, 0}) && first() == "BD");
    m.handle(MenuKey::Enter, c, on);
    CHECK(feed({0, ACD, 0}) && first() == "ACD");
    // 左・上・斜め
    m.handle(MenuKey::Enter, c, on);
    CHECK(feed({0, L, L | DN, DN, DN | R, R, R | UP, UP | A, 0}) && first() == "4123698A");
    // SELECT: 消す → もう一度でやめる。前の設定は残る
    m.handle(MenuKey::Enter, c, on);
    CHECK(!feed({0, DN, SEL, 0}));
    CHECK(m.editing());
    CHECK(!feed({START, 0, SEL}));
    CHECK(!m.editing() && first() == "4123698A" && m.open());
    // キーボード: 方向と A〜D、空で消すとやめる
    m.handle(MenuKey::Enter, c, on);
    for (auto k : {MenuKey::K2, MenuKey::K3, MenuKey::K6, MenuKey::BtnB, MenuKey::BtnA, MenuKey::BtnB}) m.handle(k, c, on);
    CHECK(m.handle(MenuKey::Enter, c, on) && first() == "236AB");
    m.handle(MenuKey::Enter, c, on);
    m.handle(MenuKey::K2, c, on);
    m.handle(MenuKey::Backspace, c, on);
    CHECK(m.editing());
    m.handle(MenuKey::Backspace, c, on);
    CHECK(!m.editing() && m.open() && first() == "236AB");
    // 前の版の「即バースト」は、くらい後のリバーサルバーストになる。メニューで何か変えたら、古い設定は消える
    auto old = [](const char* t) { return DummyConfig::fromIni(Ini::parse(std::string("[dummy]\nrecord_data = $main+0x100\nplay_state = $main+0x10\nplay_slot = $main+0x14\n") + t), nullptr); };
    auto a = old("burst_chance = 70\n");
    CHECK((a.oldBurst && a.hit.chance == 70 && a.hit.commands == (std::vector<std::pair<std::string, int>>{{"BURST", 1}})));
    auto b = old("burst_chance = 100\nhit_commands = 236A\nhit_slots = 2:3\n");
    CHECK(b.hit.commands.size() == 2 && b.hit.commands[0].first == "BURST" && b.hit.commands[0].second == 99 * 4 && b.hit.commands[1].second == 1 && b.hit.slots[0].second == 3 && b.hit.chance == 100);
    CHECK(TriggerView::from(b.hit).a == "BURST");
    auto d = old("burst_chance = 100\nhit_commands = BURST:30, 5A:70\n");  // もう移してあれば、足さない
    CHECK(d.hit.commands.size() == 2 && d.hit.commands[0].second == 30);
    auto cleared = [](const DummyConfig& x) { for (auto& [k, v] : DummyMenu::iniValues(x)) if (k == "burst_chance") return v == "0"; return false; };
    CHECK(cleared(a) && !old("").oldBurst && !cleared(old("")) && old("").hit.commands.empty());
}

TEST(menu_esc) {  // Esc は K0 として届く。1 回で閉じる。技の入力中は、文字が残っていてもやめるだけ
    DummyConfig c;
    c.playState = AddrExpr::parse("$main+0x10");
    c.playSlot = AddrExpr::parse("$main+0x14");
    c.recordData = AddrExpr::parse("$main+0x100");
    bool on = false;
    DummyMenu m;
    auto hint = [&](const char* key) { std::string v; for (auto& h : m.window(c, on).hints) if (h.key == key) v = h.text; return v; };
    m.handle(MenuKey::Toggle, c, on);
    CHECK(hint("START / Esc") == "閉じる");
    m.handle(MenuKey::Down, c, on); m.handle(MenuKey::Enter, c, on);
    CHECK(m.editing() && hint("SELECT / Esc") == "やめる" && hint("Esc").empty());
    m.handle(MenuKey::K2, c, on);
    CHECK(hint("SELECT / Backspace") == "消す" && hint("Esc") == "やめる");
    m.handle(MenuKey::K0, c, on);
    CHECK(!m.editing() && m.open() && c.wakeup.commands.empty());
    m.handle(MenuKey::K0, c, on);
    CHECK(!m.open());
}

TEST(dummy_menu_reset_row) {  // B / Backspace: 閉じずに、選んでいる行を元に戻す
    DummyConfig c;
    c.playState = AddrExpr::parse("$main+0x10");
    c.playSlot = AddrExpr::parse("$main+0x14");
    c.recordData = AddrExpr::parse("$main+0x100");
    using Cmds = std::vector<std::pair<std::string, int>>;
    c.wakeup.commands = {{"BURST", 30}, {"623C", 70}};
    c.wakeup.chance = 40; c.wakeup.delay = 5; c.wakeup.delayRandom = 7;
    c.guard.commands = {{"2AC", 1}}; c.hit.slots = {{2, 1}};
    bool on = true;
    DummyMenu m;
    auto hint = [&] { std::string v; for (auto& h : m.window(c, on).hints) if (h.key == "B / Backspace") v = h.text; return v; };
    auto back = [&] { return m.handle(MenuKey::Backspace, c, on); };
    auto down = [&] { m.handle(MenuKey::Down, c, on); };
    CHECK(!back());                                                    // 閉じているときは何もしない
    m.handle(MenuKey::Toggle, c, on);
    CHECK(hint() == "全部なしにする");
    down(); down(); down();                                            // 割合
    CHECK(hint() == "初期値に戻す" && back() && !back());
    CHECK((c.wakeup.commands == Cmds{{"BURST", 50}, {"623C", 50}}));
    down(); CHECK(back() && !back() && c.wakeup.chance == 100);
    down(); CHECK(back() && !back() && c.wakeup.delay == 0);
    down(); CHECK(back() && !back() && c.wakeup.delayRandom == 0);
    for (int i = 0; i < 4; ++i) m.handle(MenuKey::Up, c, on);          // 行動 2
    CHECK(hint() == "なしにする" && back() && !back());
    CHECK((c.wakeup.commands == Cmds{{"BURST", 1}}));
    m.handle(MenuKey::Up, c, on);                                      // 行動 1
    CHECK(back() && !back() && !c.wakeup.enabled());
    CHECK(c.guard.enabled() && c.hit.enabled());                       // ほかの場面は変えない
    m.handle(MenuKey::Up, c, on);                                      // 一番上: 全部
    CHECK(back() && !back() && !c.guard.enabled() && !c.hit.enabled() && on && m.open());
    for (auto& [k, v] : DummyMenu::iniValues(c)) if (k.find("_commands") != std::string::npos || k.find("_slots") != std::string::npos) CHECK(v.empty());
}

TEST(dummy_director_burst) {
    DummyConfig c;
    c.playState = AddrExpr::parse("$main+0x10");
    c.playSlot = AddrExpr::parse("$main+0x14");
    c.recordData = AddrExpr::parse("$main+0x100");
    c.hit.commands = {{"BURST", 1}};
    std::mt19937 rng(3);
    auto obs = [](bool act, bool hit, bool blk = false, bool wake = false, bool burst = false) {
        DummyObs o; o.valid = true; o.actionable = act; o.hitstun = hit; o.blockstun = blk; o.wakeupState = wake; o.burstState = burst; return o;
    };
    {   // 食らった最初のフレームで入力を始め、バーストが出たら止める
        DummyDirector d;
        CHECK(d.step(obs(true, false), c, rng).kind == DummyOrder::None);
        auto a = d.step(obs(false, true), c, rng);
        CHECK(a.kind == DummyOrder::StartMash && a.command == "BURST" && a.event == DummyEvent::Hit);
        CHECK(d.mashing());
        CHECK(d.step(obs(false, true), c, rng).kind == DummyOrder::None);
        auto b = d.step(obs(false, false, false, false, true), c, rng);
        CHECK(b.kind == DummyOrder::StopMash && b.fired && b.event == DummyEvent::Hit);
        CHECK(!d.mashing());
        for (int i = 0; i < 20; ++i) CHECK(d.step(obs(false, false, false, false, true), c, rng).kind == DummyOrder::None);
        CHECK(d.step(obs(true, false), c, rng).kind == DummyOrder::None);
    }
    {   // 出せないとき: 決まった時間でやめ、同じコンボでは入れ直さない。次のコンボではまた試す
        DummyDirector d;
        CHECK(d.step(obs(false, true), c, rng).kind == DummyOrder::StartMash);
        int n = 0;
        DummyOrder last;
        for (; n < 200; ++n) { last = d.step(obs(false, true), c, rng); if (last.kind != DummyOrder::None) break; }
        CHECK(last.kind == DummyOrder::StopMash && !last.fired && n == c.burstWindow);
        for (int i = 0; i < 100; ++i) CHECK(d.step(obs(false, true), c, rng).kind == DummyOrder::None);
        CHECK(d.step(obs(true, false), c, rng).kind == DummyOrder::None);
        CHECK(d.step(obs(false, true), c, rng).kind == DummyOrder::StartMash);
        // 硬直が終わったらすぐ止める（動けるときに A+C+D が残ると、別のバーストが出てしまう）
        auto e = d.step(obs(true, false), c, rng);
        CHECK(e.kind == DummyOrder::StopMash && !e.fired);
        CHECK(!d.mashing());
    }
    const std::vector<std::pair<std::string, int>> both{{"BURST", 100000000}, {"236A", 1}};  // ほぼ必ずバースト。出せないときは 236A
    {   // 紫電一閃のような、バーストできない技からのコンボ: その間は入れず、できるようになった瞬間に入れる
        auto locked = obs(false, true);
        locked.burstReady = false;
        DummyConfig h = c;
        h.hit.commands = both;
        DummyDirector d;
        CHECK(d.step(locked, h, rng).command == "236A");         // できない間は「くらい後の行動」
        for (int i = 0; i < 100; ++i) CHECK(d.step(locked, h, rng).kind == DummyOrder::None);
        CHECK(d.step(obs(false, true), h, rng).command == "BURST");
        CHECK(d.step(locked, h, rng).kind == DummyOrder::StopMash);  // 入れている途中でできなくなったら、すぐ切り替える
        CHECK(d.step(locked, h, rng).command == "236A");
        CHECK(d.step(obs(false, true), h, rng).command == "BURST");
        CHECK(d.step(obs(false, false, false, false, true), h, rng).fired);
        CHECK(d.step(obs(false, true), h, rng).command == "236A");   // 出したあとは、このコンボではもう出さない
        // 印で分からず空振りに終わっても、次の攻撃をもらったらまた試す
        auto hit = obs(false, true);
        hit.newHit = true;
        DummyDirector e;
        CHECK(e.step(hit, c, rng).command == "BURST");
        for (int i = 0; i < 30; ++i) CHECK(e.step(obs(false, true), c, rng).kind == DummyOrder::None);
        CHECK(e.step(hit, c, rng).kind == DummyOrder::None);         // 入れている間の追撃で、待つ時間を数え直す
        for (int i = 0; i < c.burstWindow - 1; ++i) CHECK(e.step(obs(false, true), c, rng).kind == DummyOrder::None);
        CHECK(e.step(obs(false, true), c, rng).kind == DummyOrder::StopMash);
        for (int i = 0; i < 50; ++i) CHECK(e.step(obs(false, true), c, rng).kind == DummyOrder::None);
        CHECK(e.step(hit, c, rng).command == "BURST");
        // 確率は 1 コンボに 1 回だけ決める（追撃のたびに引き直さない）
        DummyConfig z = c;
        z.hit.chance = 50;
        int n = 0;
        for (int i = 0; i < 400; ++i) {
            DummyDirector f;
            bool any = false;
            for (int k = 0; k < 10; ++k) any |= f.step(hit, z, rng).kind == DummyOrder::StartMash;
            n += any;
        }
        CHECK(n > 150 && n < 250);
    }
    {   // 出せなかったら「くらい後の行動」に戻る
        DummyConfig h = c;
        h.hit.commands = both;
        DummyDirector d;
        CHECK(d.step(obs(false, true), h, rng).command == "BURST");
        DummyOrder o;
        for (int i = 0; i < 60 && o.kind != DummyOrder::StopMash; ++i) o = d.step(obs(false, true), h, rng);
        auto a = d.step(obs(false, true), h, rng);
        CHECK(a.kind == DummyOrder::StartMash && a.command == "236A" && a.event == DummyEvent::Hit);
        DummyDirector d2;  // 硬直が短くて終わってしまったとき
        CHECK(d2.step(obs(false, true), h, rng).command == "BURST");
        CHECK(d2.step(obs(true, false), h, rng).kind == DummyOrder::StopMash);
        auto b = d2.step(obs(true, false), h, rng);
        CHECK(b.kind == DummyOrder::StartMash && b.command == "236A");
    }
    {   // バーストをガードされて反撃をもらったら、そのコンボの間はもう出さない。終わったらまた出す
        const auto burst = obs(false, false, false, false, true);
        for (int how = 0; how < 2; ++how) {
            DummyDirector d;
            CHECK(d.step(obs(false, true), c, rng).command == "BURST");
            CHECK(d.step(burst, c, rng).kind == DummyOrder::StopMash);
            for (int i = 0; i < 30; ++i) d.step(burst, c, rng);
            CHECK(d.step(obs(false, false), c, rng).kind == DummyOrder::None);  // 着地の硬直
            for (int i = 0; i < 200; ++i) CHECK(d.step(obs(false, true), c, rng).kind == DummyOrder::None);
            auto thrown = obs(false, true);
            thrown.thrown = true;
            CHECK(d.step(thrown, c, rng).kind == DummyOrder::None);
            CHECK(d.step(obs(false, true), c, rng).kind == DummyOrder::None);
            CHECK(!d.mashing());
            auto end = obs(how == 0, false, false, how == 1);  // 動けるようになる / 受け身を取る
            end.ukemi = how == 1;
            d.step(end, c, rng);
            CHECK(d.step(obs(false, true), c, rng).command == "BURST");
        }
        // その間も「くらい後の行動」は出す
        DummyConfig h = c;
        h.hit.commands = both;
        DummyDirector d;
        d.step(burst, h, rng);
        CHECK(d.step(obs(false, true), h, rng).command == "236A");
    }
    {   // 当たって直接 CmnActDown… になる技（C電光石火など）でも、落ちている間はバーストする
        auto fall = obs(false, true, false, true);
        fall.falling = true;
        DummyConfig w = c;
        w.wakeup.commands = {{"2A", 1}};
        DummyDirector d;
        CHECK(d.step(fall, w, rng).command == "BURST");
        CHECK(d.step(fall, w, rng).kind == DummyOrder::None);
        // 出せないまま着地したらやめて、起き上がりの行動に戻る
        CHECK(d.step(obs(false, true, false, true), w, rng).kind == DummyOrder::StopMash);
        CHECK(d.step(obs(false, true, false, true), w, rng).command == "2A");
    }
    {   // 投げられている間は C+D を入れない（投げ抜けになる）。投げが終わって食らい始めたら出す
        auto thrown = obs(false, true);
        thrown.thrown = true;
        DummyDirector d;
        CHECK(d.step(obs(true, false), c, rng).kind == DummyOrder::None);
        for (int i = 0; i < 30; ++i) CHECK(d.step(thrown, c, rng).kind == DummyOrder::None);
        CHECK(!d.mashing());
        CHECK(d.step(obs(false, true), c, rng).command == "BURST");
        // コンボの途中で投げられた: 入れていたバーストをすぐ止め、投げのあとにまた入れる
        auto s = d.step(thrown, c, rng);
        CHECK(s.kind == DummyOrder::StopMash && !s.fired && !d.mashing());
        CHECK(d.step(thrown, c, rng).kind == DummyOrder::None);
        CHECK(d.step(obs(false, true), c, rng).command == "BURST");
        // 「くらい後」の技に C+D があるときも同じ。無ければ流したままでよい
        DummyConfig h = c;
        h.hit.commands = {{"214214CD", 1}};
        DummyDirector e;
        CHECK(e.step(thrown, h, rng).kind == DummyOrder::None);
        CHECK(e.step(obs(false, true), h, rng).command == "214214CD");
        CHECK(e.step(thrown, h, rng).kind == DummyOrder::StopMash);
        CHECK(e.step(obs(false, true), h, rng).command == "214214CD");
        h.hit.commands = {{"236A", 1}};
        DummyDirector f;
        CHECK(f.step(obs(false, true), h, rng).command == "236A");
        CHECK(f.step(thrown, h, rng).kind == DummyOrder::None && f.mashing());
        // 投げ抜けしたあとの硬直ではバーストしない
        auto off = obs(false, true);
        off.threwOff = true;
        DummyDirector g;
        CHECK(g.step(off, c, rng).kind == DummyOrder::None && !g.mashing());
    }
    {   // ガード中・ダウン中は出さない。ガードのあとに食らったら出す
        DummyDirector d;
        CHECK(d.step(obs(false, false, true), c, rng).kind == DummyOrder::None);
        CHECK(d.step(obs(false, true, false, true), c, rng).kind == DummyOrder::None);
        CHECK(d.step(obs(true, false), c, rng).kind == DummyOrder::None);
        DummyConfig g = c;
        g.guard.commands = {{"623C", 1}};
        CHECK(d.step(obs(false, false, true), g, rng).command == "623C");
        CHECK(d.step(obs(false, true), g, rng).command == "BURST");
    }
    {   // 0% なら出さない、50% ならだいたい半分
        DummyConfig z = c;
        z.hit.chance = 0;
        DummyDirector d;
        CHECK(d.step(obs(false, true), z, rng).kind == DummyOrder::None);
        z.hit.chance = 50;
        int hits = 0;
        for (int i = 0; i < 400; ++i) {
            DummyDirector e;
            hits += e.step(obs(false, true), z, rng).kind == DummyOrder::StartMash;
        }
        CHECK(hits > 150 && hits < 250);
    }
}

// 行動に選ぶバースト: 同じ A+C+D が、起き上がりの動作中とガード・のけぞりの硬直の間はリバーサルバースト、そのあとはマックスバースト（シャドウ暴走）になる
TEST(dummy_burst_choice) {
    DummyConfig c;
    c.playState = AddrExpr::parse("$main+0x10");
    c.playSlot = AddrExpr::parse("$main+0x14");
    c.recordData = AddrExpr::parse("$main+0x100");
    std::mt19937 rng(3);
    const DummyObs free = [] { DummyObs o; o.valid = true; return o; }();
    auto with = [&](auto f) { DummyObs o = free; o.actionable = false; f(o); return o; };
    const auto hit = with([](DummyObs& o) { o.hitstun = o.reversal = true; }), block = with([](DummyObs& o) { o.blockstun = true; });
    const auto lie = with([](DummyObs& o) { o.wakeupState = o.reversal = true; }), rise = with([](DummyObs& o) { o.wakeupState = o.rising = o.reversal = true; });
    const auto burst = with([](DummyObs& o) { o.burstState = true; }), none = with([](DummyObs&) {});
    auto freeInv = free; freeInv.reversal = true;                       // 動けるが、投げ無敵が残っている
    {   // リバーサルバースト: 寝ている間は待ち、起き上がりの動作に入ったら入れる
        DummyConfig h = c; h.wakeup.commands = {{"BURST", 1}};
        DummyDirector d;
        for (int i = 0; i < 10; ++i) CHECK(d.step(hit, h, rng).kind == DummyOrder::None);
        for (int i = 0; i < 10; ++i) CHECK(d.step(lie, h, rng).kind == DummyOrder::None);
        auto a = d.step(rise, h, rng);
        CHECK(a.kind == DummyOrder::StartMash && a.command == "BURST" && a.event == DummyEvent::Wakeup);
        CHECK(d.step(rise, h, rng).kind == DummyOrder::None);
        auto b = d.step(burst, h, rng);
        CHECK(b.kind == DummyOrder::StopMash && b.fired);
        for (int i = 0; i < 40; ++i) CHECK(d.step(free, h, rng).kind == DummyOrder::None);
        // 遅らせる: 起き上がりの動作が始まってから 7F 後
        h.wakeup.delay = 7;
        DummyDirector e;
        e.step(lie, h, rng);
        for (int i = 0; i < 7; ++i) CHECK(e.step(rise, h, rng).kind == DummyOrder::None);
        CHECK(e.step(rise, h, rng).command == "BURST");
        // 出ないまま動けるようになったら、すぐ止める（マックスバーストに化けない）
        auto s = e.step(free, h, rng);
        CHECK(s.kind == DummyOrder::StopMash && !s.fired && !e.mashing());
        for (int i = 0; i < 60; ++i) CHECK(e.step(free, h, rng).kind == DummyOrder::None);
        // 遅らせすぎたら出さない
        h.wakeup.delay = 30;
        DummyDirector f;
        for (int i = 0; i < 16; ++i) CHECK(f.step(rise, h, rng).kind == DummyOrder::None);
        DummyOrder last;
        for (int i = 0; i < 60; ++i) { auto o = f.step(free, h, rng); CHECK(o.kind == DummyOrder::None || o.kind == DummyOrder::Skipped); if (o.kind != DummyOrder::None) last = o; }
        CHECK(last.kind == DummyOrder::Skipped && last.command == "BURST");
        // 起き上がりの動作中に出せない受け身でも、動けるようになって投げ無敵があれば入れる
        h.wakeup.delay = 0;
        auto ukemi = rise; ukemi.reversal = false;
        DummyDirector k;
        for (int i = 0; i < 10; ++i) CHECK(k.step(ukemi, h, rng).kind == DummyOrder::None);
        CHECK(k.step(freeInv, h, rng).command == "BURST");
        CHECK(k.step(free, h, rng).kind == DummyOrder::StopMash);
        // ゲージが無ければ入れない
        auto no = rise; no.burstReady = false;
        DummyDirector n;
        for (int i = 0; i < 10; ++i) CHECK(n.step(no, h, rng).kind == DummyOrder::None);
        CHECK(!n.mashing());
    }
    {   // ガード後のリバーサルバースト: ガード硬直の間に入れる。硬直が終わったら、もう入れない
        auto guard = block; guard.reversal = true;
        DummyConfig h = c; h.guard.commands = {{"BURST", 1}};
        DummyDirector d;
        auto a = d.step(guard, h, rng);
        CHECK(a.kind == DummyOrder::StartMash && a.command == "BURST" && a.event == DummyEvent::Guard);
        CHECK(d.step(burst, h, rng).fired);
        h.guard.delay = 5;
        DummyDirector e;
        for (int i = 0; i < 5; ++i) CHECK(e.step(guard, h, rng).kind == DummyOrder::None);
        CHECK(e.step(guard, h, rng).command == "BURST");
        auto s = e.step(free, h, rng);
        CHECK(s.kind == DummyOrder::StopMash && !s.fired && s.event == DummyEvent::Guard);
        DummyDirector f;                                              // 硬直より長く遅らせたら出さない
        for (int i = 0; i < 3; ++i) f.step(guard, h, rng);
        for (int i = 0; i < 40; ++i) CHECK(f.step(free, h, rng).kind != DummyOrder::StartMash);
        DummyDirector g;                                              // のけぞり中・ダウン中には入れない
        for (int i = 0; i < 20; ++i) CHECK(g.step(hit, h, rng).kind == DummyOrder::None && g.step(lie, h, rng).kind == DummyOrder::None);
    }
    {   // くらい後のリバーサルバーストを遅らせる: 食らってから 7F 後。のけぞりが先に終わったら出さない
        DummyConfig h = c; h.hit.commands = {{"BURST", 1}}; h.hit.delay = 7;
        DummyDirector d;
        for (int i = 0; i < 7; ++i) CHECK(d.step(hit, h, rng).kind == DummyOrder::None);
        CHECK(d.step(hit, h, rng).command == "BURST" && d.step(burst, h, rng).fired);
        for (int i = 0; i < 40; ++i) CHECK(d.step(free, h, rng).kind == DummyOrder::None);
        DummyDirector f;
        for (int i = 0; i < 5; ++i) f.step(hit, h, rng);
        auto s = f.step(free, h, rng);
        CHECK(s.kind == DummyOrder::Skipped && s.command == "BURST");
        for (int i = 0; i < 40; ++i) CHECK(f.step(free, h, rng).kind == DummyOrder::None);
    }
    {   // マックスバースト: のけぞり・ガード・ダウン・投げ無敵の間は何も入れず、全部終わった瞬間に入れる
        DummyConfig h = c;
        h.hit.commands = h.guard.commands = h.wakeup.commands = {{"ACD", 1}};
        struct { DummyObs o; DummyEvent e; } cases[] = {{hit, DummyEvent::Hit}, {block, DummyEvent::Guard}, {rise, DummyEvent::Wakeup}};
        for (auto& k : cases) {
            DummyDirector d;
            for (int i = 0; i < 20; ++i) CHECK(d.step(k.o, h, rng).kind == DummyOrder::None);
            for (int i = 0; i < 3; ++i) CHECK(d.step(none, h, rng).kind == DummyOrder::None);  // 印は消えたが、まだ動けない
            for (int i = 0; i < 5; ++i) CHECK(d.step(freeInv, h, rng).kind == DummyOrder::None);
            auto a = d.step(free, h, rng);
            CHECK(a.kind == DummyOrder::StartMash && a.command == "ACD" && a.event == k.e);
            auto b = d.step(burst, h, rng);
            CHECK(b.kind == DummyOrder::StopMash && b.fired && b.event == k.e);
            CHECK(d.step(free, h, rng).kind == DummyOrder::None);
        }
        DummyDirector d;                                              // 入れている間に食らったら、すぐ止める
        d.step(hit, h, rng);
        CHECK(d.step(free, h, rng).kind == DummyOrder::StartMash && d.step(hit, h, rng).kind == DummyOrder::StopMash);
        DummyDirector w;                                              // 投げ無敵を待っている間に食らったら、その硬直で決め直す
        w.step(rise, h, rng);
        CHECK(w.step(freeInv, h, rng).kind == DummyOrder::None && w.step(hit, h, rng).kind == DummyOrder::None);
        CHECK(w.step(free, h, rng).event == DummyEvent::Hit);
        DummyDirector e;                                              // ゲージが無ければ入れない（クイックエスケープに化ける）
        auto no = free; no.burstReady = false;
        e.step(hit, h, rng);
        auto s = e.step(no, h, rng);
        CHECK(s.kind == DummyOrder::Skipped && s.command == "ACD" && !e.mashing());
        h.hit.delay = 5;
        DummyDirector f;
        f.step(hit, h, rng);
        for (int i = 0; i < 5; ++i) CHECK(f.step(free, h, rng).kind == DummyOrder::None);
        CHECK(f.step(free, h, rng).command == "ACD");
    }
    {   // 起き上がりで 2 つを半分ずつ
        DummyConfig h = c; h.wakeup.commands = {{"BURST", 1}, {"ACD", 1}};
        int blue = 0, gold = 0;
        for (int i = 0; i < 400; ++i) {
            DummyDirector d;
            if (d.step(rise, h, rng).command == "BURST") { ++blue; continue; }
            d.step(rise, h, rng);
            gold += d.step(free, h, rng).command == "ACD";
        }
        CHECK(blue > 150 && blue < 250 && blue + gold == 400);
    }
    // 名前と設定
    CHECK(menuActionLabel("BURST") == "リバーサルバースト" && menuActionLabel("ACD") == "マックスバースト" && menuActionLabel("ACD", true) == "シャドウ暴走" && menuActionLabel("BURST", true) == "リバーサルバースト");
    CHECK(parseDummyCommand("BURST", nullptr) == parseDummyCommand("ACD", nullptr) && dummyIsMaxBurst("5ACD") && !dummyIsMaxBurst("236ACD") && !dummyIsMaxBurst("AC"));
    const auto& p = DummyMenu::presets();
    CHECK(std::count(p.begin(), p.end(), "ACD") == 1 && std::count(p.begin(), p.end(), "BURST") == 1);
    std::vector<std::string> warn;
    auto i = DummyConfig::fromIni(Ini::parse("[dummy]\nwakeup_commands = BURST:70, ACD:30\nguard_commands = BURST\nhit_commands = BURST\nrecord_data = $main+0x100\nplay_state = $main+0x10\nplay_slot = $main+0x14\n"), &warn);
    CHECK(i.wakeup.commands.size() == 2 && i.guard.commands.size() == 1 && i.hit.commands.size() == 1 && warn.empty() && i.usesBurst() && !c.usesBurst());
    bool saved = false;
    for (auto& [k, v] : DummyMenu::iniValues(i)) saved |= k == "wakeup_commands" && v == "BURST:70, ACD:30";
    CHECK(saved);
    // のけぞり中だけの印は、動けるようになってからは見ない
    FakeMemory m;
    m.set<int32_t>(0x210000960ull, 1);
    auto l = DummyConfig::fromIni(Ini::parse("[dummy]\nburst_lock_hit = 0x960:i32!=0\n"), nullptr);
    CHECK(!l.burstReady(m, 0x210000000ull) && l.burstReady(m, 0x210000000ull, false));
    warn.clear();
    const auto def = DummyConfig::fromIni(defaultIni(), &warn);
    CHECK(warn.empty() && def.burstLocksHit.size() == 2 && def.burstLocks.size() == 7 && def.burstReversal.size() == 5);
}

TEST(dummy_burst_ready) {
    std::vector<std::string> warn;
    DummyConfig c = DummyConfig::fromIni(Ini::parse("[dummy]\nburst_gauge = $main+0x100\nburst_lock = 0x960:i32!=0, 0x290->0x608:i32>2, 0x280->0x30:u32&0x12\n"), &warn);
    CHECK(warn.empty() && c.burstLocks.size() == 3);
    FakeMemory m;
    const uint64_t P = 0x210000000ull, Q = 0x211000000ull;
    CHECK(c.burstReady(m, P));                         // 何も読めなければ「できる」（出なければあきらめる側に任せる）
    m.set<int32_t>(FakeGame::MAIN + 0x100, 0); m.set<int32_t>(FakeGame::MAIN + 0x104, 1000000);
    m.set<int32_t>(P + 0x960, 0); m.set<uint64_t>(P + 0x290, Q); m.set<uint64_t>(P + 0x280, P);
    m.set<int32_t>(Q + 0x608, 2); m.set<uint32_t>(P + 0x30, 0x1);
    CHECK(c.burstReady(m, P));
    m.set<int32_t>(FakeGame::MAIN + 0x104, 999999); CHECK(!c.burstReady(m, P));  // 2P のゲージを見る
    m.set<int32_t>(FakeGame::MAIN + 0x104, 1000000);
    m.set<int32_t>(P + 0x960, 1); CHECK(!c.burstReady(m, P)); m.set<int32_t>(P + 0x960, 0);
    m.set<int32_t>(Q + 0x608, 3); CHECK(!c.burstReady(m, P)); m.set<int32_t>(Q + 0x608, 0);
    m.set<uint32_t>(P + 0x30, 0x10); CHECK(!c.burstReady(m, P)); m.set<uint32_t>(P + 0x30, 0);
    CHECK(c.burstReady(m, P));
    c = DummyConfig::fromIni(Ini::parse("[dummy]\nburst_lock = 0x960, abc->0x1:i32\n"), &warn);
    CHECK(warn.size() == 2 && c.burstLocks.empty());
}

TEST(integration_dummy_max_burst) {
    for (const char* state : {"CmnActBurst", "CmnActHeatUp"}) {  // マックスバースト / シャドウ暴走
        FakeGame g;
        g.ini += "\n[dummy]\nplay_state = $main+0x5000\nplay_slot = $main+0x5004\nhit_commands = ACD\nstart_on = true\nburst_gauge = $main+0x100\nburst_reversal = 0x60:i32>0\n"
                 "state_name = 0x100\nrecord_data = $main+0x8000\nrecord_stride = 0x12D4\nrecord_frames = 2400\ncommand_slot = 5\n";
        const uint64_t ST = FakeGame::MAIN + 0x5000, REC5 = FakeGame::MAIN + 0x8000 + 4 * 0x12D4;
        g.m.set<int32_t>(ST, 0); g.m.set<int32_t>(ST + 4, 0);
        g.m.set<int32_t>(FakeGame::MAIN + 0x104, 1000000);
        for (int i = 0; i < 0x12D4; ++i) g.m.set<uint8_t>(REC5 + i, 0);
        auto name = [&](const std::string& n) { for (size_t i = 0; i < 40; ++i) g.m.set<uint8_t>(FakeGame::P2 + 0x100 + i, i < n.size() ? static_cast<uint8_t>(n[i]) : 0); };
        auto hit = [&](bool on) { name(on ? "CmnActDamage" : "CmnActStand"); g.m.set<uint32_t>(FakeGame::P2 + 0x20, on ? 0 : 1); g.m.set<int32_t>(FakeGame::P2 + 0x24, on ? 1 : 0); };
        g.m.set<int32_t>(FakeGame::P2 + 0x60, 0);
        hit(false);
        std::vector<std::string> warn;
        Controller c = makeController(g, &warn);
        CHECK(warn.empty());
        double t = 0;
        auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
        run(5);
        hit(true); run(10);
        CHECK(g.m.get<int32_t>(ST) == 0);                 // のけぞっている間は入れない
        g.m.set<int32_t>(FakeGame::P2 + 0x60, 3); hit(false); run(4);
        CHECK(g.m.get<int32_t>(ST) == 0);                 // 投げ無敵が残っている間も入れない
        g.m.set<int32_t>(FakeGame::P2 + 0x60, 0); run(1);
        CHECK(g.m.get<int32_t>(ST) == 3 && g.m.get<uint16_t>(REC5 + 20) == (5 | 0xD0));
        name(state); g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); run(1);
        CHECK(g.m.get<int32_t>(ST) == 0 && c.dummyFired() == 1);
        g.m.set<int32_t>(FakeGame::MAIN + 0x104, 0);      // 使ったのでゲージが無い
        hit(false); run(3); hit(true); run(5); hit(false); run(5);
        CHECK(g.m.get<int32_t>(ST) == 0 && c.dummyFired() == 1);
    }
}

TEST(integration_dummy_reversal_burst) {
    FakeGame g;
    g.ini += "\n[dummy]\nplay_state = $main+0x5000\nplay_slot = $main+0x5004\nwakeup_commands = BURST\nstart_on = true\nburst_reversal = 0x60:i32>0\n"
             "state_name = 0x100\nrecord_data = $main+0x8000\nrecord_stride = 0x12D4\nrecord_frames = 2400\ncommand_slot = 5\n";
    const uint64_t ST = FakeGame::MAIN + 0x5000, REC5 = FakeGame::MAIN + 0x8000 + 4 * 0x12D4;
    g.m.set<int32_t>(ST, 0); g.m.set<int32_t>(ST + 4, 0);
    for (int i = 0; i < 0x12D4; ++i) g.m.set<uint8_t>(REC5 + i, 0);
    auto state = [&](const std::string& n, bool act, int inv) {
        for (size_t i = 0; i < 40; ++i) g.m.set<uint8_t>(FakeGame::P2 + 0x100 + i, i < n.size() ? static_cast<uint8_t>(n[i]) : 0);
        g.m.set<uint32_t>(FakeGame::P2 + 0x20, act ? 1 : 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 0); g.m.set<int32_t>(FakeGame::P2 + 0x60, inv);
    };
    state("CmnActStand", true, 0);
    std::vector<std::string> warn;
    Controller c = makeController(g, &warn);
    CHECK(warn.empty());
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    run(5);
    state("CmnActDownSleep", false, 1); run(10);
    CHECK(g.m.get<int32_t>(ST) == 0);
    state("CmnActDownGetUp", false, 1); run(1);
    CHECK(g.m.get<int32_t>(ST) == 3 && g.m.get<uint16_t>(REC5 + 20) == (5 | 0xD0));
    state("CmnActBurst", false, 0); run(1);
    CHECK(g.m.get<int32_t>(ST) == 0 && c.dummyFired() == 1);
}

TEST(integration_dummy_burst) {
    FakeGame g;
    g.ini += "\n[dummy]\nplay_state = $main+0x5000\nplay_slot = $main+0x5004\nhit_commands = BURST\nstart_on = true\n"
             "state_name = 0x100\nrecord_data = $main+0x8000\nrecord_stride = 0x12D4\nrecord_frames = 2400\ncommand_slot = 5\n";
    const uint64_t ST = FakeGame::MAIN + 0x5000, SL = FakeGame::MAIN + 0x5004, REC5 = FakeGame::MAIN + 0x8000 + 4 * 0x12D4;
    g.m.set<int32_t>(ST, 0);
    g.m.set<int32_t>(SL, 0);
    for (int i = 0; i < 0x12D4; ++i) g.m.set<uint8_t>(REC5 + i, static_cast<uint8_t>(i * 7));
    auto name = [&](const char* s) { for (size_t i = 0; i < 40; ++i) g.m.set<uint8_t>(FakeGame::P2 + 0x100 + i, i < std::strlen(s) ? static_cast<uint8_t>(s[i]) : 0); };
    auto restored = [&] { bool same = true; for (int i = 0; i < 0x12D4; ++i) same &= g.m.get<uint8_t>(REC5 + i) == static_cast<uint8_t>(i * 7); return same; };
    name("CmnActStand");
    std::vector<std::string> warn;
    Controller c = makeController(g, &warn);
    CHECK(warn.empty());
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    run(5);
    CHECK(c.dummyOn() && restored());
    name("CmnActDamage");
    g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 1);
    run(1);
    CHECK(g.m.get<uint16_t>(REC5 + 20) == (5 | 0x10 | 0x40 | 0x80));  // A+C+D
    CHECK(g.m.get<uint16_t>(REC5 + 22) == 5);
    CHECK(g.m.get<int32_t>(ST) == 3 && g.m.get<int32_t>(SL) == 4);
    name("CmnActBurst");
    g.m.set<int32_t>(FakeGame::P2 + 0x24, 0);
    run(1);
    CHECK(g.m.get<int32_t>(ST) == 0 && restored());
    CHECK(c.dummyFired() == 1);
    // 流している途中で設定を読み直しても、録画は元に戻る
    name("CmnActStand"); g.m.set<uint32_t>(FakeGame::P2 + 0x20, 1); run(2);
    name("CmnActDamage"); g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 1); run(1);
    CHECK(g.m.get<int32_t>(ST) == 3 && !restored());
    c.releaseDummy(g.m, &g.m);
    CHECK(g.m.get<int32_t>(ST) == 0 && restored());
    // 投げられている間（CmnActLockWait）は何も流さない。投げが終わって食らい始めたら流す
    name("CmnActStand"); g.m.set<uint32_t>(FakeGame::P2 + 0x20, 1); g.m.set<int32_t>(FakeGame::P2 + 0x24, 0); run(2);
    name("CmnActLockWait"); g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 1); run(3);
    CHECK(g.m.get<int32_t>(ST) == 0 && restored());
    name("CmnActBlowOff"); run(1);
    CHECK(g.m.get<int32_t>(ST) == 3 && g.m.get<uint16_t>(REC5 + 20) == (5 | 0x10 | 0x40 | 0x80));
    name("CmnActLockWait"); run(1);
    CHECK(g.m.get<int32_t>(ST) == 0 && restored());
    // 当たって直接 CmnActDownFront になる技: 落ちている間は流し、寝たら流さない
    auto stand = [&] { name("CmnActStand"); g.m.set<uint32_t>(FakeGame::P2 + 0x20, 1); g.m.set<int32_t>(FakeGame::P2 + 0x24, 0); run(2);
                       g.m.set<uint32_t>(FakeGame::P2 + 0x20, 0); g.m.set<int32_t>(FakeGame::P2 + 0x24, 1); };
    stand(); name("CmnActDownFront"); run(1);
    CHECK(g.m.get<int32_t>(ST) == 3 && g.m.get<uint16_t>(REC5 + 20) == (5 | 0x10 | 0x40 | 0x80));
    stand(); run(1); stand(); name("CmnActDownSleep"); run(1);
    CHECK(g.m.get<int32_t>(ST) == 0 && restored());
}

TEST(menu_switch_with_pad) {
    FakeGame g;
    g.ini += "\n[dummy]\nplay_state = $main+0x5000\nplay_slot = $main+0x5004\nrecord_data = $main+0x8000\n";
    Controller c = makeController(g, nullptr);
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    run(5);
    c.onAction(Action::ToggleDummy);
    CHECK(c.menuOpen());
    c.onMenuKey(MenuKey::Backspace);
    CHECK(c.menuOpen());                              // B では閉じない（行動を戻すボタン）
    c.onMenuKey(MenuKey::K0);
    CHECK(!c.menuOpen());
    c.switchMenu(g.m);                                // 最後に使ったのはダミーの行動
    CHECK(c.menuOpen() && !c.scene().menuOpen());
    c.onMenuKey(MenuKey::Down);
    c.onMenuKey(MenuKey::Enter);
    CHECK(c.menuEditing());
    for (uint32_t b : {0x1000u, 0u, 4u, 6u, 2u, 0x4000u, 0u}) c.onMenuPad(b);
    CHECK(!c.menuEditing() && c.menuOpen());
    CHECK(c.dummyConfig().wakeup.commands == (std::vector<std::pair<std::string, int>>{{"236C", 1}}));
    CHECK(!c.takeDummyIni().empty());
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 9);     // オンラインでは開かない
    run(5);
    CHECK(!c.menuOpen());
    c.switchMenu(g.m);
    CHECK(!c.menuOpen() && !c.scene().menuOpen());
}

TEST(integration_dummy_menu_only_offline) {
    FakeGame g;
    g.ini += "\n[dummy]\nplay_state = $main+0x5000\nplay_slot = $main+0x5004\nrecord_data = $main+0x8000\n";
    Controller c = makeController(g, nullptr);
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 9);  // オンライン
    run(5);
    c.onAction(Action::ToggleDummy);
    CHECK(!c.menuOpen());
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 5);
    run(5);
    c.onAction(Action::ToggleDummy);
    CHECK(c.menuOpen());
    CHECK(c.onMenuKey(MenuKey::K2));
    CHECK(c.onMenuKey(MenuKey::K6));
    auto vals = c.takeDummyIni();
    CHECK(!vals.empty());
    CHECK(c.takeDummyIni().empty());
    CHECK(c.dummyConfig().wakeup.slots.size() == 1);
    // オンラインになったら閉じる
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 9);
    run(2);
    CHECK(!c.menuOpen());
    CHECK(!c.onMenuKey(MenuKey::K6));
}

TEST(shipped_ini_is_clean_and_safe) {
    // 全部の項目の見本: 警告が無いこと、何も設定していない状態では判定などが出ないこと
    std::string text;
    for (const char* path : {P4IM_SOURCE_DIR "/tools/p4u2im.reference.ini"}) {
        if (FILE* f = std::fopen(path, "rb")) {
            char buf[4096];
            size_t n;
            while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
            std::fclose(f);
            break;
        }
    }
    CHECK(!text.empty());
    auto ini = Ini::parse(text);
    std::vector<std::string> warn;
    auto layout = GameLayout::fromIni(ini, &warn);
    auto s = Settings::fromIni(ini, &warn);
    for (auto& w : warn) std::printf("  warn: %s\n", w.c_str());
    CHECK(warn.empty());
    CHECK(s.online.configured() && s.online.ping.valid && s.online.pending.valid && s.online.log);
    CHECK(s.gate.overlayAllowed.size() == 3);
    Controller c(s, layout);
    FakeMemory m;
    for (int i = 0; i < 100; ++i) c.tick(m, i / 60.0, 1920, 1080);
    CHECK(!c.perm().overlay && !c.perm().trainingWrites);
    CHECK(c.rects().empty());
    CHECK(!c.panelLines().empty());
}

// ---------------------------------------------------------------- 対戦カードのスキップ・キャラ変更
namespace {
constexpr uint64_t G = 0x140D0DDF0ull, N = 0x1409153E0ull, V = 0x141490960ull;
SceneConfig sceneCfg() {
    return SceneConfig::fromIni(Ini::parse(
        "[scene]\nvs_skip=true\nvs_skip_modes=0,3,4,9\nchar_change=true\nchar_color_max=10\n"
        "info=$main+0xD0DDF0\nnet=$main+0x9153E0\nvs_ctr=$main+0x1490960\ntasks=$main+0xD0EF58\nload_task_vtable=0x599250\nselect=$main+0xEC1BC0\n[bgm_names]\n68=テスト曲\n"));
}
void sceneMem(FakeMemory& m, int mode, int load) {
    m.set<int32_t>(G + 0x94, 12);
    m.set<int32_t>(G + 0x8C, 2); m.set<int32_t>(G + 0x90, mode); m.set<int32_t>(G + 0xBD0, 0); m.set<int32_t>(G + 0x4A8, 12); m.set<int32_t>(G + 0x4AC, 32);
    m.set<int32_t>(N + 0x2D4, 0);
    m.set<int32_t>(V + 8, 0); m.set<int32_t>(V + 0x190, 0);
    m.set<uint64_t>(0x140D0EF58ull, 0x500000000ull); m.set<uint64_t>(0x500000008ull, 0x500001000ull);
    m.set<uint64_t>(0x500001018ull, 0x500002000ull);
    m.set<uint64_t>(0x500002000ull, 0x140111111ull); m.set<uint64_t>(0x500002008ull, 0x500010000ull);
    m.set<uint64_t>(0x500010000ull, 0x140599250ull); m.set<uint64_t>(0x500010008ull, 0);
    m.set<int32_t>(0x500010000ull + 0x79AC, load); m.set<int32_t>(0x500010000ull + 0x79B4, 0);
    for (int p = 0; p < 2; ++p) for (int o = 0; o < 0x28; o += 4) m.set<int32_t>(G + 0x454 + p * 0x28 + o, 0);
}
void vsFrames(SceneControl& s, FakeMemory& m, int n, int pressAt = -1) {
    for (int i = 0; i < n; ++i) { m.set<int32_t>(V + 8, m.get<int32_t>(V + 8) + 1); s.tick(m, &m, i == pressAt); }
}
Permissions trainingPerm() { Permissions p; p.category = ModeCategory::Training; p.overlay = p.trainingWrites = true; return p; }
}  // namespace

TEST(vs_skip_waits_for_load) {
    FakeMemory m; sceneMem(m, 0, 2);
    SceneControl s(sceneCfg());
    vsFrames(s, m, 20, 5);
    CHECK(m.get<int32_t>(V + 0x190) == 0);            // 読み込み中は飛ばさない
    m.set<int32_t>(0x500010000ull + 0x79B4, 1);
    vsFrames(s, m, 5);
    CHECK(m.get<int32_t>(V + 0x190) == 0);            // まだ片方だけ
    m.set<int32_t>(0x500010000ull + 0x79B4, 3);
    vsFrames(s, m, 2);
    CHECK(m.get<int32_t>(V + 0x190) == 0x1000);       // 先に押したボタンを覚えている
    CHECK(s.skipped() == 1);
}
TEST(vs_skip_press_in_training) {
    FakeMemory m; sceneMem(m, 9, 3);
    SceneControl s(SceneConfig::fromIni(Ini::parse("[scene]\nvs_skip=true\nvs_skip_modes=9\nvs_skip_auto_modes =\n"
        "info=$main+0xD0DDF0\nnet=$main+0x9153E0\nvs_ctr=$main+0x1490960\ntasks=$main+0xD0EF58\nload_task_vtable=0x599250\n")));
    vsFrames(s, m, 50);
    CHECK(m.writes == 0);                             // 押すまで飛ばない
    vsFrames(s, m, 3, 0);
    CHECK(m.get<int32_t>(V + 0x190) == 0x1000);
}
TEST(menu_window_model) {
    FakeMemory m; sceneMem(m, 9, 3);
    m.set<int32_t>(G + 0x47C, 16);                    // 2P = 皆月 翔（シャドウもペルソナも無い）
    SceneControl s(sceneCfg());
    CHECK(s.openMenu(m, trainingPerm()));
    auto selected = [](const UiWindow& w) { int n = 0, at = -1, i = 0; for (auto& r : w.rows) { if (r.kind == UiRow::Kind::Field || r.kind == UiRow::Kind::Button) { if (r.selected) { ++n; at = i; } ++i; } } return n == 1 ? at : -100; };
    for (int i = 0; i < 13; ++i) { CHECK(selected(s.menuWindow()) == i); s.onKey(MenuKey::Down); }
    CHECK(selected(s.menuWindow()) == 0);             // 1 周して戻る
    int off = 0;
    for (auto& r : s.menuWindow().rows) if (!r.enabled) ++off;
    CHECK(off == 2);
    DummyConfig c; bool on = false; DummyMenu d;
    d.handle(MenuKey::Toggle, c, on);
    for (int i = 0; i < 19; ++i) { CHECK(selected(d.window(c, on)) == i); d.handle(MenuKey::Down, c, on); }
    CHECK(selected(d.window(c, on)) == 0);
}
TEST(char_menu_keeps_choice_while_switching) {
    FakeMemory m; sceneMem(m, 9, 3);
    SceneControl s(sceneCfg());
    CHECK(s.openMenu(m, trainingPerm()));
    s.onKey(MenuKey::Down); s.onKey(MenuKey::Down); s.onKey(MenuKey::Right);
    auto rows = [&] { std::string r; for (auto& x : s.menuWindow().rows) r += x.label + "=" + x.value + (x.selected ? "*;" : ";"); return r; };
    const std::string before = rows();
    s.hideMenu();
    CHECK(!s.menuOpen());
    CHECK(s.openMenu(m, trainingPerm()) && rows() == before);  // 選びかけのまま
    s.closeMenu();
    CHECK(s.openMenu(m, trainingPerm()) && rows() != before);  // 閉じたら今の試合の内容から
}
TEST(bgm_official_names) {
    CHECK(bgmName(52) == "Pink Sniper" && bgmNote(52) == "岳羽 ゆかり");
    CHECK(bgmName(46) == "Reach Out To The Truth" && bgmNote(46) == "P4 同キャラ");
    CHECK(bgmName(54) == "Blood Red Moon" && bgmNote(54) == "ミナヅキ ショウ");
    CHECK(bgmName(55) == "The Joker" && bgmNote(55) == "皆月 翔");
    CHECK(bgmName(123) == "Time To Make History" && bgmNote(123).empty());
    // 選択画面に出る曲には全部、正式名称がある
    for (int i = 0; i < 157; ++i) {
        const bool listed = i <= 1 || i == 13 || i == 14 || i == 23 || (i >= 32 && i <= 48) || i == 50 || (i >= 52 && i <= 94) || i >= 103;
        if (listed) CHECK(bgmName(i).rfind("BGM ", 0) != 0);
    }
    CHECK(bgmName(5) == "BGM 5");
}
TEST(menu_preview_follows_selection) {
    FakeMemory m; sceneMem(m, 9, 3);
    m.set<int32_t>(G + 0x47C, 16);
    SceneControl s(sceneCfg());
    CHECK(s.openMenu(m, trainingPerm()));
    CHECK(s.menuWindow().preview.tag == "1P" && s.menuWindow().preview.chara == s.pick(0).chara);
    s.onKey(MenuKey::Up); s.onKey(MenuKey::Up); s.onKey(MenuKey::Up);   // 決定 → 曲 → ステージ
    CHECK(s.menuWindow().preview.tag == "1P");                       // ステージと曲の行では変わらない
    s.onKey(MenuKey::Up);                                              // 2P のメガネ
    auto v = s.menuWindow().preview;
    CHECK(v.tag == "2P" && v.chara == 16 && v.persona == -1);          // 皆月 翔にペルソナは無い
    s.onKey(MenuKey::Right);
    CHECK(s.menuWindow().preview.glasses == v.glasses + 1);
    CHECK(s.menuWindow().preview.stage == s.stage());
}
TEST(preview_palette_mix) {
    std::string b;
    auto put = [&](uint32_t v, int n) { for (int i = 0; i < n; ++i) b.push_back(static_cast<char>(v >> (8 * i))); };
    put(0x56503450, 4); put(1, 4); put(1, 4); put(1, 4);
    put(3, 2); put(1, 2); b += std::string("\0\1\2", 3);              // 素顔: 透明・体・シャドウの番号
    put(3, 2); put(1, 2); b += std::string("\3\1\2", 3);              // メガネあり（3 = メガネの番号）
    put(1, 2); put(1, 2); b += "\1";
    b += "\1\3"; b += "\1\2";
    for (int kind = 0; kind < 2; ++kind) for (int set = 0; set < 32; ++set) for (int i = 0; i < 256; ++i) put(static_cast<uint32_t>(kind << 16 | set << 8 | i), 4);
    put(12, 2); put(1, 2); put(1, 2); put(0x00112233, 4);
    PreviewData d;
    CHECK(d.load(b));
    auto p = d.body(0, 5, -1, false);
    CHECK(p.w == 3 && p.px[0] == 0 && p.px[1] == 0xFF000501 && p.px[2] == 0xFF000502);
    p = d.body(0, 5, 9, true);
    CHECK(p.px[0] == 0xFF000903 && p.px[1] == 0xFF000501 && p.px[2] == 0xFF001F02);  // メガネの色・体の色・シャドウの色
    int fx = -1, fy = -1;
    CHECK(d.face(0, &fx, &fy) && fx == 0 && fy == 0 && !d.face(1, &fx, &fy));
    CHECK(d.persona(0, 7).px[0] == 0xFF010701);
    CHECK(d.stage(12).px[0] == 0xFF112233 && !d.stage(13));
    CHECK(!d.body(1, 0, 0, false) && !d.body(0, 32, 0, false) && !d.body(0, 0, 32, false) && !d.body(-1, 0, 0, false));
    CHECK(!PreviewData().load(b + "x") && !PreviewData().load(b.substr(0, b.size() - 1)) && !PreviewData().load(b.substr(0, 40)) && !PreviewData().load(""));
}
TEST(arcade_stick_menu_buttons) {
    CHECK(gameBitsToPad(0) == 0);
    CHECK(gameBitsToPad(0x1) == 0x1 && gameBitsToPad(0x4) == 0x2);   // 上・下
    CHECK(gameBitsToPad(0x8) == 0x4 && gameBitsToPad(0x2) == 0x8);   // 左・右
    CHECK(gameBitsToPad(0x1000) == 0x1000 && gameBitsToPad(0x2000) == 0x2000);
    CHECK(gameBitsToPad(0xC000) == 0x0300 && gameBitsToPad(0x2000000) == 0x20);
    CHECK(gameBitsToPad(0x1000000) == 0x10);                         // START = 閉じる
}
TEST(vs_skip_arcade_stick) {
    FakeMemory m; sceneMem(m, 9, 3);
    constexpr uint64_t P = 0x500020000ull, D = 0x500030000ull;
    m.set<uint64_t>(0x500000060ull + 8, P); m.set<uint64_t>(P + 0x38, D); m.set<uint32_t>(D + 0x18, 0x2000);
    SceneControl s(sceneCfg());
    vsFrames(s, m, 20);
    CHECK(m.writes == 0);                             // 前から押しっぱなしのボタンでは飛ばない
    m.set<uint32_t>(D + 0x18, 0); vsFrames(s, m, 2);
    m.set<uint32_t>(D + 0x18, 0x6); vsFrames(s, m, 5);
    CHECK(m.writes == 0);                             // レバーだけでは飛ばない
    m.set<uint32_t>(D + 0x18, 0x4006); vsFrames(s, m, 2);
    CHECK(m.get<int32_t>(V + 0x190) == 0x1000);
}
TEST(vs_skip_auto_in_training) {
    SceneConfig c = sceneCfg();
    c.autoModes = {9, 4};
    { FakeMemory m; sceneMem(m, 9, 3); SceneControl s(c); vsFrames(s, m, 3); CHECK(m.get<int32_t>(V + 0x190) == 0x1000); }  // 最初の 1 回から、押さなくても飛ぶ
    { FakeMemory m; sceneMem(m, 9, 3); m.set<int32_t>(N + 0x2D4, 1); SceneControl s(c); vsFrames(s, m, 50); CHECK(m.writes == 0); }  // 通信中
    { FakeMemory m; sceneMem(m, 0, 3); SceneControl s(c); vsFrames(s, m, 50); CHECK(m.writes == 0); }  // ほかのモードは押すまで待つ
    { FakeMemory m; sceneMem(m, 4, 3); SceneControl s(c); vsFrames(s, m, 50, 5); CHECK(m.writes == 0); }  // オンラインは書いても無視
}
TEST(vs_skip_needs_press_and_offline) {
    { FakeMemory m; sceneMem(m, 0, 3); SceneControl s(sceneCfg()); vsFrames(s, m, 50); CHECK(m.writes == 0); }
    { FakeMemory m; sceneMem(m, 4, 3); SceneControl s(sceneCfg()); vsFrames(s, m, 50, 5); CHECK(m.writes == 0); }
    { FakeMemory m; sceneMem(m, 7, 3); SceneControl s(sceneCfg()); vsFrames(s, m, 50, 5); CHECK(m.writes == 0); }
    const auto def = SceneConfig::fromIni(defaultIni());   // 標準の設定では、リプレイ（7）でも飛ばせる。オンライン（4）は入らない
    CHECK(def.skip && std::count(def.skipModes.begin(), def.skipModes.end(), 7) == 1 && std::count(def.skipModes.begin(), def.skipModes.end(), 4) == 0);
    auto replay = sceneCfg(); replay.skipModes = def.skipModes;
    { FakeMemory m; sceneMem(m, 7, 3); SceneControl s(replay); vsFrames(s, m, 50); CHECK(m.writes == 0); vsFrames(s, m, 3, 0); CHECK(m.get<int32_t>(V + 0x190) == 0x1000); }
    { FakeMemory m; sceneMem(m, 7, 1); SceneControl s(replay); vsFrames(s, m, 50, 5); CHECK(m.writes == 0); }                                       // 読み込み中
    { FakeMemory m; sceneMem(m, 7, 3); m.set<int32_t>(N + 0x2D4, 1); SceneControl s(replay); vsFrames(s, m, 50, 5); CHECK(m.writes == 0); }   // 通信中
    { FakeMemory m; sceneMem(m, 0, 3); m.set<int32_t>(N + 0x2D4, 1); SceneControl s(sceneCfg()); vsFrames(s, m, 50, 5); CHECK(m.writes == 0); }
    { FakeMemory m; sceneMem(m, 0, 3); for (int i = 0; i < 4; ++i) m.bytes.erase(N + 0x2D4 + i); SceneControl s(sceneCfg()); vsFrames(s, m, 50, 5); CHECK(m.writes == 0); }
    { FakeMemory m; sceneMem(m, 0, 3); SceneControl s(sceneCfg()); for (int i = 0; i < 60; ++i) s.tick(m, &m, true); CHECK(m.writes == 0); }  // 対戦カード以外
}
TEST(char_change_apply) {
    FakeMemory m; sceneMem(m, 9, 3);
    m.set<int32_t>(G + 0x454 + 0x28, 4); m.set<int32_t>(G + 0x468, 3);
    SceneControl s(sceneCfg());
    CHECK(s.openMenu(m, trainingPerm()));
    CHECK(s.pick(0).chara == 0 && s.pick(1).chara == 4);
    s.onKey(MenuKey::Right);                          // 1P → 陽介
    for (int i = 0; i < 5; ++i) s.onKey(MenuKey::Down);
    s.onKey(MenuKey::Left);                           // 2P → 雪子
    s.onKey(MenuKey::Down); s.onKey(MenuKey::Right);  // シャドウ
    CHECK(!s.onKey(MenuKey::Enter));
    CHECK(s.onKey(MenuKey::Enter));
    CHECK(s.apply(m, m, trainingPerm()));
    CHECK(m.get<int32_t>(G + 0x454) == 1 && m.get<int32_t>(G + 0x47C) == 3);
    CHECK(m.get<int32_t>(G + 0x490) == 4 && m.get<int32_t>(G + 0x468) == 3);
    CHECK(m.get<int32_t>(G + 0xBD0) == 5);
    // ゲームが要求を処理し、1P をシャドウにしてしまったら戻す
    m.set<int32_t>(G + 0x468, 7); s.tick(m, &m, false);
    CHECK(m.get<int32_t>(G + 0x468) == 7);
    m.set<int32_t>(G + 0xBD0, 0); s.tick(m, &m, false);
    CHECK(m.get<int32_t>(G + 0x468) == 3);
    vsFrames(s, m, 60);                               // 読み直しの対戦カードも、押すまで飛ばない
    CHECK(m.get<int32_t>(V + 0x190) == 0);
    vsFrames(s, m, 6, 2);
    CHECK(m.get<int32_t>(V + 0x190) == 0x1000);
}
TEST(char_change_looks_stage_bgm) {
    FakeMemory m; sceneMem(m, 9, 3);
    constexpr uint64_t S = 0x140EC1BC0ull;
    m.set<int32_t>(G + 0x464, 26); m.set<int32_t>(G + 0x46C, -1);
    m.set<int32_t>(G + 0x4A8, 32); m.set<int32_t>(G + 0x4AC, 88);
    m.set<int32_t>(S + 0x1EC, 28);
    const int st[] = {0x2000, 0x1000, 12, 32, 33}, bg[] = {0x2000, 0x1000, 0, 88, 68};
    m.set<int32_t>(S + 0x4C8, 5); m.set<int32_t>(S + 0x740, 5);
    for (int i = 0; i < 5; ++i) { m.set<int32_t>(S + 0x3EC + i * 4, st[i]); m.set<int32_t>(S + 0x4CC + i * 4, bg[i]); }
    SceneControl s(sceneCfg());
    CHECK(s.openMenu(m, trainingPerm()));
    CHECK(s.colors() == 28 && s.pick(0).persona == 26 && s.pick(0).glasses == -1);
    s.onKey(MenuKey::Down); s.onKey(MenuKey::Down);
    s.onKey(MenuKey::Left);                           // カラー 0 → 27（28 色）
    CHECK(s.pick(0).color == 27 && s.pick(0).persona == 26);
    s.onKey(MenuKey::Down); s.onKey(MenuKey::Right); s.onKey(MenuKey::Right);
    CHECK(s.pick(0).persona == 0);
    s.onKey(MenuKey::Down); s.onKey(MenuKey::Left);
    CHECK(s.pick(0).glasses == 27);
    s.onKey(MenuKey::Right);
    CHECK(s.pick(0).glasses == -1);
    s.onKey(MenuKey::Right);
    for (int i = 0; i < 6; ++i) s.onKey(MenuKey::Down);
    s.onKey(MenuKey::Right); CHECK(s.stage() == 33);
    s.onKey(MenuKey::Right); CHECK(s.stage() == 12);  // おまかせ・ランダムは飛ばす
    s.onKey(MenuKey::Down); s.onKey(MenuKey::Right); CHECK(s.bgm() == 68);
    bool named = false;
    for (auto& l : s.menuLines()) named |= l.find("テスト曲") != std::string::npos;
    CHECK(named);
    s.onKey(MenuKey::Enter);
    CHECK(s.onKey(MenuKey::Enter) && s.apply(m, m, trainingPerm()));
    CHECK(m.get<int32_t>(G + 0x460) == 27 && m.get<int32_t>(G + 0x464) == 0 && m.get<int32_t>(G + 0x46C) == 0);
    CHECK(m.get<int32_t>(G + 0x4A8) == 12 && m.get<int32_t>(G + 0x4AC) == 68);
    // 一覧が壊れていたら今の値だけにする
    m.set<int32_t>(G + 0xBD0, 0); m.set<int32_t>(S + 0x3EC + 8, 9999); m.set<int32_t>(S + 0x740, -1);
    SceneControl s2(sceneCfg());
    CHECK(s2.openMenu(m, trainingPerm()));
    for (int i = 0; i < 10; ++i) s2.onKey(MenuKey::Down);
    s2.onKey(MenuKey::Right); CHECK(s2.stage() == 12);
    s2.onKey(MenuKey::Down); s2.onKey(MenuKey::Right); CHECK(s2.bgm() == 68);
}
TEST(char_change_after_quick_start) {  // キャラ選択を通らずに始めたトレーニングでも、ステージと曲を選べる
    FakeMemory m; sceneMem(m, 9, 3);
    const uint64_t S = 0x140000000ull + 0xEC1BC0;
    m.set<int32_t>(S + 0x4C8, 0); m.set<int32_t>(S + 0x740, 0);
    for (int i = 0; i < 40; ++i) m.set<int32_t>(S + 0x3EC + 4 * static_cast<uint64_t>(i), 0);
    m.set<int32_t>(G + 0x4A8, 12); m.set<int32_t>(G + 0x4AC, 68);
    SceneConfig c = sceneCfg();
    c.stagesOwned = {12, 20, 33};
    c.bgmOwned = {0, 13, 68};
    SceneControl s(c);
    CHECK(s.bgmList(m) == std::vector<int>({0, 13, 68}));  // ツールの「曲」
    CHECK(s.openMenu(m, trainingPerm()) && s.stage() == 12 && s.bgm() == 68);
    for (int i = 0; i < 10; ++i) s.onKey(MenuKey::Down);
    s.onKey(MenuKey::Right); CHECK(s.stage() == 20);
    s.onKey(MenuKey::Right); CHECK(s.stage() == 33);
    s.onKey(MenuKey::Down); s.onKey(MenuKey::Left); CHECK(s.bgm() == 13);
    CHECK(s.apply(m, m, trainingPerm()) && m.get<int32_t>(G + 0x4A8) == 33 && m.get<int32_t>(G + 0x4AC) == 13);
}
TEST(char_change_refused) {
    FakeMemory m; sceneMem(m, 9, 3);
    SceneControl s(sceneCfg());
    Permissions none;
    CHECK(!s.openMenu(m, none));
    m.set<int32_t>(N + 0x2D4, 1);
    CHECK(!s.openMenu(m, trainingPerm()));            // オンラインのトレーニング
    CHECK(!s.apply(m, m, trainingPerm()));
    CHECK(m.writes == 0);
}

// メインメニューから直接トレーニングを始める
namespace {
SceneConfig quickCfg(const std::string& more = "") {
    return SceneConfig::fromIni(Ini::parse(
        "[scene]\nvs_skip=true\nvs_skip_modes=9\nchar_change=true\nchar_color_max=28\nquick_training=true\nquick_scenes=25\nquick_title=8,4\n"
        "info=$main+0xD0DDF0\nnet=$main+0x9153E0\nvs_ctr=$main+0x1490960\ntasks=$main+0xD0EF58\nload_task_vtable=0x599250\nselect=$main+0xEC1BC0\n" + more));
}
void menuMem(FakeMemory& m) {
    sceneMem(m, 13, 3);
    m.set<int32_t>(G + 0x94, 25); m.set<int32_t>(N, 0); m.set<int32_t>(G + 0xC6C, 2); m.set<int32_t>(G + 0x98, 0xFFFF); m.set<int32_t>(G + 0xBD4, 0); m.set<int32_t>(G + 0x4A4, 1);
    for (uint64_t p : {0, 1}) { m.set<int32_t>(G + 0x180 + p * 0x1DC, 0); m.set<int32_t>(G + 0x184 + p * 0x1DC, 13); }
    m.set<int32_t>(G + 0x490, 1);
}
Permissions menuPerm() { Permissions p; p.category = ModeCategory::Menu; p.sound = true; return p; }
void titleMem(FakeMemory& m) { menuMem(m); m.set<int32_t>(G + 0x90, 8); m.set<int32_t>(G + 0x94, 4); m.set<int32_t>(G + 0x8C, 2); m.set<int32_t>(G + 0xC6C, 0); }
}  // namespace
TEST(quick_training_starts_from_title) {
    FakeMemory m; titleMem(m);
    SceneControl s(quickCfg("quick_last=3,1,5,6,-1, 4,0,2,2,7, 33,68,1\nstages_owned=12,33\n[tools]\nbgm_owned=0,68\n"));
    const Permissions p;                                 // タイトル画面のモードは一覧に無い（不明の扱い）
    CHECK(s.quickReady(m, p) && !s.atMainMenu(m, p));    // アップデートのお知らせは、これまでどおりメインメニューだけ
    CHECK(s.openMenu(m, p) && s.quick() && s.pick(0).chara == 3 && s.stage() == 33 && s.side() == 1 && m.writes == 0);
    CHECK(s.onKey(MenuKey::Enter) && s.apply(m, m, p));
    CHECK(m.get<int32_t>(G + 0x90) == 9 && m.get<int32_t>(G + 0xBD0) == 5 && m.get<int32_t>(G + 0x454) == 3 && m.get<int32_t>(G + 0x4A8) == 33 && m.get<int32_t>(G + 0x180) == 1);
    CHECK(!s.quickReady(m, p));
}
TEST(quick_training_title_refused) {
    auto no = [](auto change, Permissions p, SceneConfig c) {
        FakeMemory m; titleMem(m); change(m);
        const int before = m.writes;
        SceneControl s(c);
        CHECK(!s.quickReady(m, p) && !s.openMenu(m, p) && m.writes == before);
    };
    auto same = [](FakeMemory&) {};
    no([](FakeMemory& m) { m.set<int32_t>(G + 0xBD4, 1); m.set<int32_t>(G + 0x8C, 0); }, {}, quickCfg());  // 起動の途中（ロゴの前）
    no([](FakeMemory& m) { m.set<int32_t>(G + 0x8C, 0); }, {}, quickCfg());                                 // もうボタンが押されて、メニューへ向かっている
    for (int sc : {0, 1, 2, 3, 7, 25}) no([sc](FakeMemory& m) { m.set<int32_t>(G + 0x94, sc); }, {}, quickCfg());  // ロゴなど
    for (int mode : {0, 3, 4, 7, 9, 13, 17}) no([mode](FakeMemory& m) { m.set<int32_t>(G + 0x90, mode); }, {}, quickCfg());
    no([](FakeMemory& m) { m.set<int32_t>(G + 0x98, 25); }, {}, quickCfg());
    no([](FakeMemory& m) { m.set<int32_t>(G + 0xBD0, 2); }, {}, quickCfg());
    no([](FakeMemory& m) { m.set<int32_t>(N, 1); }, {}, quickCfg());
    no([](FakeMemory& m) { m.set<int32_t>(N + 0x2D4, 1); }, {}, quickCfg());
    { Permissions p; p.category = ModeCategory::Online; no(same, p, quickCfg()); }
    { auto c = quickCfg(); c.quickTitle.clear(); no(same, {}, c); }
    { auto c = quickCfg(); c.quick = false; no(same, {}, c); }
}
TEST(quick_training_starts_from_menu) {
    FakeMemory m; menuMem(m);
    SceneControl s(quickCfg("quick_last=3,1,5,6,-1, 4,0,2,2,7, 33,68,1\nstages_owned=12,33\n[tools]\nbgm_owned=0,68\n"));
    CHECK(s.quickReady(m, menuPerm()) && s.openMenu(m, menuPerm()) && s.quick());
    CHECK(s.pick(0).chara == 3 && s.pick(0).shadow && s.pick(0).persona == 6 && s.pick(1).glasses == 7 && s.stage() == 33 && s.bgm() == 68 && s.side() == 1);  // 前回の内容
    CHECK(m.writes == 0);
    CHECK(s.onKey(MenuKey::Enter));                      // 前回と同じなら決定だけで始まる
    CHECK(s.apply(m, m, menuPerm()));
    CHECK(m.get<int32_t>(G + 0x90) == 9 && m.get<int32_t>(G + 0xBD0) == 5 && m.get<int32_t>(G + 0x4A4) == 0);
    CHECK(m.get<int32_t>(G + 0x180) == 1 && m.get<int32_t>(G + 0x35C) == 0 && m.get<int32_t>(G + 0x184) == 9 && m.get<int32_t>(G + 0x360) == 9);
    CHECK(m.get<int32_t>(G + 0x454) == 3 && m.get<int32_t>(G + 0x468) == 5 && m.get<int32_t>(G + 0x47C) == 4 && m.get<int32_t>(G + 0x490) == 0);
    CHECK(m.get<int32_t>(G + 0x4A8) == 33 && m.get<int32_t>(G + 0x4AC) == 68);
    CHECK(m.get<int32_t>(G + 0x45C) == 1 && m.get<int32_t>(G + 0x484) == 0 && m.get<int32_t>(G + 0x474) == 0x15 && m.get<int32_t>(G + 0xC6C) == 0);
    CHECK(m.get<int32_t>(G + 0x1B0) == 3 && m.get<int32_t>(G + 0x1B8) == 5 && m.get<int32_t>(G + 0x1BC) == 6 && m.get<int32_t>(G + 0x1C0) == -1 && m.get<int32_t>(G + 0x1E8) == 1);
    CHECK(m.get<int32_t>(G + 0x38C) == 4 && m.get<int32_t>(G + 0x390) == 0x15 && m.get<int32_t>(G + 0x39C) == 7 && m.get<int32_t>(G + 0x3C4) == 1);
    CHECK(!s.quickReady(m, menuPerm()));                 // 頼んだあとは、もう一度は頼めない
    m.set<int32_t>(G + 0xBD0, 0); vsFrames(s, m, 60);
    CHECK(m.get<int32_t>(V + 0x190) == 0);               // 対戦カードは、押すまで飛ばない
    vsFrames(s, m, 6, 2);
    CHECK(m.get<int32_t>(V + 0x190) == 0x1000);
}
TEST(quick_training_while_connected) {  // メニューで NETWORK を開いたあと（つながって、待っているだけ）でも始められる
    auto connected = [](FakeMemory& m) { for (int i = 0; i < 0x130; i += 4) m.set<int32_t>(N + i, 0); m.set<int32_t>(N, 1); m.set<int32_t>(N + 4, 1); };
    for (int where = 0; where < 3; ++where) {
        FakeMemory m;
        if (where == 1) titleMem(m); else menuMem(m);
        if (where == 2) { m.set<int32_t>(G + 0x90, 9); m.set<int32_t>(G + 0x94, 6); }  // トレーニングのキャラ選択
        connected(m);
        const Permissions p = where == 0 ? menuPerm() : where == 1 ? Permissions{} : trainingPerm();
        SceneControl s(quickCfg("quick_last=3,1,5,6,-1, 4,0,2,2,7, 33,68,0\nstages_owned=12,33\n"));
        CHECK(s.quickReady(m, p) && s.openMenu(m, p) && s.quick() && m.writes == 0);
        CHECK(s.onKey(MenuKey::Enter) && s.apply(m, m, p));
        CHECK(m.get<int32_t>(G + 0x90) == 9 && m.get<int32_t>(G + 0xBD0) == 5 && m.get<int32_t>(N) == 1 && m.get<int32_t>(N + 4) == 1);
    }
    auto no = [&](auto change) {
        FakeMemory m; menuMem(m); connected(m); change(m);
        SceneControl s(quickCfg());
        CHECK(!s.quickReady(m, menuPerm()) && !s.openMenu(m, menuPerm()) && m.writes == 0);
    };
    for (int st : {2, 3, 4, 5, 6, 7, 8, 9, 12, 13, 14}) no([st](FakeMemory& m) { m.set<int32_t>(N, st); });        // 接続中・ランクマッチ・ロビー・部屋など
    for (int st : {0, 2, 0x11, 0x15, 0x16, 0x17, 0x1B}) no([st](FakeMemory& m) { m.set<int32_t>(N + 4, st); });    // 招待を受けた・案内の途中など
    for (int off : {8, 0x24, 0xAC, 0xBC, 0x2D4}) no([off](FakeMemory& m) { m.set<int32_t>(N + off, 1); });         // 入ったばかり・頼みごと・案内・対戦中
    no([](FakeMemory& m) { m.set<int32_t>(N + 0xA4, 5); m.set<int32_t>(N + 0x24 + 20, 6); });                      // 列の途中の頼みごと
    no([](FakeMemory& m) { m.set<int32_t>(N + 0xA4, 32); });
    no([](FakeMemory& m) { for (int i = 0; i < 4; ++i) m.bytes.erase(N + 0xBC + i); });
    FakeMemory m; menuMem(m); connected(m);                 // 開いたあとで対戦探しが始まったら、何も書かない
    SceneControl s(quickCfg());
    CHECK(s.openMenu(m, menuPerm()) && s.onKey(MenuKey::Enter));
    m.set<int32_t>(N, 4);
    CHECK(!s.apply(m, m, menuPerm()) && m.writes == 0);
}
TEST(quick_training_menu_rows) {
    FakeMemory m; menuMem(m);
    SceneControl s(quickCfg("quick_last=3,1,5,6,-1, 4,0,2,2,7, 33,68,0\nstages_owned=12,33\n"));
    CHECK(s.openMenu(m, menuPerm()));
    s.onKey(MenuKey::Down);                              // 決定の次は一番上（操作する側）
    CHECK(s.side() == 0); s.onKey(MenuKey::Right); CHECK(s.side() == 1);
    s.onKey(MenuKey::Down); s.onKey(MenuKey::Right); CHECK(s.pick(0).chara == 4);
    for (int i = 0; i < 5; ++i) s.onKey(MenuKey::Down);
    s.onKey(MenuKey::Right); CHECK(s.pick(1).chara == 5);
    for (int i = 0; i < 5; ++i) s.onKey(MenuKey::Down);
    s.onKey(MenuKey::Right); CHECK(s.stage() == 12);
    s.onKey(MenuKey::Down); s.onKey(MenuKey::Down);      // 曲 → 決定
    CHECK(s.onKey(MenuKey::Enter));
    // 覚えていないときも開ける。壊れた内容は使わない
    for (const char* bad : {"", "quick_last=1,2,3\n", "quick_last=99,0,0,0,-1,0,0,0,0,-1,0,0,0\n", "quick_last=a,0,0,0,-1,0,0,0,0,-1,0,0,0\n"}) {
        SceneControl t(quickCfg(bad));
        CHECK(t.openMenu(m, menuPerm()) && t.pick(0).chara == 0 && t.pick(1).chara == 1 && t.side() == 0);
    }
}
TEST(char_menu_music_files) {  // 取り込んだ曲も HOME の「曲」で選べる。ゲームに書くのは、前からのゲームの曲
    FakeMemory m; sceneMem(m, 9, 3);
    const uint64_t S = 0x140000000ull + 0xEC1BC0;
    m.set<int32_t>(S + 0x4C8, 0); m.set<int32_t>(S + 0x740, 0);
    for (int i = 0; i < 40; ++i) m.set<int32_t>(S + 0x3EC + 4 * static_cast<uint64_t>(i), 0);
    m.set<int32_t>(G + 0x4A8, 12); m.set<int32_t>(G + 0x4AC, 68);
    SceneConfig c = sceneCfg();
    c.stagesOwned = {12, 20};
    c.bgmOwned = {0, 13, 68};
    SceneControl s(c);
    const int A = 0x10000, B = 0x10001;
    auto shows = [&](const char* t) { for (auto& l : s.menuLines()) if (l.find(t) != std::string::npos) return true; return false; };
    s.setFiles({{A, "あの曲"}, {B, "この曲"}}, -1);
    CHECK(s.openMenu(m, trainingPerm()) && s.bgm() == 68);
    for (int i = 0; i < 11; ++i) s.onKey(MenuKey::Down);
    s.onKey(MenuKey::Right); CHECK(s.bgm() == A && shows("あの曲") && shows("4 / 5"));
    s.onKey(MenuKey::Right); s.onKey(MenuKey::Right); CHECK(s.bgm() == 0);
    s.onKey(MenuKey::Left); CHECK(s.bgm() == B);
    // ツールへ移っている間に、曲が消えた・変わった
    s.hideMenu(); s.setFiles({{A, "あの曲"}}, -1); CHECK(s.openMenu(m, trainingPerm()) && s.bgm() == 68);
    s.hideMenu(); s.setFiles({{A, "あの曲"}, {B, "この曲"}}, B); CHECK(s.openMenu(m, trainingPerm()) && s.bgm() == B);
    m.set<int32_t>(G + 0x4AC, 13);
    CHECK(s.apply(m, m, trainingPerm()) && s.bgm() == B && m.get<int32_t>(G + 0x4AC) == 68);
    // 鳴らすことにしている曲が、最初から選ばれている
    m.set<int32_t>(G + 0xBD0, 0);
    SceneControl u(c);
    u.setFiles({{A, "あの曲"}}, A);
    CHECK(u.openMenu(m, trainingPerm()) && u.bgm() == A);
    FakeMemory q; menuMem(q);                          // メインメニューから直接始めるとき
    SceneControl w(quickCfg("quick_last=3,1,5,6,-1, 4,0,2,2,7, 33,68,0\nstages_owned=12,33\n"));
    w.setFiles({{A, "あの曲"}}, A);
    CHECK(w.openMenu(q, menuPerm()) && w.bgm() == A);
    CHECK(w.onKey(MenuKey::Enter) && w.apply(q, q, menuPerm()) && q.get<int32_t>(G + 0x4AC) == 68);
}
TEST(char_menu_hides_work_stage) {  // ゲームが作業用のステージ（0 番）にいても、一覧に出さず、覚えない
    FakeMemory m; sceneMem(m, 9, 3);
    const uint64_t S = 0x140000000ull + 0xEC1BC0;
    m.set<int32_t>(S + 0x4C8, 4); m.set<int32_t>(S + 0x740, 0);
    const int32_t ids[4] = {12, 0x1000, 20, 33};
    for (int i = 0; i < 40; ++i) m.set<int32_t>(S + 0x3EC + 4 * static_cast<uint64_t>(i), i < 4 ? ids[i] : 0);
    m.set<int32_t>(G + 0x4A8, 0); m.set<int32_t>(G + 0x4AC, 68);
    SceneConfig c = sceneCfg();
    c.quick = true;
    c.stagesOwned = {0, 12, 20, 33};                   // 前の版が保存した内容
    c.last = QuickPick::parse("0,0,0,0,-1, 0,0,1,0,-1, 0,0,0");
    SceneControl s(c);
    auto value = [&] { for (auto& r : s.menuWindow().rows) if (r.label == "ステージ") return r.value + " " + r.sub; return std::string(); };
    CHECK(s.openMenu(m, trainingPerm()) && s.stage() == 12 && value() == stageName(12) + " 1 / 3");
    for (int i = 0; i < 10; ++i) s.onKey(MenuKey::Down);
    for (int want : {20, 33, 12}) { s.onKey(MenuKey::Right); CHECK(s.stage() == want); }
    for (auto& kv : s.remember(m, 0)) {
        if (kv.first == "stages_owned") CHECK(kv.second == "12, 20, 33");
        if (kv.first == "quick_last") CHECK(QuickPick::parse(kv.second)->stage == 12);
    }
    m.set<int32_t>(S + 0x4C8, 0);                      // ゲームの一覧が無いとき（直接始めたあと）
    SceneControl t(c);
    CHECK(t.openMenu(m, trainingPerm()) && t.stage() == 12);
    FakeMemory q; menuMem(q);
    SceneControl u(quickCfg("quick_last=0,0,0,0,-1, 0,0,1,0,-1, 0,0,0\nstages_owned=0,12,20\n"));
    CHECK(u.openMenu(q, menuPerm()) && u.stage() == 12);
    SceneControl w(quickCfg(""));                      // 何も覚えていないとき
    CHECK(w.openMenu(q, menuPerm()) && w.stage() == 12);
}
TEST(char_select_starts_quick) {  // キャラ選択の画面では、読み直しではなく「直接始める」にする（参加・選び終わりの記録もそろえる）
    for (int scene : {6, 7}) {
        FakeMemory m; menuMem(m);
        m.set<int32_t>(G + 0x90, 9); m.set<int32_t>(G + 0x94, scene); m.set<int32_t>(G + 0x4A8, 0);
        m.set<int32_t>(G + 0x468, 0); m.set<int32_t>(G + 0x490, 0);
        SceneControl s(quickCfg("quick_last=3,1,5,6,-1, 4,0,2,2,7, 33,68,0\nstages_owned=12,33\n"));
        CHECK(s.quickReady(m, trainingPerm()) && !s.inBattle(m));
        CHECK(s.openMenu(m, trainingPerm()) && s.quick() && s.pick(0).chara == 3 && s.stage() == 33 && m.writes == 0);
        CHECK(s.onKey(MenuKey::Enter) && s.apply(m, m, trainingPerm()));
        CHECK((m.get<int32_t>(G + 0x468) & 1) && m.get<int32_t>(G + 0x180) == 1 && m.get<int32_t>(G + 0x1B0) == 3 && m.get<int32_t>(G + 0x1E8) == 1);
        CHECK(m.get<int32_t>(G + 0x4A8) == 33 && m.get<int32_t>(G + 0xBD0) == 5);
    }
    // 対戦カードなど、ほかの場面では何もしない。試合中に開いた画面のままキャラ選択に戻ったら、決定しても読み直さない
    FakeMemory m; menuMem(m);
    m.set<int32_t>(G + 0x90, 9); m.set<int32_t>(G + 0x94, 0xB);
    SceneControl s(quickCfg("stages_owned=12,33\n"));
    CHECK(!s.openMenu(m, trainingPerm()) && !s.menuOpen());
    m.set<int32_t>(G + 0x94, 12);
    CHECK(s.openMenu(m, trainingPerm()) && !s.quick());
    m.set<int32_t>(G + 0x94, 7);
    m.writes = 0;
    CHECK(!s.apply(m, m, trainingPerm()) && m.writes == 0);
    m.set<int32_t>(G + 0x98, 0xB);                      // もう次の場面へ進んでいる
    CHECK(!s.quickReady(m, trainingPerm()));
}
TEST(quick_training_refused) {
    auto no = [](auto change, Permissions p, SceneConfig c) {
        FakeMemory m; menuMem(m); change(m);
        const int before = m.writes;
        SceneControl s(c);
        CHECK(!s.quickReady(m, p) && !s.openMenu(m, p) && m.writes == before);
    };
    auto same = [](FakeMemory&) {};
    no([](FakeMemory& m) { m.set<int32_t>(N + 0x2D4, 1); }, menuPerm(), quickCfg());       // 通信中
    no([](FakeMemory& m) { m.set<int32_t>(G + 0x94, 7); }, menuPerm(), quickCfg());        // メインメニュー以外
    no([](FakeMemory& m) { m.set<int32_t>(N, 1); }, menuPerm(), quickCfg());               // 同じ場面でも、オンラインの部屋などに入っている
    no([](FakeMemory& m) { for (int i = 0; i < 4; ++i) m.bytes.erase(N + i); }, menuPerm(), quickCfg());
    no([](FakeMemory& m) { m.set<int32_t>(G + 0x98, 7); }, menuPerm(), quickCfg());        // 場面の切り替え中
    no([](FakeMemory& m) { m.set<int32_t>(G + 0xBD0, 2); }, menuPerm(), quickCfg());
    no([](FakeMemory& m) { m.set<int32_t>(G + 0xBD4, 1); }, menuPerm(), quickCfg());
    no([](FakeMemory& m) { m.set<int32_t>(G + 0x90, 4); }, menuPerm(), quickCfg());        // モードがオンライン
    no(same, Permissions{}, quickCfg());                                                    // オフラインと確かめられていない
    { Permissions p = menuPerm(); p.category = ModeCategory::Online; no(same, p, quickCfg()); }
    { auto c = quickCfg(); c.quick = false; no(same, menuPerm(), c); }
    // 開いたあとで通信が始まったら、何も書かない
    FakeMemory m; menuMem(m);
    SceneControl s(quickCfg());
    CHECK(s.openMenu(m, menuPerm()) && s.onKey(MenuKey::Enter));
    m.set<int32_t>(N + 0x2D4, 1);
    const int before = m.writes;
    CHECK(!s.apply(m, m, menuPerm()) && m.writes == before);
}
TEST(quick_training_remembers) {
    FakeMemory m; sceneMem(m, 9, 3);
    constexpr uint64_t S = 0x140EC1BC0ull;
    m.set<int32_t>(G + 0x454, 2); m.set<int32_t>(G + 0x468, 5); m.set<int32_t>(G + 0x47C, 4);
    m.set<int32_t>(S + 0x1EC, 24); m.set<int32_t>(S + 0x4C8, 3); m.set<int32_t>(S + 0x740, 0);
    for (int i = 0; i < 3; ++i) m.set<int32_t>(S + 0x3EC + i * 4, std::vector<int>{0x1000, 12, 33}[static_cast<size_t>(i)]);
    SceneControl s(quickCfg());
    const auto v = s.remember(m, 1);
    CHECK(v.size() == 3 && v[0].first == "quick_last" && v[1] == std::make_pair(std::string("stages_owned"), std::string("12, 33")) && v[2].second == "24");
    const auto q = QuickPick::parse(v[0].second);
    CHECK(q && q->pick[0].chara == 2 && q->pick[0].shadow && q->pick[1].chara == 4 && q->stage == 12 && q->bgm == 32 && q->side == 1);
    CHECK(s.remember(m, 1).empty());                     // 変わっていなければ書かない
    CHECK(m.writes == 0);
    const auto def = SceneConfig::fromIni(defaultIni());
    CHECK(def.quick && def.quickScenes == std::vector<int64_t>{25} && (def.quickTitle == std::vector<int64_t>{8, 4}));
}

// ---------------------------------------------------------------- 練習の道具
struct FakeState {  // ロールバックの管理データと、対象の範囲
    static constexpr uint64_t MGR = FakeGame::MAIN + 0x20000, A = 0x220000100ull, B = 0x230000000ull;
    static void put(FakeMemory& m, uint64_t aSize = 5000) {
        for (uint64_t i = 0; i < 0x1000; ++i) m.set<uint8_t>(MGR + 0x600 + i, 0);
        m.set<uint64_t>(MGR + 0x600, A); m.set<uint64_t>(MGR + 0x608, aSize);
        m.set<uint64_t>(MGR + 0x600 + 0x400 * 3, B); m.set<uint64_t>(MGR + 0x608 + 0x400 * 3, 100);
        for (uint64_t i = 0; i < 6000; ++i) m.set<uint8_t>(A + i, static_cast<uint8_t>(i * 3));
        for (uint64_t i = 0; i < 100; ++i) m.set<uint8_t>(B + i, static_cast<uint8_t>(200 - i));
    }
};

struct FakeModels {  // 3D の演出に使うモデルの表。使い終わると、箱の中身は空になる
    static constexpr uint64_t SLOTS = 0x240000000ull, POOL = 0x240001000ull, TABLE = 0x240002000ull, BOXES = 0x240003000ull;
    static uint64_t box(int i) { return 0x240010000ull + 0x100 * static_cast<uint64_t>(i); }
    static void put(FakeMemory& m) {
        m.set<uint64_t>(SLOTS + 8, TABLE); m.set<int32_t>(SLOTS + 0x10, 4);
        for (int i = 0; i < 780; ++i) m.set<int32_t>(ENDS + 4 * i, -1);
        m.set<uint64_t>(POOL + 8, BOXES); m.set<int32_t>(POOL + 0x14, 4);
        for (int i = 0; i < 4; ++i) { m.set<int32_t>(TABLE + 8 * i, 0); m.set<int32_t>(TABLE + 8 * i + 4, i); m.set<uint64_t>(BOXES + 8 * i, box(i)); m.set<uint64_t>(box(i) + 8, 0); }
    }
    static constexpr uint64_t ENDS = FakeState::MGR + 0x13028;
    static bool waiting(FakeMemory& m) { for (int i = 0; i < 780; ++i) if (m.get<int32_t>(ENDS + 4 * i) != -1) return true; return false; }
    static void end(FakeMemory& m, int i) { m.set<int32_t>(TABLE + 8 * i, 2); m.set<int32_t>(ENDS + 0x104 * 3 + 4 * i, 2); m.set<int32_t>(ENDS + 0x104 * 3 + 0x100, 0); }
    static void use(FakeMemory& m, int i, uint64_t model) { m.set<int32_t>(TABLE + 8 * i, model ? 1 : 0); m.set<uint64_t>(box(i) + 8, model); }
};

TEST(state_with_3d_models) {
    FakeMemory m;
    FakeState::put(m); FakeModels::put(m);
    const StateModels at{FakeModels::SLOTS, FakeModels::POOL};
    const std::vector<uint8_t> id{1};
    auto save = [&] { StateSnapshot s; CHECK(captureState(m, FakeState::MGR, id, s, nullptr, nullptr, at) == StateResult::Ok); return s; };
    auto load = [&](const StateSnapshot& s) { m.set<uint8_t>(FakeState::A, 0x99); m.writes = 0; return restoreState(m, m, FakeState::MGR, id, s, at); };
    const auto none = save();
    FakeModels::use(m, 2, 0x5000);
    const auto one = save();
    CHECK(none.models.empty() && one.models.size() == 1 && one.models[0].same({2, 2, 0x5000}) && !one.models[0].ending);
    CHECK(load(one) == StateResult::Ok && load(none) == StateResult::Ok);          // まだ残っている・あとから増えただけ
    FakeModels::use(m, 2, 0);
    CHECK(load(one) == StateResult::ModelGone && m.writes == 0 && load(none) == StateResult::Ok);   // 片付いた
    m.set<int32_t>(FakeModels::TABLE + 16, 1);
    CHECK(load(one) == StateResult::ModelGone && m.writes == 0);                   // 使用中の印だけで、中身が空
    FakeModels::use(m, 2, 0x6000);
    CHECK(load(one) == StateResult::ModelGone && m.writes == 0);                   // 別のモデルが入った
    FakeModels::use(m, 2, 0x5000);
    CHECK(load(one) == StateResult::Ok);
    FakeModels::end(m, 2);                                                         // 片付けを待っている 1 フレーム
    const auto ending = save();
    CHECK(ending.models.size() == 1 && ending.models[0].ending);
    CHECK(load(one) == StateResult::Ok && !FakeModels::waiting(m));                // 待っている分は取り消す（取り消さないと、ゲームが止まる）
    FakeModels::end(m, 2);
    CHECK(load(none) == StateResult::Ok && !FakeModels::waiting(m));
    FakeModels::use(m, 2, 0);                                                      // 待っている間に保存したものは、片付いた形で戻す
    m.set<int32_t>(FakeModels::TABLE + 16, 2);
    CHECK(load(ending) == StateResult::Ok && m.get<int32_t>(FakeModels::TABLE + 16) == 0);
    FakeModels::use(m, 2, 0); FakeModels::end(m, 1);
    CHECK(load(one) == StateResult::ModelGone && m.writes == 0 && FakeModels::waiting(m));   // 戻さないときは、取り消さない
    FakeModels::put(m); FakeModels::use(m, 2, 0x5000);
    m.set<int32_t>(FakeModels::SLOTS + 0x10, 100000);                              // 表がおかしいとき
    StateSnapshot bad;
    CHECK(load(one) == StateResult::ModelGone && captureState(m, FakeState::MGR, id, bad, nullptr, nullptr, at) == StateResult::Failed);
}

TEST(state_capture_and_restore) {
    FakeMemory m;
    FakeState::put(m);
    const std::vector<uint8_t> id{1, 2, 3};
    CHECK(readStateRegions(m, FakeState::MGR).size() == 2);
    StateSnapshot s, s2;
    CHECK(restoreState(m, m, FakeState::MGR, id, s) == StateResult::Empty);
    size_t added = 0;
    CHECK(captureState(m, FakeState::MGR, id, s, nullptr, &added) == StateResult::Ok && added == 5100);
    // 変わったページだけを新しく持つ
    m.set<uint8_t>(FakeState::A + 4500, 0xEE);
    CHECK(captureState(m, FakeState::MGR, id, s2, &s, &added) == StateResult::Ok && added == 5000 - 4096);
    m.set<uint8_t>(FakeState::A + 1, 0x77); m.set<uint8_t>(FakeState::B + 99, 0x55); m.set<uint8_t>(FakeState::A + 5500, 0x11);
    m.writes = 0;
    CHECK(restoreState(m, m, FakeState::MGR, id, s) == StateResult::Ok);
    CHECK(m.get<uint8_t>(FakeState::A + 1) == 3 && m.get<uint8_t>(FakeState::A + 4500) == static_cast<uint8_t>(4500 * 3));
    CHECK(m.get<uint8_t>(FakeState::B + 99) == 101);
    CHECK(m.get<uint8_t>(FakeState::A + 5500) == 0x11);  // 一覧の外は触らない
    CHECK(restoreState(m, m, FakeState::MGR, id, s2) == StateResult::Ok && m.get<uint8_t>(FakeState::A + 4500) == 0xEE);
    // 試合・一覧が変わったら書かない
    m.writes = 0;
    CHECK(restoreState(m, m, FakeState::MGR, {9, 2, 3}, s) == StateResult::Changed);
    m.set<uint64_t>(FakeState::MGR + 0x608, 4999);
    CHECK(restoreState(m, m, FakeState::MGR, id, s) == StateResult::Changed);
    m.set<uint64_t>(FakeState::MGR + 0x608, 5000);
    struct ReadOnly : IMemoryWriter {  // 書けない範囲があれば、どこにも書かない
        int n = 0;
        bool write(uint64_t, const void*, size_t) override { ++n; return true; }
        bool writable(uint64_t a, size_t) const override { return a != FakeState::B; }
    } ro;
    m.set<uint8_t>(FakeState::A + 1, 0x77);
    CHECK(restoreState(m, ro, FakeState::MGR, id, s) == StateResult::CannotWrite && ro.n == 0);
    CHECK(m.writes == 0);
    // おかしな一覧は使わない
    m.set<uint64_t>(FakeState::MGR + 0x608, 0x300000);
    CHECK(readStateRegions(m, FakeState::MGR).empty());
    CHECK(captureState(m, FakeState::MGR, id, s2) == StateResult::NoList);
    CHECK(readStateRegions(m, 0x999000).empty());
}

TEST(recording_text_runs_mirror) {
    const InputFrames f{5, 5, 2, 2, 2 | 0x10, 6, 3 | 0x10 | 0x80, 5};
    auto runs = toRuns(f);
    CHECK(runs.size() == 6 && runs[0].length == 2 && runs[2].value == (2 | 0x10));
    CHECK(fromRuns(runs, 100) == f);
    CHECK(fromRuns(runs, 3).size() == 3);
    CHECK((mirrorFrames(f) == InputFrames{5, 5, 2, 2, 2 | 0x10, 4, 1 | 0x10 | 0x80, 5}));
    CHECK(mirrorFrames(mirrorFrames(f)) == f);
    std::string err;
    auto back = parseRecording(serializeRecording(f), 2400, &err);
    CHECK(back && *back == f);
    back = parseRecording("\xEF\xBB\xBF[p4u2rec 1]\n; メモ\n236A 1\n", 2400, &err);
    CHECK(!back);                                       // 方向は 1 行に 1 つ
    back = parseRecording("\xEF\xBB\xBF[p4u2rec 1]\n2ac 3\n6\n", 2400, &err);
    CHECK(back && *back == (InputFrames{2 | 0x50, 2 | 0x50, 2 | 0x50, 6}));
    CHECK(!parseRecording("5 10\n", 2400, &err) && !err.empty());
    CHECK(!parseRecording("[p4u2rec 1]\n", 2400, &err));
    CHECK(!parseRecording("[p4u2rec 1]\n5A -1\n", 2400, &err));
    CHECK(parseRecording("[p4u2rec 1]\n5 99999\n", 2400, &err)->size() == 2400);  // 長すぎる分は切る
    CHECK(inputLabel(5) == "なし" && inputLabel(2 | 0x10) == "↓ + A" && inputLabel(0x30 | 5) == "AB" && inputText(0) == "5");
    CHECK(gameBitsToInput(0) == 5 && gameBitsToInput(4 | 2 | 0x10000) == (3 | 0x50) && gameBitsToInput(8 | 0x200000) == (4 | 0xD0));
}

TEST(record_library_files) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / fs::u8path("p4im_test_録画");
    std::error_code ec;
    fs::remove_all(dir, ec);
    RecordLibrary lib;
    CHECK(!lib.save({5}, "x"));                         // 置き場所が無い
    lib.setDir(dir);
    lib.refresh();
    CHECK(lib.names().empty());
    const InputFrames f{2, 2, 2 | 0x10, 5};
    auto a = lib.save(f, "巽完二"), b = lib.save(f, "巽完二");
    CHECK(a && b && *a != *b && lib.names().size() == 2);
    CHECK(a && a->find("巽完二_4F") != std::string::npos);
    std::string err;
    CHECK(a && lib.load(*a, 2400, &err) == f);
    CHECK(!lib.load("無い", 2400, &err) && !err.empty());
    fs::remove_all(dir, ec);
}

TEST(record_editor) {
    RecordEditor e;
    CHECK(!e.onKey(MenuKey::Enter));
    e.start({5, 5, 2 | 0x10, 5}, 3, 10);
    CHECK(e.open() && e.window().rows.size() == 3 && e.window().rows[0].selected);
    CHECK(!e.onKey(MenuKey::Backspace) && !e.open());   // 変えていなければ書き戻さない
    e.start({5, 5, 2 | 0x10, 5}, 3, 10);
    e.onKey(MenuKey::Right); e.onKey(MenuKey::Down); e.onKey(MenuKey::Left);  // 3F、1F より短くはならない
    CHECK((e.frames() == InputFrames{5, 5, 5, 2 | 0x10, 5}));
    // アケコンで入れ直す。決定のボタンを離すところは数えない
    e.onKey(MenuKey::Enter);
    CHECK(e.capturing());
    for (uint32_t g : {0x1000u, 0x1000u, 0u, 4u, 6u, 6u | 0x8000u, 0x8000u}) e.capture(g);
    CHECK(e.capturing());
    e.capture(0);
    CHECK(!e.capturing() && e.frames()[3] == (3 | 0x80));
    // 方向だけ・キーボード
    e.onKey(MenuKey::Enter);
    for (uint32_t g : {0u, 8u, 0u}) e.capture(g);
    CHECK(e.frames()[3] == 4);
    e.onKey(MenuKey::Enter);
    for (auto k : {MenuKey::K6, MenuKey::BtnB, MenuKey::BtnA, MenuKey::BtnB, MenuKey::Enter}) e.onKey(k);
    CHECK(e.frames()[3] == (6 | 0x10) && !e.capturing());
    // 足す・消す・長さの上限
    e.onKey(MenuKey::K7);
    CHECK(e.window().rows.size() == 4 && e.frames().size() == 6);
    for (int i = 0; i < 20; ++i) e.onKey(MenuKey::Right);
    CHECK(e.frames().size() == 10);
    e.onKey(MenuKey::K7);
    CHECK(e.frames().size() == 10);
    e.onKey(MenuKey::K9);
    CHECK(e.window().rows.size() == 3);
    CHECK(e.onKey(MenuKey::Backspace) && !e.open() && e.slot() == 3);
    // 最後の 1 行は消せない。長い録画は選んでいるあたりだけ出す
    InputFrames many;
    for (int i = 0; i < 100; ++i) many.push_back(static_cast<uint16_t>(i % 2 ? 5 : 6));
    e.start(many, 1, 2400);
    CHECK(e.window().rows.size() == 15);
    e.onKey(MenuKey::Up);
    CHECK(e.window().rows.back().selected);
    e.start({5}, 1, 2400);
    e.onKey(MenuKey::K9);
    CHECK(e.frames().size() == 1);
}

TEST(dummy_random_delay) {
    DummyConfig c;
    c.playState = AddrExpr::parse("$main+0x10");
    c.playSlot = AddrExpr::parse("$main+0x14");
    c.guard.slots = {{1, 1}};
    c.guard.delay = 2;
    c.guard.delayRandom = 3;
    std::mt19937 rng(7);
    std::map<int, int> seen;
    for (int n = 0; n < 200; ++n) {
        DummyDirector d;
        DummyObs o;
        o.valid = true; o.actionable = false; o.blockstun = true;
        d.step(o, c, rng);
        o.actionable = true; o.blockstun = false;
        int at = -1;
        for (int i = 0; i < 20 && at < 0; ++i) if (d.step(o, c, rng).kind == DummyOrder::PlaySlot) at = i;
        ++seen[at];
    }
    CHECK(seen.size() == 4 && seen.begin()->first == 2 && seen.rbegin()->first == 5);
    DummyConfig r = DummyConfig::fromIni(Ini::parse("[dummy]\nhit_delay_random = 7\nguard_delay_random = 999\n"), nullptr);
    CHECK(r.hit.delayRandom == 7 && r.guard.delayRandom == 0);
}

struct ToolGame : FakeGame {
    static constexpr uint64_t PAUSE = MAIN + 0x30000, INFO = MAIN + 0x40000, REC = MAIN + 0x8000;
    ToolGame() {
        ini += "\n[dummy]\nplay_state = $main+0x5000\nplay_slot = $main+0x5004\nrecord_data = $main+0x8000\n"
               "[scene]\ninfo = $main+0x40000\n"
               "[tools]\npause_flag = $main+0x30000\nstate_manager = $main+0x20000\npad_slots = $main+0x40C64\nowner_side = $main+0x404A4\n"
               "[replay]\nmanager = $main+0x600000\nframe = 0x10\nround = 0x14\ncontrol = 0x18\ninputs = 0x100\ninput_frames = 300\nlength = 0x20\nlength_stride = 0x8\n"
               "[keys]\npad_load_state = 0x2004000\n";
        FakeState::put(m);
        m.set<int32_t>(PAUSE, 0);
        m.set<int32_t>(MAIN + 0x5000, 0); m.set<int32_t>(MAIN + 0x5004, 0);
        m.set<int32_t>(INFO + 0x454, 1); m.set<int32_t>(INFO + 0x47C, 5); m.set<int32_t>(INFO + 0x4A8, 3);
        m.set<int32_t>(INFO + 0xC64, 0); m.set<int32_t>(INFO + 0xC68, 1);
        for (int i = 0; i < 5 * 0x12D4; ++i) m.set<uint8_t>(REC + i, 0);
    }
};

static int rowOf(const UiWindow& w, const std::string& label, const std::string& value = "") {
    int n = 0;
    for (auto& r : w.rows) {
        if (r.kind != UiRow::Kind::Field && r.kind != UiRow::Kind::Button) continue;
        if (r.label == label && (value.empty() || r.value == value)) return n;
        ++n;
    }
    return -1;
}

TEST(tools_pause_and_step) {
    ToolGame g;
    std::vector<std::string> warn;
    Controller c = makeController(g, &warn);
    CHECK(warn.empty());
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    auto flag = [&] { return g.m.get<int32_t>(ToolGame::PAUSE); };
    run(5);
    c.onAction(Action::TogglePause);
    run(3);
    CHECK(c.paused() && flag() == 1);
    c.onAction(Action::StepFrame);   // 1 フレームだけ進む
    run(1); CHECK(flag() == 0);
    run(1); CHECK(flag() == 1);
    int open = 0;                          // 押し続けると、続けて送る
    for (int i = 0; i < 60; ++i) { c.holdStep(true); run(1); open += flag() == 0; }
    CHECK(open >= 8 && open <= 12);
    c.holdStep(false); run(2);
    CHECK(flag() == 1);
    // オンラインになったら（試合が消えたら）必ず解く
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 9);
    run(1);
    CHECK(!c.paused() && flag() == 0);
    c.onAction(Action::TogglePause);
    run(2);
    CHECK(!c.paused() && flag() == 0);
    // 止めていないときは、印を触らない
    g.m.set<int32_t>(ToolGame::PAUSE, 7);
    run(3);
    CHECK(flag() == 7);
    g.m.set<int32_t>(ToolGame::PAUSE, 0);
    // リプレイでは止められる。動いているときのコマ送りは、まず止める
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 6);
    run(5);
    CHECK(c.perm().replayWrites && !c.perm().trainingWrites);
    c.onAction(Action::StepFrame);
    run(1);
    CHECK(c.paused() && flag() == 1);
    g.m.set<int32_t>(FakeGame::MAIN + 0x1004, 1);  // オンラインの印
    run(1);
    CHECK(!c.paused() && flag() == 0);
    // 設定の読み直しの前には、その場で戻す
    g.m.set<int32_t>(FakeGame::MAIN + 0x1004, 0);
    run(5);
    c.onAction(Action::TogglePause); run(1);
    CHECK(flag() == 1);
    c.releasePause(g.m, &g.m);
    CHECK(!c.paused() && flag() == 0);
}

TEST(tools_state_slots) {
    ToolGame g;
    Controller c = makeController(g, nullptr);
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    run(5);
    c.onToolAction(Action::LoadState, g.m, &g.m);
    CHECK(c.lastMessage().find("空") != std::string::npos);
    c.setStatesUsable(false);
    c.onToolAction(Action::SaveState, g.m, &g.m); c.onToolAction(Action::LoadState, g.m, &g.m);
    CHECK(c.lastMessage().find("空") != std::string::npos);
    c.setStatesUsable(true);
    c.onToolAction(Action::SaveState, g.m, &g.m);
    CHECK(c.lastMessage().find("保存しました") != std::string::npos);
    g.m.set<uint8_t>(FakeState::A, 0x99);
    // アケコンの割り当て（SELECT + C）で読み込む。押しっぱなしでは繰り返さない
    c.onPad(0, g.m, &g.m); c.onPad(0x2000000, g.m, &g.m);
    CHECK(g.m.get<uint8_t>(FakeState::A) == 0x99);
    c.onPad(0x2004000, g.m, &g.m);
    CHECK(g.m.get<uint8_t>(FakeState::A) == 0);
    g.m.set<uint8_t>(FakeState::A, 0x99);
    c.onPad(0x2004000, g.m, &g.m);
    CHECK(g.m.get<uint8_t>(FakeState::A) == 0x99);
    // オンラインでは保存も読み込みもしない
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 9);
    run(3);
    g.m.writes = 0;
    c.onToolAction(Action::LoadState, g.m, &g.m);
    c.onPad(0, g.m, &g.m); c.onPad(0x2004000, g.m, &g.m);
    CHECK(g.m.writes == 0 && g.m.get<uint8_t>(FakeState::A) == 0x99);
    // 試合が変わったら、前の状態は使えない
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 5);
    g.m.set<uint64_t>(FakeGame::MAIN + 0x2000, 0); run(2);
    g.m.set<uint64_t>(FakeGame::MAIN + 0x2000, FakeGame::P1); run(5);
    c.onToolAction(Action::LoadState, g.m, &g.m);
    CHECK(c.lastMessage().find("空") != std::string::npos && g.m.get<uint8_t>(FakeState::A) == 0x99);
}

TEST(replay_archive_keeps_new_files) {
    namespace fs = std::filesystem;
    const fs::path base = fs::temp_directory_path() / "p4im_test_replay", save = base / "Save", dest = base / "keep";
    std::error_code ec;
    fs::remove_all(base, ec);
    CHECK(archiveReplays(save, dest) == 0 && !fs::exists(dest));
    fs::create_directories(save / "Replay");
    auto put = [&](const fs::path& p, const char* text, int ageSec) {
        { std::ofstream f(p, std::ios::binary); f << text; }
        fs::last_write_time(p, fs::file_time_type::clock::now() - std::chrono::seconds(ageSec));
    };
    put(save / "replay_list.dat", "list1", 100);
    CHECK(archiveReplays(save, dest) == 0);
    put(save / "Replay" / "replay00.dat", "aaaa", 100);
    put(save / "Replay" / "replay01.dat", "bbbb", 0);       // 書いたばかり: 次に回す
    put(save / "Replay" / "other.txt", "x", 100);
    auto count = [&] { int n = 0; for (auto& e : fs::directory_iterator(dest)) { (void)e; ++n; } return n; };
    CHECK(archiveReplays(save, dest) == 2 && count() == 2);  // replay00 と一覧
    CHECK(archiveReplays(save, dest) == 0 && count() == 2);  // もう一度は写さない
    put(save / "Replay" / "replay00.dat", "cccc", 50);       // 上書きされた: 新しいほうも残る
    CHECK(archiveReplays(save, dest) == 1 && count() == 3);
    CHECK(archiveReplays(save, dest, 0) == 1 && count() == 4);
    fs::remove_all(base, ec);
}

// リプレイ: 巻き戻しと、途中からの操作
TEST(replay_rewind_and_take_over) {
    ToolGame g;
    // 状態に含まれる範囲の一つを、リプレイの管理データにする（実物と同じ）
    constexpr uint64_t RP = 0x700000000ull;
    constexpr int kLen = 200;
    g.m.set<uint64_t>(FakeState::MGR + 0x600 + 3 * 0x400, RP); g.m.set<uint64_t>(FakeState::MGR + 0x600 + 3 * 0x400 + 8, 0x1000);
    g.m.set<uint64_t>(FakeState::MGR + 0x600 + 3 * 0x400 + 16, 0);
    g.ini = Ini::setValue(g.ini, "replay", "manager", "0x700000000");
    for (int i = 0; i < 0x1000; i += 4) g.m.set<int32_t>(RP + i, 0);
    auto input = [&](int round, int side, int f) { return RP + 0x100 + 2 * static_cast<uint64_t>((round * 2 + side) * 300 + f); };
    for (int s : {0, 1}) for (int f = 0; f < kLen; ++f) g.m.set<uint16_t>(input(0, s, f), static_cast<uint16_t>(0x10 + s));
    g.m.set<int32_t>(RP + 0x20, kLen);
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 6);  // リプレイ
    std::vector<std::string> warn;
    Controller c = makeController(g, &warn);
    CHECK(warn.empty());
    double t = 0;
    // ゲーム役: 止まっていなければ 1 フレーム進む
    std::vector<uint16_t> played[2];
    auto run = [&](int n) {
        for (int i = 0; i < n; ++i) {
            if (g.m.get<int32_t>(ToolGame::PAUSE) == 0) {
                const int f = g.m.get<int32_t>(RP + 0x10), r = g.m.get<int32_t>(RP + 0x14);
                for (int s : {0, 1}) played[s].push_back(f < g.m.get<int32_t>(RP + 0x20 + r * 8) ? g.m.get<uint16_t>(input(r, s, f)) : uint16_t{5});
                g.m.set<int32_t>(RP + 0x10, f + 1);
            }
            c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60;
        }
    };
    auto frame = [&] { return g.m.get<int32_t>(RP + 0x10); };
    c.onPad(0, g.m, &g.m);
    run(5);
    CHECK(c.perm().replayWrites);
    c.onToolAction(Action::LoadState, g.m, &g.m);
    CHECK(c.lastMessage().find("まだ操作を始めていません") != std::string::npos);
    run(150);
    CHECK(frame() == 155);
    // 画面: リプレイ用の行だけが出る
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    CHECK(c.toolsOpen() && rowOf(c.toolsWindow(), "巻き戻し") >= 0 && rowOf(c.toolsWindow(), "番号") < 0 && rowOf(c.toolsWindow(), "メモリー") < 0);
    auto go = [&](const std::string& label) {
        const int to = rowOf(c.toolsWindow(), label);
        CHECK(to >= 0);
        for (int i = 0; i < 40; ++i) c.onToolKey(MenuKey::Up, g.m, &g.m);
        for (int i = 0; i < 40; ++i) { const auto w = c.toolsWindow(); int n = 0, at = -1; for (auto& r : w.rows) { if (r.kind != UiRow::Kind::Field && r.kind != UiRow::Kind::Button) continue; if (r.selected) at = n; ++n; } if (at == to) return; c.onToolKey(MenuKey::Down, g.m, &g.m); }
        CHECK(false);
    };
    go("巻き戻し");
    c.onToolKey(MenuKey::Left, g.m, &g.m);
    const int first = frame();
    CHECK(first < 130 && first > 60);
    c.onToolKey(MenuKey::Left, g.m, &g.m);
    CHECK(frame() == first - 60);
    c.onToolKey(MenuKey::Right, g.m, &g.m);
    CHECK(frame() == first);
    c.onToolKey(MenuKey::K7, g.m, &g.m);      // いちばん前まで
    CHECK(frame() >= 1 && frame() < 60);
    // 2P 側を選んで、ここから操作
    go("操作する側"); c.onToolKey(MenuKey::Right, g.m, &g.m);
    auto ini = c.takeToolIni();
    CHECK(ini.size() == 1 && ini[0].section == "replay" && ini[0].key == "side" && ini[0].value == "2");
    c.onToolKey(MenuKey::Backspace, g.m, &g.m);
    run(20);
    const int from = frame();
    c.onToolAction(Action::SaveState, g.m, &g.m);
    CHECK(c.replayTaking() && !c.replaySink());
    played[0].clear(); played[1].clear();
    c.onPad(4 | 2 | 0x1000, g.m, &g.m);        // 3A
    run(45);
    CHECK(frame() <= from + 1);                // 構える間は止まっている
    run(30);
    CHECK(frame() > from + 20 && c.replaySink() == input(0, 1, frame()));
    CHECK(played[1].back() == (3 | 0x10) && played[0].back() == 0x10);
    g.m.set<int32_t>(RP + 0x18, 2);            // 早送りになっても戻す
    run(1); CHECK(g.m.get<int32_t>(RP + 0x18) == 0);
    // 記録の終わりを過ぎても操作できる。相手は入力なし
    c.onPad(8, g.m, &g.m);
    run(kLen + 20 - frame());
    CHECK(frame() > kLen && played[1].back() == 4 && played[0].back() == 5);
    // やり直し
    c.onToolAction(Action::LoadState, g.m, &g.m);
    CHECK(frame() == from && c.replayTaking() && g.m.get<uint16_t>(input(0, 1, from + 5)) == 0x11);
    run(80);
    CHECK(frame() > from && played[1].back() == 4);
    // やめる: 元のリプレイの続き
    c.onToolAction(Action::SaveState, g.m, &g.m);
    CHECK(!c.replayTaking() && frame() == from);
    run(30);
    CHECK(played[1].back() == 0x11 && g.m.get<int32_t>(RP + 0x20) == kLen);
    // オンラインの印が出たら、何も書かない
    c.onToolAction(Action::SaveState, g.m, &g.m);
    run(60);
    g.m.set<int32_t>(FakeGame::MAIN + 0x1004, 1);
    run(2);
    g.m.writes = 0;
    run(5);
    CHECK(!c.replayTaking() && !c.replaySink());
    c.onToolAction(Action::SaveState, g.m, &g.m);
    CHECK(!c.replayTaking());
}

TEST(replay_rewind_skips_3d_effects) {
    ToolGame g;
    constexpr uint64_t RP = 0x700000000ull;
    g.m.set<uint64_t>(FakeState::MGR + 0x600 + 3 * 0x400, RP); g.m.set<uint64_t>(FakeState::MGR + 0x600 + 3 * 0x400 + 8, 0x1000);
    g.m.set<uint64_t>(FakeState::MGR + 0x600 + 3 * 0x400 + 16, 0);
    for (int i = 0; i < 0x1000; i += 4) g.m.set<int32_t>(RP + i, 0);
    FakeModels::put(g.m);
    g.ini = Ini::setValue(g.ini, "replay", "manager", "0x700000000");
    g.ini = Ini::setValue(g.ini, "tools", "model_slots", "0x240000000");
    g.ini = Ini::setValue(g.ini, "tools", "model_pool", "0x240001000");
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 6);
    std::vector<std::string> warn;
    Controller c = makeController(g, &warn);
    CHECK(warn.empty());
    double t = 0;
    auto frame = [&] { return g.m.get<int32_t>(RP + 0x10); };
    auto to = [&](int f) { while (frame() < f) { g.m.set<int32_t>(RP + 0x10, frame() + 1); c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    auto seek = [&](MenuKey k) {
        c.onToolAction(Action::ToggleTools, g.m, &g.m);
        const int row = rowOf(c.toolsWindow(), "巻き戻し");
        CHECK(row >= 0);
        for (int i = 0; i < 40; ++i) { const auto w = c.toolsWindow(); int n = 0, at = -1; for (auto& r : w.rows) { if (r.kind != UiRow::Kind::Field && r.kind != UiRow::Kind::Button) continue; if (r.selected) at = n; ++n; } if (at == row) break; c.onToolKey(MenuKey::Down, g.m, &g.m); }
        const int before = frame(); g.m.writes = 0;
        c.onToolKey(k, g.m, &g.m);
        c.onToolAction(Action::ToggleTools, g.m, &g.m);
        return frame() - before;
    };
    to(150);
    FakeModels::use(g.m, 1, 0x5000);        // 演出が始まって、
    to(290);
    FakeModels::use(g.m, 1, 0);             // 終わる
    to(320);
    // 1 秒前は演出の途中なので、その手前まで戻る（空の箱を指す状態は書かない）
    const int d = seek(MenuKey::Left);
    CHECK(d < -160 && frame() < 150);
    CHECK(!c.takeReplayNote().empty());
    CHECK(g.m.get<int32_t>(FakeModels::TABLE + 8) == 0);
    const int at = frame();
    CHECK(seek(MenuKey::Right) >= 0 && (frame() == at || frame() > 290));   // 進めるときも、演出の途中には行かない
    // どこも演出の途中なら、書かずに知らせる
    Controller c2 = makeController(g, nullptr);
    c2.tick(g.m, t, 1920, 1080, &g.m);
    FakeModels::use(g.m, 1, 0x5000);
    for (int i = 0; i < 200; ++i) { g.m.set<int32_t>(RP + 0x10, frame() + 1); c2.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; }
    c2.onToolAction(Action::SaveState, g.m, &g.m);    // ここから操作する
    CHECK(c2.replayTaking());
    FakeModels::use(g.m, 1, 0);
    const int now = frame();
    c2.onToolAction(Action::LoadState, g.m, &g.m);
    CHECK(frame() == now && c2.lastMessage().find("3D の演出") != std::string::npos);
}

// ---------------------------------------------------------------- カラー編集・体力ゲージ・曲・描画設定

TEST(color_edit_math) {
    CHECK(tuneColor(0xFFFF0000, {120, 0, 0}) == 0xFF00FF00);
    CHECK(tuneColor(0xFF00FF00, {-120, 0, 0}) == 0xFFFF0000);
    CHECK(tuneColor(0x80FF0000, {0, -100, 0}) == 0x80FFFFFF);
    CHECK(tuneColor(0xFF336699, {0, 0, -100}) == 0xFF000000);
    CHECK(tuneColor(0xFF336699, {}) == 0xFF336699);
    for (uint32_t c : {0xFF000000u, 0xFFFFFFFFu, 0xFF123456u, 0xFFC08040u})
        for (int h : {-180, -30, 60, 180}) CHECK((tuneColor(c, {h, 0, 0}) >> 24) == 0xFF);
    PaletteColors p{};
    for (uint32_t i = 1; i <= 4; ++i) p[i] = 0xFF000000 | (250 - i * 40) << 16;             // 赤 4 段
    for (uint32_t i = 5; i <= 8; ++i) p[i] = 0xFF000000 | (250 - (i - 4) * 40);             // 青 4 段（最初で明るさが下がるだけ）
    for (uint32_t i = 9; i <= 12; ++i) { const uint32_t v = 250 - (i - 8) * 40; p[i] = 0xFF000000 | v << 16 | v << 8 | v; }
    for (uint32_t i = 13; i < 256; ++i) p[i] = 0xFF000000;
    const auto parts = colorParts(p);
    CHECK(parts.size() >= 2 && parts[0].first == 1);
    int sum = 0;
    for (auto& a : parts) { CHECK(a.first >= 1 && a.count >= 1 && a.count <= 16 && a.first + a.count <= 256); sum += a.count; }
    CHECK(sum <= 255);
    bool gray = false;
    for (auto& a : parts) gray = gray || a.first == 9;
    CHECK(gray);
    PaletteColors q{};                               // 使っていない番号（ピンク）と灰色の目盛りは数えない
    for (uint32_t i = 1; i < 256; ++i) q[i] = i < 5 ? 0xFF000000 | (250 - i * 40) << 8 : i < 7 ? 0xFF3040FF - i : i < 128 ? 0xFFFF00FF : 0xFF000000 | i * 0x010101;
    CHECK(colorParts(q).size() == 2 && colorParts(q)[0].first == 1 && colorParts(q)[1] == (ColorPart{5, 2}));
    CHECK(tuneColor(0xFFFF00FF, {60, 0, 0}) == 0xFFFF00FF);
    ColorEdit e;
    e.set({}, {120, 0, 0});
    e.set({5, 4}, {0, -100, 0});
    const auto out = e.apply(p);
    CHECK(out[0] == p[0] && out[1] == tuneColor(p[1], {120, 0, 0}));
    CHECK(out[5] == tuneColor(p[5], {0, -100, 0}));   // 部分の調整が全体より優先
    CHECK(e.text() == "all:120:0:0 5-8:0:-100:0");
    auto back = ColorEdit::parse(e.text());
    CHECK(back && back->text() == e.text() && back->apply(p) == out);
    CHECK(!ColorEdit::parse("5-8:1:2") && !ColorEdit::parse("0-8:1:2:3") && !ColorEdit::parse("9-8:1:2:3") && !ColorEdit::parse("x"));
    e.set({5, 4}, {}); e.set({}, {});
    CHECK(e.empty() && e.text().empty());
    ColorBook b;
    b.load("[colors]\n0.26.body = all:30:0:0\n19.0.persona = 5-8:0:10:0\n3.1.body = broken\n");
    CHECK(b.get("0.26.body").whole.hue == 30 && b.get("19.0.persona").parts.size() == 1 && b.get("3.1.body").empty());
    b.edit("0.26.body") = {};
    b.edit("5.2.body").set({}, {0, 0, 10});
    ColorBook c;
    c.load(b.save("[colors]\n0.26.body = all:30:0:0\n19.0.persona = 5-8:0:10:0\n"));
    CHECK(c.get("0.26.body").empty() && c.get("5.2.body").whole.val == 10 && c.get("19.0.persona").parts.size() == 1);
}

struct ColorGame : ToolGame {
    static constexpr uint64_t TEX = MAIN + 0x700000, BANK = MAIN + 0x710000, ARR = MAIN + 0x740000, OBJ = MAIN + 0x741000, ITEMS = MAIN + 0x742000,
                              PAL = MAIN + 0x750000, HUD = MAIN + 0x748000, SEL = MAIN + 0x760000;
    static uint64_t pal(int side, int sub) { return PAL + static_cast<uint64_t>(side * 2 + sub) * 0x2000; }
    ColorGame() {
        ini += "[color]\ntextures = $main+0x700000\nbanks = $main+0x710000\n";
        const std::string at = "[tools]\n";
        ini.insert(ini.find(at) + at.size(), "hud_flag = $main+0x748000\nbgm_live = true\n");
        const std::string sc = "[scene]\n";
        ini.insert(ini.find(sc) + sc.size(), "select = $main+0x760000\n");
        m.set<uint32_t>(HUD, 4);
        m.set<uint64_t>(TEX, ARR); m.set<int32_t>(TEX + 8, 3000); m.set<int32_t>(TEX + 0xC, 10);
        for (int s = 0; s < 2; ++s) {
            const uint64_t obj = OBJ + 0x100 * static_cast<uint64_t>(s), items = ITEMS + 0x1000 * static_cast<uint64_t>(s), in = INFO + 0x28 * static_cast<uint64_t>(s);
            m.set<int32_t>(BANK + 0xBCC0 * static_cast<uint64_t>(s) + 0x18, 256);
            m.set<int32_t>(BANK + 0xBCC0 * static_cast<uint64_t>(s) + 0x824, 3 + s);
            m.set<uint64_t>(ARR + 8 * static_cast<uint64_t>(3 + s), obj);
            m.set<uint64_t>(obj + 8, items); m.set<int32_t>(obj + 0x14, 256);
            m.set<int32_t>(in + 0x460, 2); m.set<int32_t>(in + 0x464, 2);
            for (int sub = 0; sub < 2; ++sub) {
                m.set<uint64_t>(items + 8 * static_cast<uint64_t>(2 * 8 + sub), pal(s, sub));
                m.set<int32_t>(pal(s, sub) + 0x1048, 256); m.set<int32_t>(pal(s, sub) + 0x104C, 32);
                reload(s, sub);
            }
        }
        m.set<int32_t>(INFO + 0x4AC, 7);
        m.set<int32_t>(SEL + 0x740, 3);
        const int32_t ids[3] = {5, 7, 9};
        for (int i = 0; i < 3; ++i) m.set<int32_t>(SEL + 0x4CC + 4 * static_cast<uint64_t>(i), ids[i]);
    }
    static uint32_t orig(int i) { return i == 0 ? 0x0000FF00u : 0xFF000000u | static_cast<uint32_t>(255 - (i % 16) * 12) << 16 | 0x20; }
    void reload(int s, int sub) {  // ゲームが元の色を読み直した
        m.set<int32_t>(pal(s, sub) + 0x14, 0);
        for (int i = 0; i < 256; ++i) for (uint64_t at : {uint64_t{0x48}, uint64_t{0x848}}) m.set<uint32_t>(pal(s, sub) + at + 4 * static_cast<uint64_t>(i), orig(i));
    }
};

static void goRow(Controller& c, FakeMemory& m, const char* label) {
    for (int i = 0; i < 40; ++i) {
        for (auto& r : c.toolsWindow().rows) if (r.selected && r.label == label) return;
        c.onToolKey(MenuKey::Down, m, &m);
    }
    CHECK(false);
}

TEST(color_edit_in_game) {
    ColorGame g;
    std::vector<std::string> warn;
    Controller c = makeController(g, &warn);
    CHECK(warn.empty());
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    auto base = [&](int s, int sub, int i) { return g.m.get<uint32_t>(ColorGame::pal(s, sub) + 0x48 + 4 * static_cast<uint64_t>(i)); };
    auto work = [&](int s, int sub, int i) { return g.m.get<uint32_t>(ColorGame::pal(s, sub) + 0x848 + 4 * static_cast<uint64_t>(i)); };
    run(20);
    CHECK(base(0, 0, 1) == ColorGame::orig(1) && g.m.get<int32_t>(ColorGame::pal(0, 0) + 0x14) == 0);  // 何も変えていなければ書かない
    c.onToolAction(Action::ToggleTools, g.m, &g.m); CHECK(c.toolsOpen());
    goRow(c, g.m, "カラー"); c.onToolKey(MenuKey::Enter, g.m, &g.m); run(1);
    CHECK(c.toolsWindow().title == "カラー編集");
    goRow(c, g.m, "色合い"); c.onToolKey(MenuKey::Right, g.m, &g.m); run(1);
    CHECK(base(0, 0, 1) == tuneColor(ColorGame::orig(1), {1, 0, 0}));  // 左右は 1 ずつ、LB・RB は 10 ずつ
    c.onToolKey(MenuKey::Left, g.m, &g.m);
    for (int i = 0; i < 3; ++i) c.onToolKey(MenuKey::K9, g.m, &g.m);
    run(1);
    const uint32_t want = tuneColor(ColorGame::orig(1), {30, 0, 0});
    CHECK(want != ColorGame::orig(1) && base(0, 0, 1) == want && work(0, 0, 1) == want);
    CHECK(base(0, 0, 0) == ColorGame::orig(0));                      // 透明の色は変えない
    CHECK(base(0, 1, 1) == ColorGame::orig(1) && base(1, 0, 1) == ColorGame::orig(1));
    CHECK(g.m.get<int32_t>(ColorGame::pal(0, 0) + 0x14) == 1);
    CHECK(c.colorsChanged());
    // ゲームがメガネの色で上書きした所は、色を変えないかぎり書き直さない
    g.m.set<uint32_t>(ColorGame::pal(0, 0) + 0x848 + 4 * 40, 0xFF010203);
    run(5); CHECK(work(0, 0, 40) == 0xFF010203);
    // 部分を選ぶと光り、そのあと元に戻る
    goRow(c, g.m, "部分"); c.onToolKey(MenuKey::Right, g.m, &g.m);
    bool flash = false;
    for (int i = 0; i < 60; ++i) { run(1); flash = flash || work(0, 0, 1) == 0xFFFF40FF; CHECK(base(0, 0, 1) == want); }
    CHECK(flash && work(0, 0, 1) == want);
    bool swatch = false;
    for (auto& r : c.toolsWindow().rows) swatch = swatch || (r.label == "部分" && !r.swatches.empty() && r.swatches[0] == want);
    CHECK(swatch);
    // ゲームが読み直しても、また付く。閉じていても付く
    c.onToolKey(MenuKey::Backspace, g.m, &g.m); CHECK(c.toolsOpen() && c.toolsWindow().title == "ツール");
    c.onToolKey(MenuKey::Backspace, g.m, &g.m); CHECK(!c.toolsOpen());
    g.reload(0, 0); run(15);
    CHECK(base(0, 0, 1) == want && work(0, 0, 1) == want);
    // 保存して読み直すと同じになる。別のカラーには付かない
    const std::string text = c.saveColors("[colors]\n");
    CHECK(text.find("1.2.body = all:30:0:0") != std::string::npos);
    // 設定の読み直しの前に、元の色へ戻す
    c.releaseColors(g.m, &g.m);
    CHECK(base(0, 0, 1) == ColorGame::orig(1) && work(0, 0, 1) == ColorGame::orig(1));
    Controller d = makeController(g, nullptr);
    d.loadColors(text);
    for (int i = 0; i < 20; ++i) { d.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; }
    CHECK(base(0, 0, 1) == want && base(1, 0, 1) == ColorGame::orig(1));
    // 使わないにすると元の色
    d.onToolAction(Action::ToggleTools, g.m, &g.m);
    goRow(d, g.m, "カラー"); d.onToolKey(MenuKey::Enter, g.m, &g.m);
    goRow(d, g.m, "自作カラー"); d.onToolKey(MenuKey::Enter, g.m, &g.m);
    for (int i = 0; i < 3; ++i) { d.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; }
    CHECK(base(0, 0, 1) == ColorGame::orig(1) && work(0, 0, 1) == ColorGame::orig(1));
}

TEST(cutin_colors_follow_the_body) {
    ColorGame g;
    g.m.set<int32_t>(ColorGame::INFO + 0x454, 1); g.m.set<int32_t>(ColorGame::INFO + 0x28 + 0x454, 18);
    Controller c = makeController(g, nullptr);
    double t = 0;
    PaletteColors sheet;
    for (size_t i = 0; i < 256; ++i) sheet[i] = ColorGame::orig(static_cast<int>(i));
    c.setPaletteSource([&](int, int, bool, PaletteColors& p) { p = sheet; return true; });
    CHECK(![&] { PaletteColors p = sheet; return c.recolorCutin(g.m, 0, p); }());   // オフラインと確かめる前は何もしない
    for (int i = 0; i < 120; ++i, t += 1.0 / 60) c.tick(g.m, t, 1920, 1080, &g.m);
    PaletteColors p = sheet;
    CHECK(!c.recolorCutin(g.m, 0, p) && p == sheet);                                 // 何も変えていなければ、そのまま
    c.loadColors("[colors]\n1.2.body = all:30:0:0\n18.2.persona = 1-3:0:0:-50\n");
    const int writes = g.m.writes;
    p = sheet;
    p[40] = 0xFF010203;                                                              // メガネの色が重なっている所
    CHECK(c.recolorCutin(g.m, 0, p));
    CHECK(p[1] == tuneColor(sheet[1], {30, 0, 0}) && p[200] == tuneColor(sheet[200], {30, 0, 0}) && p[40] == 0xFF010203 && p[0] == sheet[0]);
    p = sheet; CHECK(!c.recolorCutin(g.m, 1, p) && p == sheet);                      // 1P のペルソナ
    p = sheet; CHECK(!c.recolorCutin(g.m, 2, p) && p == sheet);                      // 2P の体
    p = sheet; CHECK(c.recolorCutin(g.m, 3, p) && p[2] == tuneColor(sheet[2], {0, 0, -50}) && p[4] == sheet[4]);  // 2P のペルソナ
    for (int i : {-1, 4, 5, 100}) { p = sheet; CHECK(!c.recolorCutin(g.m, i, p) && p == sheet); }                  // コロマル（色を決めていない）と、来ないはずの番号
    CHECK(c.cutinNote(g.m) == "1.2/2 18.2/2 1");
    // 1P がコロマルを使うキャラなら、2P は 1 枚後ろにずれる
    g.m.set<int32_t>(ColorGame::INFO + 0x454, 18); g.m.set<int32_t>(ColorGame::INFO + 0x28 + 0x454, 1);
    p = sheet; CHECK(!c.recolorCutin(g.m, 0, p));
    p = sheet; CHECK(c.recolorCutin(g.m, 1, p));
    p = sheet; CHECK(!c.recolorCutin(g.m, 2, p));
    p = sheet; CHECK(c.recolorCutin(g.m, 3, p) && p[1] == tuneColor(sheet[1], {30, 0, 0}));
    // 元の色が手元に無くても付く
    c.setPaletteSource({});
    p = sheet; for (auto& v : p) v ^= 0x00101010;
    const uint32_t was = p[1];
    CHECK(c.recolorCutin(g.m, 3, p) && p[1] == tuneColor(was, {30, 0, 0}));
    CHECK(g.m.writes == writes);                                                     // ゲームのメモリには書かない
}

static void writeBytes(const std::filesystem::path& p, const std::string& b) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << b;
}
static PaletteFile testPalette(int chara, uint32_t body, uint32_t persona) {
    PaletteFile f;
    f.chara = chara;
    f.name = "名前";
    f.creator = "作者";
    f.pal[0].emplace().fill(body);
    if (persona) f.pal[1].emplace().fill(persona);
    return f;
}
static std::string hplBytes(uint32_t c) {
    std::string b("HPAL", 4);
    b.resize(0x20, '\0');
    for (int i = 0; i < 256; ++i) b.append(reinterpret_cast<const char*>(&c), 4);
    return b;
}

TEST(palette_file_format) {
    PaletteFile f = testPalette(7, 0xFF112233, 0xFF445566);
    f.note = std::string(80, 'x');
    f.pal[5].emplace().fill(0xFF778899);
    const std::string b = serializePalette(f);
    CHECK(b.size() == 8344 && b.substr(0, 6) == "P4U2PL" && b[16] == 7 && static_cast<uint8_t>(b[18]) == 0x23);
    CHECK(static_cast<uint8_t>(b[0x95]) == 0x33 && static_cast<uint8_t>(b[0x98]) == 0xFF);  // B G R A
    std::string err;
    auto g = parsePalette(b, &err);
    CHECK(g && g->chara == 7 && g->name == "名前" && g->creator == "作者" && g->note.size() == 63);
    CHECK(g && g->pal == f.pal);
    // おかしなもの
    for (size_t n : {size_t{0}, size_t{5}, size_t{20}, b.size() - 1, b.size() + 1}) CHECK(!parsePalette(b.size() >= n ? b.substr(0, n) : b + "x", &err));
    std::string x = b; x[16] = 22; CHECK(!parsePalette(x, &err));
    x = b; x[17] = -1; CHECK(!parsePalette(x, &err));
    x = b; x[18] = 0; CHECK(!parsePalette(x, &err));
    x = b; x.replace(0, 8, std::string("IMPLCF\0\0", 8)); err.clear();
    CHECK(!parsePalette(x, &err) && err.find("BBCF") != std::string::npos);
    x = b; x.replace(20, 6, "a\n\xE3\x81" "b\x01"); x[26] = 0;  // 制御文字と、途中で切れた文字は落とす
    g = parsePalette(x, &err); CHECK(g && g->name == "ab");
    f.name = "あいうえおかきくけこさ";                               // 33 バイト。字の途中では切らない
    g = parsePalette(serializePalette(f), &err); CHECK(g && g->name == "あいうえおかきくけこ");
    CHECK(parseHpl(hplBytes(0xFF010203)) && (*parseHpl(hplBytes(0xFF010203)))[9] == 0xFF010203);
    CHECK(!parseHpl(hplBytes(1).substr(1)) && !parseHpl(std::string(0x420, 'x')));
}

TEST(palette_library) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "p4u2im_test_palettes";
    std::error_code ec;
    fs::remove_all(dir, ec);
    PaletteLibrary lib;
    lib.setDir(dir);
    CHECK(lib.makeFolders() && fs::is_directory(dir / "Mitsuru") && fs::is_directory(dir / "Sho (No Persona)"));
    std::set<std::string> folders;
    for (int i = 0; i < kCharaCount; ++i) folders.insert(paletteFolder(i));
    CHECK(folders.size() == static_cast<size_t>(kCharaCount));
    writeBytes(dir / "Mitsuru" / fs::u8path("氷.p4pl"), serializePalette(testPalette(7, 1, 2)));
    writeBytes(dir / "b.p4pl", serializePalette(testPalette(7, 3, 0)));                  // フォルダの外でも、中のキャラ番号で分かる
    writeBytes(dir / "Yukiko" / "red_00.hpl", hplBytes(5));
    writeBytes(dir / "Yukiko" / "red_01.hpl", hplBytes(6));
    writeBytes(dir / "Yukiko" / "plain.hpl", hplBytes(7));
    writeBytes(dir / "ka05_00.hpl", hplBytes(8));                                        // ゲームの中の名前のまま
    writeBytes(dir / "unknown.hpl", hplBytes(9));
    writeBytes(dir / "Mitsuru" / "a;b.p4pl", serializePalette(testPalette(7, 1, 2)));
    writeBytes(dir / "Mitsuru" / "broken.p4pl", "x");
    writeBytes(dir / "Mitsuru" / "Vergil.cfpl", std::string("IMPLCF\0\0", 8) + std::string(8336, 'x'));
    writeBytes(dir / "Mitsuru" / "memo.txt", "x");
    std::vector<std::string> bad;
    lib.refresh(&bad);
    CHECK(bad.size() == 4);
    CHECK(lib.forChara(7).size() == 2 && lib.forChara(3).size() == 2 && lib.forChara(4).size() == 1 && lib.forChara(0).empty());
    const auto* red = lib.find("Yukiko/red.hpl");
    CHECK(red && red->title == "red" && red->file.pal[0] && red->file.pal[1] && !red->file.pal[2] && (*red->file.pal[1])[3] == 6);
    CHECK(lib.find("Mitsuru/氷.p4pl") && !lib.find("") && !lib.find("x"));
    const auto a = lib.save(testPalette(7, 9, 0), "Mitsuru_c01"), b = lib.save(testPalette(7, 10, 0), "Mitsuru_c01");
    CHECK(a && b && *a == "Mitsuru/Mitsuru_c01.p4pl" && *b == "Mitsuru/Mitsuru_c01_2.p4pl");
    lib.refresh();
    CHECK(lib.forChara(7).size() == 4 && lib.find(*b) && (*lib.find(*b)->file.pal[0])[1] == 10);
    fs::remove_all(dir, ec);
}

TEST(palette_file_in_game) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "p4u2im_test_palettes2";
    std::error_code ec;
    fs::remove_all(dir, ec);
    writeBytes(dir / "Yosuke" / "A.p4pl", serializePalette(testPalette(1, 0xFF101010, 0xFF202020)));
    PaletteFile fx = testPalette(1, 0xFF303030, 0);
    fx.pal[2].emplace().fill(0xFF404040);
    writeBytes(dir / "Yosuke" / "B.p4pl", serializePalette(fx));
    writeBytes(dir / "Chie" / "C.p4pl", serializePalette(testPalette(2, 0xFF505050, 0)));
    ColorGame g;
    const uint64_t fxPal = ColorGame::PAL + 0x10000;                 // 1P のエフェクト（3 枚目の表）
    g.m.set<uint64_t>(ColorGame::ITEMS + 8 * (2 * 8 + 2), fxPal);
    g.m.set<int32_t>(fxPal + 0x1048, 256); g.m.set<int32_t>(fxPal + 0x104C, 32);
    for (int i = 0; i < 256; ++i) for (uint64_t at : {uint64_t{0x48}, uint64_t{0x848}}) g.m.set<uint32_t>(fxPal + at + 4 * static_cast<uint64_t>(i), 0xFF0A0A0A);
    Controller c = makeController(g, nullptr);
    std::vector<std::string> bad;
    c.setPaletteDir(dir, &bad); CHECK(bad.empty());
    double t = 0;
    auto run = [&](Controller& k, int n) { for (int i = 0; i < n; ++i) { k.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    auto at = [&](uint64_t pal, bool work, int i) { return g.m.get<uint32_t>(pal + (work ? 0x848 : 0x48) + 4 * static_cast<uint64_t>(i)); };
    const uint64_t body = ColorGame::pal(0, 0), persona = ColorGame::pal(0, 1), other = ColorGame::pal(1, 0);
    g.m.set<uint32_t>(body + 0x848 + 4 * 40, 0xFF010203);           // 選んだメガネの色
    run(c, 20);
    auto value = [&](const char* label) { for (auto& r : c.toolsWindow().rows) if (r.label == label) return r.value; return std::string("?"); };
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    goRow(c, g.m, "カラー"); c.onToolKey(MenuKey::Enter, g.m, &g.m); run(c, 1);
    CHECK(value("パレット") == "ゲームの色");
    goRow(c, g.m, "パレット"); c.onToolKey(MenuKey::Right, g.m, &g.m); run(c, 1);
    CHECK(value("パレット") == "A" && c.colorsChanged());
    CHECK(at(body, false, 1) == 0xFF101010 && at(body, true, 1) == 0xFF101010 && at(persona, true, 1) == 0xFF202020);
    CHECK(at(body, true, 0) == ColorGame::orig(0));                 // 透明の色はそのまま
    CHECK(at(body, true, 40) == 0xFF010203);                        // メガネは選んだ色のまま
    CHECK(at(other, true, 1) == ColorGame::orig(1) && at(fxPal, true, 1) == 0xFF0A0A0A);
    // 次のファイル: ペルソナは無いので元に戻り、エフェクトが変わる。千枝のファイルは出てこない
    c.onToolKey(MenuKey::Right, g.m, &g.m); run(c, 1);
    CHECK(value("パレット") == "B" && at(body, true, 1) == 0xFF303030 && at(persona, true, 1) == ColorGame::orig(1) && at(fxPal, true, 1) == 0xFF404040);
    // ファイルの色の上から調整して、書き出す
    goRow(c, g.m, "明るさ"); for (int i = 0; i < 3; ++i) c.onToolKey(MenuKey::K9, g.m, &g.m);
    run(c, 1);
    const uint32_t tuned = tuneColor(0xFF303030, {0, 0, 30});
    CHECK(tuned != 0xFF303030 && at(body, true, 1) == tuned);
    PaletteColors shown; shown.fill(1);
    c.tintPreview(1, 2, false, shown); CHECK(shown[1] == tuned);
    shown.fill(1); c.tintPreview(1, 3, false, shown); CHECK(shown[1] == 1);
    goRow(c, g.m, "書き出す"); c.onToolKey(MenuKey::Enter, g.m, &g.m);
    CHECK(c.toolsWindow().caption.find("Yosuke/Yosuke_c03.p4pl") != std::string::npos);
    std::ifstream in(dir / "Yosuke" / "Yosuke_c03.p4pl", std::ios::binary);
    std::stringstream ss; ss << in.rdbuf(); in.close();
    auto saved = parsePalette(ss.str(), nullptr);
    CHECK(saved && saved->chara == 1 && saved->pal[0] && (*saved->pal[0])[1] == tuned && saved->pal[1] && (*saved->pal[1])[1] == ColorGame::orig(1) && saved->pal[2] && (*saved->pal[2])[1] == 0xFF404040 && !saved->pal[3]);
    // ゲームが読み直しても付く。設定にも残る
    c.onToolKey(MenuKey::Backspace, g.m, &g.m); c.onToolKey(MenuKey::Backspace, g.m, &g.m);
    g.reload(0, 0); run(c, 15); CHECK(at(body, false, 1) == tuned && at(body, true, 1) == tuned);
    const std::string text = c.saveColors("[colors]\n[files]\n");
    CHECK(text.find("1.2.body = Yosuke/B.p4pl") != std::string::npos && text.find("1.2.body@file = all:0:0:30") != std::string::npos);
    c.releaseColors(g.m, &g.m);
    CHECK(at(body, false, 1) == ColorGame::orig(1) && at(body, true, 1) == ColorGame::orig(1) && at(fxPal, false, 1) == 0xFF0A0A0A && at(fxPal, true, 1) == 0xFF0A0A0A);
    Controller d = makeController(g, nullptr);
    d.loadColors(text); d.setPaletteDir(dir, nullptr); run(d, 20);
    CHECK(at(body, true, 1) == tuned && at(fxPal, true, 1) == 0xFF404040);
    d.releaseColors(g.m, &g.m);
    // ファイルが無くなったら、ゲームの色のまま
    fs::remove(dir / "Yosuke" / "B.p4pl");
    Controller e = makeController(g, nullptr);
    e.loadColors(text); e.setPaletteDir(dir, nullptr); run(e, 20);
    CHECK(at(body, true, 1) == ColorGame::orig(1) && at(fxPal, true, 1) == 0xFF0A0A0A);
    // 自作カラーを「使わない」にしていても、ファイルを選んだら「使う」になる
    g.ini += "\n[color]\nuse = false\n";
    Controller h = makeController(g, nullptr);
    h.setPaletteDir(dir, nullptr); run(h, 20);
    h.onToolAction(Action::ToggleTools, g.m, &g.m);
    goRow(h, g.m, "カラー"); h.onToolKey(MenuKey::Enter, g.m, &g.m); run(h, 1);
    h.takeToolIni();
    goRow(h, g.m, "パレット"); h.onToolKey(MenuKey::Right, g.m, &g.m); run(h, 1);
    const auto on = h.takeToolIni();
    CHECK(at(body, true, 1) == 0xFF101010 && on.size() == 1 && on[0].key == "use" && on[0].value == "true");
    fs::remove_all(dir, ec);
}

TEST(color_edit_single) {
    ColorEdit e;
    e.set({5, 1}, {10, 0, 0});
    e.set({4, 4}, {0, 20, 0});   // 後から部分を変えても、1 色だけの調整が残る
    e.set({}, {0, 0, 5});
    CHECK(e.shown({5, 1}).hue == 10 && e.shown({6, 1}).sat == 20 && e.shown({9, 1}).val == 5 && e.get({6, 1}).zero());
    PaletteColors p; p.fill(0xFF804020);
    const auto o = e.apply(p);
    CHECK(o[5] == tuneColor(p[5], {10, 0, 0}) && o[6] == tuneColor(p[6], {0, 20, 0}) && o[9] == tuneColor(p[9], {0, 0, 5}));
    CHECK(e.touches(4) && !e.touches(8));
}

TEST(color_edit_needs_training) {
    ColorGame g;
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 77);  // 知らないモード
    Controller c = makeController(g, nullptr);
    c.loadColors("[colors]\n1.2.body = all:30:0:0\n");
    for (int i = 0; i < 60; ++i) c.tick(g.m, i / 60.0, 1920, 1080, &g.m);
    CHECK(g.m.get<uint32_t>(ColorGame::pal(0, 0) + 0x48 + 4) == ColorGame::orig(1));
    CHECK(g.m.get<int32_t>(ColorGame::pal(0, 0) + 0x14) == 0 && g.m.get<uint32_t>(ColorGame::HUD) == 4);
}

TEST(tools_frame_meter_modes) {
    ColorGame g;
    Controller c = makeController(g, nullptr);
    double t = 0;
    for (int i = 0; i < 5; ++i) { g.m.set<int64_t>(FakeGame::P1 + 8, i + 1); c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; }
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    goRow(c, g.m, "フレーム");
    (void)c.takeToolIni();
    auto state = [&] { return std::pair{c.view().frameMeter, c.settings().tools.frameStop}; };
    CHECK((state() == std::pair{true, true}));               // 初めは、動きが終わると止まる
    c.onToolKey(MenuKey::Right, g.m, &g.m); CHECK((state() == std::pair{true, false}));
    auto ini = c.takeToolIni();
    CHECK(ini.size() == 1 && ini[0].section == "tools" && ini[0].key == "frame_stop" && ini[0].value == "false");
    c.onToolKey(MenuKey::Right, g.m, &g.m); CHECK((state() == std::pair{false, false}) && c.takeToolIni().empty());
    c.onToolKey(MenuKey::Enter, g.m, &g.m); CHECK((state() == std::pair{true, true}) && c.takeToolIni().size() == 1);
    c.onToolKey(MenuKey::Left, g.m, &g.m); CHECK((state() == std::pair{false, true}) && c.takeToolIni().empty());
    c.onAction(Action::ToggleFrameMeter); CHECK((state() == std::pair{true, true}));   // F3 は入・切だけ
}

TEST(auto_login_asks_once) {
    constexpr uint64_t NET = 0x500000;
    const auto at = AddrExpr::parse("0x500000");
    auto fresh = [&](FakeMemory& m) { for (int i = 0; i < 0x100; i += 4) m.set<int32_t>(NET + i, 0); };
    using St = AutoLogin::State;
    struct Run {
        FakeMemory m; AutoLogin a; double t = 0; int asked = 0;
        void go(const AddrExpr& at, double sec, bool on = true, bool menu = true) { for (const double end = t + sec; t < end; t += 1 / 60.0) { a.tick(m, at, on, menu, t); asked += a.take(); } }
    };
    {   // メニューに着いて少したったら 1 回だけ頼み、つながったら終わり
        Run r; fresh(r.m);
        r.go(at, 5, true, false); CHECK(r.asked == 0);       // まだメニューではない
        r.go(at, 0.4); CHECK(r.asked == 0);
        r.go(at, 0.3); CHECK(r.asked == 1 && r.a.state() == St::Asked);
        r.go(at, 1); r.m.set<int32_t>(NET, 2); r.go(at, 1, true, false); r.m.set<int32_t>(NET, 3); r.go(at, 3);
        CHECK(r.a.state() == St::Asked);
        r.m.set<int32_t>(NET, 1); r.go(at, 0.1); CHECK(r.a.state() == St::Asked);
        r.m.set<int32_t>(NET + 4, 1); r.go(at, 0.1); CHECK(r.a.state() == St::Done && r.a.seconds() > 4 && r.a.seconds() < 6);
        fresh(r.m); r.go(at, 10);                           // あとで切れても、勝手につなぎ直さない
        CHECK(r.asked == 1 && r.m.writes == 0);
    }
    {   // 切ってあれば何もしない。途中で入れたら、その時から
        Run r; fresh(r.m); r.go(at, 5, false); CHECK(r.asked == 0);
        r.go(at, 1); CHECK(r.asked == 1);
    }
    {   // 本人が先につないだ
        Run r; fresh(r.m); r.m.set<int32_t>(NET, 3); r.go(at, 3); CHECK(r.asked == 0 && r.a.state() == St::Waiting);
        r.m.set<int32_t>(NET, 1); r.go(at, 1); CHECK(r.a.state() == St::Done);
        fresh(r.m); r.go(at, 5); CHECK(r.asked == 0);
    }
    {   // 頼みごとが残っている・エラーの状態・番地が読めない
        Run r; fresh(r.m); r.m.set<int32_t>(NET + 0x24, 7); r.go(at, 3); CHECK(r.asked == 0);
        r.m.set<int32_t>(NET + 0x24, 0); r.m.set<int32_t>(NET + 0xA4, 99); r.go(at, 3); CHECK(r.asked == 0);
        r.m.set<int32_t>(NET + 0xA4, 0); r.m.set<int32_t>(NET, 0xD); r.go(at, 3); CHECK(r.asked == 0);
        Run q; q.go(at, 3); q.go(AddrExpr{}, 3); CHECK(q.asked == 0);
    }
    {   // つながらなかったら、くり返さない。切って入れ直したら、もう一度
        Run r; fresh(r.m); r.go(at, 1); CHECK(r.asked == 1);
        r.go(at, 3); CHECK(r.a.state() == St::Failed && r.asked == 1);
        r.go(at, 20); CHECK(r.asked == 1);
        r.go(at, 0.1, false); r.go(at, 1); CHECK(r.asked == 2);
        r.a.refused(); r.go(at, 5); CHECK(r.a.state() == St::Failed && r.asked == 2);
        r.go(at, 0.1, false); r.m.set<int32_t>(NET, 0); r.go(at, 1); r.m.set<int32_t>(NET, 3); r.go(at, 100); CHECK(r.a.state() == St::Failed && r.asked == 3);
    }
    CHECK(!OnlineConfig::fromIni(Ini::parse(""), nullptr).autoLogin && OnlineConfig::fromIni(Ini::parse("[online]\nauto_login=true\n"), nullptr).autoLogin);
}

static UiRow rankGo(const RankEntry& r) {  // 「エントリーする」の行
    for (auto& w : r.window().rows) if (w.kind == UiRow::Kind::Button) return w;
    return {};
}

struct RankWorld {  // ゲームのメニューのまね（頼みごとに、実機の記録と同じ順で応える）
    static constexpr uint64_t NET = 0x500000, ENT = 0x510000, CFM = 0x520000, POP = 0x530000;
    FakeMemory m; RankEntry r; RankEntry::In in; RankEntry::Where at;
    std::vector<int> asked; double t = 0, stepAt = 0; bool answer = true, dead = false; int cursor = 0, presses = 0, saved = 0, redraws = 0, copy = -2, panel = -2; uint32_t last = 0;
    const char *entryName = "NETTSK_RankAskEntry", *cancelName = "NETTSK_RankAskEntryCancel", *popup = entryName;
    // copy = メニューが持つキャラの写し（メニューが出ている間だけ更新される）、panel = 「キャラクター」の欄（開いたときと書き直したときに、写しから作る）
    std::vector<int> regAt;  // 問いに「はい」と答えたときの、登録のキャラ
    RankWorld() {
        for (int i = 0; i < 0x320; i += 4) m.set<int32_t>(NET + i, 0);
        for (int i = 0; i < 0x280; i += 4) m.set<int32_t>(POP + i, 0);
        conds({2, 4, 7, 9, 12, 17});   // ゲームの初めの値
        go(1, 1); m.set<int32_t>(NET + 0x2F4, -1); m.set<int32_t>(ENT, 0); m.set<int32_t>(CFM, 0);
        at = {AddrExpr::parse("0x500000"), AddrExpr::parse("0x510000"), AddrExpr::parse("0x520000"), AddrExpr::parse("0x530000")};
        in.on = in.loggedIn = in.menu = in.scene = true;
    }
    void conds(std::array<int, 6> v) { for (int i = 0; i < 6; ++i) m.set<int32_t>(NET + 0xFC + 4 * i, v[i]); }
    std::array<int, 6> conds() const { std::array<int, 6> v; for (int i = 0; i < 6; ++i) v[i] = m.get<int32_t>(NET + 0xFC + 4 * i); return v; }
    int reg(int i) const { return m.get<int32_t>(NET + 0x2F4 + 4 * i); }
    void go(int state, int step, int win = 0) { m.set<int32_t>(NET, state); m.set<int32_t>(NET + 4, step); m.set<int32_t>(NET + 0xDC, win); m.set<int32_t>(NET + 0x1C, 1); stepAt = t; }
    void open(bool on) { for (int i = 0; i < 32; ++i) m.set<char>(POP + 0x20 + i, i < static_cast<int>(strlen(popup)) ? popup[i] : 0); m.set<int32_t>(POP + 0x230, on); m.set<int32_t>(POP + 0x274, cursor); }
    void frame() {
        in.now = t += 1 / 60.0;
        const int state = m.get<int32_t>(NET), step = m.get<int32_t>(NET + 4);
        in.menu = in.menu && state == 1;
        saved += r.tick(m, &m, at, in);
        if (r.takeRedraw()) { ++redraws; panel = copy; CHECK(state == 4 && step == 0x1C && m.writes > 0); }   // 欄を書き直すのは、メニューが見えていて、登録を書いたとき
        if (m.get<int32_t>(NET + 0xDC) == 7) copy = reg(0);   // ゲームの更新は mod のあと
        in.pressed = false;
        if (const int what = r.take()) {
            asked.push_back(what);
            if (!dead && what == 6) { go(4, reg(0) >= 0 ? 0x1C : 0x20, reg(0) >= 0 ? 7 : 8); panel = copy; }
            if (!dead && what == 0x12) {
                const bool again = m.get<int32_t>(ENT) == 1;   // エントリー中なら、取り消しの問い
                go(4, again ? 0x1E : 0x1D, 7);
                popup = again ? cancelName : entryName;
                open(true);
            }
        }
        const uint32_t b = r.press(), edge = b & ~last;
        last = b;
        if (edge) ++presses;
        if ((step == 0x1D || step == 0x1E) && m.get<int32_t>(POP + 0x230)) {
            if (edge & 3) m.set<int32_t>(POP + 0x274, 0);
            if (edge & 0x2000) { const bool yes = m.get<int32_t>(POP + 0x274) == 0 && answer; open(false); if (yes) { m.set<int32_t>(ENT, step == 0x1D ? 1 : 3); regAt.push_back(reg(0)); } go(4, 0x1C, 7); }
        }
    }
    void sec(double s) { for (int i = 0, n = static_cast<int>(s * 60 + 0.5); i < n; ++i) frame(); }
};

TEST(rank_entry_runs_the_game_menu) {
    using P = RankEntry::Phase; using E = RankEntry::End;
    const auto pick = RankPick::parse("0, 1, 27, 0, 15, 7");
    CHECK(pick && pick->who() == "0, 1, 27, 0, 15, 7" && pick->text() == "0, 1, 27, 0, 15, 7, 0, 0, 1, 0, 0, 0");
    {   // 画面を出し、5 秒待ってから、選んだ内容で始める
        RankWorld x; x.r.setPick(pick);
        x.sec(0.3); CHECK(x.r.phase() == P::Idle);
        x.sec(0.3); CHECK(x.r.open() && x.m.writes == 0 && uiText(x.r.window())[1].find("秒後に") != std::string::npos);
        x.sec(4.5); CHECK(x.r.open() && x.m.writes == 0 && x.asked.empty());
        x.sec(4); CHECK(x.r.end() == E::Entered && x.r.runs() == 1 && (x.asked == std::vector<int>{6, 0x12}) && x.presses == 1 && x.m.writes == 1 && x.saved == 0 && x.redraws == 1 && x.panel == 22);
        CHECK(x.reg(0) == 22 && x.reg(1) == 27 && x.reg(2) == 1 && x.reg(3) == 0 && x.reg(4) == 15 && x.reg(5) == 7);  // 実機で登録された値と同じ
        CHECK(!x.r.notice().empty());
        x.go(1, 1); x.m.set<int32_t>(RankWorld::ENT, 0); x.in.menu = true; x.sec(20);   // 起動してから 1 回だけ。あとは何も書かない
        CHECK(x.r.phase() == P::Idle && x.asked.size() == 2 && x.m.writes == 1 && x.r.notice().empty());
    }
    {   // カーソルが「いいえ」にあれば動かしてから。決定が D の設定でも B の設定でも、設定のほうを押す
        RankWorld x; x.r.setPick(pick); x.cursor = 1; x.sec(12); CHECK(x.r.end() == E::Entered && x.presses == 2);
        RankWorld y; y.r.setPick(pick); y.m.set<int32_t>(RankWorld::CFM, 1); y.sec(12); CHECK(y.last != 0x2000 && y.r.end() != E::Entered && y.r.runs() == 1);
    }
    {   // 待っている間に押せば止まる。最初の 1 回では、何も決まらない
        for (int how = 0; how < 3; ++how) {
            RankWorld x; x.r.setPick(pick); x.sec(2); CHECK(x.r.open());
            if (how == 0) x.r.onKey(MenuKey::Enter); else if (how == 1) x.in.pressed = true; else x.in.held = 0x4000;
            x.sec(0.1); x.in.held = 0; x.sec(20);
            CHECK(x.r.open() && x.m.writes == 0 && x.asked.empty() && uiText(x.r.window())[1].find("秒後に") == std::string::npos);
            CHECK(x.r.onKey(MenuKey::Enter) == RankEntry::Change::None); x.sec(3); CHECK(x.r.end() == E::Entered);   // もう一度押せば始まる
        }
        RankWorld x; x.r.setPick(pick); x.sec(2); x.r.onKey(MenuKey::Backspace); CHECK(x.r.open()); x.r.onKey(MenuKey::Backspace); CHECK(!x.r.open());
        x.sec(20); CHECK(x.asked.empty() && x.m.writes == 0);
        RankWorld y; y.r.setPick(pick); y.sec(2); y.in.menu = false; y.sec(1); y.in.menu = true; y.sec(10); CHECK(y.asked.empty() && y.m.writes == 0);   // メニューから離れた
    }
    {   // 始まらない: 切ってある・自動ログインではない・ほかの画面・もうエントリーしている・書けない
        for (int how = 0; how < 5; ++how) {
            RankWorld x; x.r.setPick(pick);
            if (how == 0) x.in.on = false;
            if (how == 1) x.in.loggedIn = false;
            if (how == 2) x.in.busy = true;
            if (how == 3) x.m.set<int32_t>(RankWorld::ENT, 1);
            if (how == 4) x.go(6, 0x3F);
            x.sec(10); CHECK(x.r.phase() == P::Idle && x.m.writes == 0 && x.asked.empty());
        }
        RankWorld x; x.r.setPick(pick); x.at.entry = AddrExpr{}; x.sec(10); CHECK(x.r.phase() == P::Idle && x.m.writes == 0);
    }
    {   // 途中でやめる: 本人が押した・応えない・知らない小窓・断られた・別の場所へ行った
        for (int how = 0; how < 6; ++how) {
            RankWorld x; x.r.setPick(pick);
            if (how == 1) x.dead = true;
            if (how == 2) x.entryName = "NETTSK_RankAskEntryCancel";
            if (how == 3) x.answer = false;
            if (how == 5) x.cursor = 7;
            x.sec(0.5); x.r.onKey(MenuKey::Up); x.r.onKey(MenuKey::Enter); x.sec(0.2);
            if (how == 0) { CHECK(x.r.running()); x.in.held = 0x2000; }
            if (how == 4) x.go(4, 0x20, 8);
            x.sec(0.1); x.in.held = 0; x.sec(15);
            CHECK(x.r.phase() == P::Idle && x.r.runs() == 1 && x.r.end() == (how == 0 ? E::Stopped : E::Failed));
            CHECK(x.m.get<int32_t>(RankWorld::ENT) == 0 && x.m.writes == 1 && x.presses == (how == 3 ? 1 : 0));
            x.sec(20); CHECK(x.r.runs() == 1 && x.r.notice().empty());
        }
    }
}

TEST(rank_entry_swaps_while_entered) {
    using P = RankEntry::Phase; using E = RankEntry::End;
    auto make = [](RankWorld& x) {   // 鳴上でエントリーして、ランクマッチのメニューで待っている
        x.in.on = false;
        const int v[] = {0, 3, 0, 3, -1, 7};
        for (int i = 0; i < 6; ++i) x.m.set<int32_t>(RankWorld::NET + 0x2F4 + 4 * i, v[i]);
        x.m.set<int32_t>(RankWorld::ENT, 1); x.go(4, 0x1C, 7);
        x.sec(1); x.saved = 0; x.m.writes = 0;
    };
    auto change = [](RankWorld& x) { x.r.openPage(false); x.r.onKey(MenuKey::Down); x.r.onKey(MenuKey::Right); };  // 最初の行はキャラ
    auto go = [&](RankWorld& x) { while (!rankGo(x.r).selected) x.r.onKey(MenuKey::Down); x.r.onKey(MenuKey::Enter); };
    {
        RankWorld x; make(x); CHECK(x.r.atRankMenu() && x.r.pick().c.chara == 0);
        change(x); x.sec(0.1); CHECK(x.r.open() && x.m.writes == 0 && x.asked.empty() && x.r.pick().who() != "0, 0, 3, 3, -1, 7");
        CHECK(rankGo(x.r).enabled && rankGo(x.r).label == "この内容でエントリーし直す");
        const int want = netCharOf(x.r.pick().c.chara, x.r.pick().c.shadow);
        go(x); CHECK(x.r.running()); const double from = x.t;
        while (x.r.running() && x.t < from + 20) { x.frame(); if (x.m.get<int32_t>(RankWorld::ENT) == 1) CHECK(x.m.writes == (x.regAt.empty() ? 0 : 1)); }   // エントリーしている間は書かない
        CHECK(x.r.end() == E::Entered && x.r.swapping() && x.t - from < 4 && (x.asked == std::vector<int>{0x12, 0x12}) && x.presses == 2 && x.m.writes == 1);
        CHECK(x.redraws == 1 && x.panel == want); CHECK((x.regAt == std::vector<int>{0, want}) && x.reg(0) == want && x.m.get<int32_t>(RankWorld::ENT) == 1);
        const auto mine = x.r.pick().text(); x.sec(5); CHECK(x.saved == 0 && x.r.pick().text() == mine && x.asked.size() == 2);
    }
    {   // メインメニューからでも。取り消していれば、解除の問いは出ない
        RankWorld x; make(x); change(x); x.go(1, 1); x.in.menu = true; x.sec(1); go(x); x.sec(6);
        CHECK(x.r.end() == E::Entered && (x.asked == std::vector<int>{6, 0x12, 0x12}) && x.m.writes == 1 && x.panel == x.reg(0));
        RankWorld y; make(y); y.m.set<int32_t>(RankWorld::ENT, 3); change(y); y.sec(0.1); go(y); y.sec(4);
        CHECK(y.r.end() == E::Entered && !y.r.swapping() && y.asked.size() == 1 && y.m.writes == 1 && y.redraws == 1 && y.panel == y.reg(0));
    }
    {   // 相手が見つかったら、画面を閉じて何もしない。見つかっている間は始められない
        RankWorld x; make(x); change(x); x.sec(0.1); x.in.others = true; x.frame(); CHECK(!x.r.open());
        x.r.openPage(false); x.sec(0.1); CHECK(x.r.open() && !rankGo(x.r).enabled); go(x); x.sec(3); CHECK(x.asked.empty() && x.m.writes == 0 && x.presses == 0);
        RankWorld y; make(y); change(y); y.sec(0.1); go(y); y.sec(0.2); y.in.others = true; y.sec(5); CHECK(y.r.end() == E::Stopped && y.asked.empty() && y.m.writes == 0 && y.presses == 0);
        RankWorld z; make(z); z.m.set<int32_t>(RankWorld::ENT, 2); change(z); z.sec(0.1); go(z); z.sec(3); CHECK(z.r.open() && z.asked.empty() && z.m.writes == 0);
    }
    for (int how = 0; how < 5; ++how) {   // 途中でうまくいかないとき。取り消したあとなら、そう伝える
        RankWorld x; make(x);
        if (how == 0) x.answer = false;
        if (how == 1) x.cancelName = "NETTSK_RankAskEntry";
        if (how == 2) x.entryName = "NETTSK_RankAskReturnMode";
        change(x); x.sec(0.1); go(x);
        if (how == 3) { x.sec(0.2); x.in.held = 0x4000; x.frame(); }
        if (how == 4) { while (x.m.get<int32_t>(RankWorld::ENT) == 1 && x.t < 60) x.frame(); x.sec(0.1); x.in.held = 0x4000; x.frame(); }
        x.in.held = 0;
        for (int i = 0; i < 1200 && x.r.running(); ++i) x.frame();
        const bool cancelled = how == 2 || how == 4;
        CHECK(x.r.phase() == P::Idle && x.r.end() == (how >= 3 ? E::Stopped : E::Failed) && x.r.swapping() == cancelled);
        CHECK((x.r.notice().find("前のエントリーは解除しました") == 0) == cancelled && x.m.get<int32_t>(RankWorld::ENT) == (cancelled ? 3 : 1) && x.m.writes == (how == 2 ? 1 : 0));
    }
}

TEST(rank_entry_pick_and_remember) {
    using C = RankEntry::Change;
    const int shadow[] = {22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 10, 32, 12, 33, 34, 15, 16, 35, 36, 19, 20, 21};   // ゲームの表（0x1400FBE20）
    for (int c = 0; c < kCharaCount; ++c) CHECK(netCharOf(c, true) == shadow[c] && netCharOf(c, false) == c);
    CHECK(naviName(7) == "鳴上 悠" && naviName(0) == "久慈川 りせ" && naviName(6) == "山岸 風花" && naviName(19) == "？" && naviName(-1) == "？");
    for (auto bad : {"", "1", "0, 0, 0, 0, 0", "22, 0, 0, 0, 0, 0", "0, 0, 32, 0, 0, 0", "0, 0, 0, -1, 0, 0", "0, 0, 0, 0, -2, 0", "0, 0, 0, 0, 0, 19", "0, 0, 0, 0, 0, x", "0, 0, 0, 0, 0, 0, 0", "999999, 0, 0, 0, 0, 0", "0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0", "0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0", "0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0", "0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 0"}) CHECK(!RankPick::parse(bad));
    CHECK(!RankPick::parse("10, 1, 0, 0, -1, 0")->c.shadow);
    {   // はじめては、数えずに画面だけ出す。選んだ内容は保存する
        RankWorld x; x.sec(10); CHECK(x.r.open() && !x.r.known() && x.m.writes == 0 && x.asked.empty());
        CHECK(x.r.onKey(MenuKey::Right) == C::Pick && x.r.pick().c.chara == 1 && x.r.known());
        x.r.onKey(MenuKey::Down); CHECK(x.r.onKey(MenuKey::Right) == C::Pick && x.r.pick().c.shadow);
        x.r.onKey(MenuKey::Down); x.r.setColors(28); CHECK(x.r.onKey(MenuKey::Left) == C::Pick && x.r.pick().c.color == 27 && x.r.pick().c.persona == 27);
        for (int i = 0; i < 3; ++i) x.r.onKey(MenuKey::Down);
        CHECK(x.r.onKey(MenuKey::Right) == C::Pick && x.r.pick().navi == 8);
        for (int i = 0; i < 7; ++i) x.r.onKey(MenuKey::Down);
        CHECK(x.r.onKey(MenuKey::Left) == C::Auto && !x.r.autoOn());
        x.r.onKey(MenuKey::Down); CHECK(x.r.onKey(MenuKey::Right) == C::None && x.r.onKey(MenuKey::Enter) == C::None && x.r.running());
        x.sec(0.1); CHECK(x.reg(0) == 23 && x.reg(1) == 27 && x.reg(5) == 8);
    }
    {   // メインメニューでなければ、内容は変えられるが始められない
        RankWorld x; x.in.on = false; x.r.setPick(RankPick::parse("0, 0, 0, 0, -1, 7")); x.go(6, 0x3F); x.sec(1);
        x.r.openPage(false); x.sec(1); CHECK(x.r.open() && !rankGo(x.r).enabled);
        CHECK(x.r.onKey(MenuKey::Enter) == C::None && x.r.open());
        x.go(1, 1); x.in.menu = true; x.sec(1); CHECK(rankGo(x.r).enabled);
    }
    {   // ゲームのキャラ選択で決めた内容を覚える。画面で選び直した内容は、前の登録で上書きしない
        RankWorld x; x.in.on = false; x.r.setPick(RankPick::parse("5, 0, 0, 0, -1, 7"));
        const int v[] = {22, 27, 1, 0, 15, 7};
        for (int i = 0; i < 6; ++i) x.m.set<int32_t>(RankWorld::NET + 0x2F4 + 4 * i, v[i]);
        x.sec(1); CHECK(x.saved == 0);
        x.go(4, 0x1C, 7); x.sec(1); CHECK(x.saved == 1 && x.r.pick().who() == "0, 1, 27, 0, 15, 7");
        x.r.openPage(false); x.r.onKey(MenuKey::Up); x.r.onKey(MenuKey::Right); x.r.close(); const auto mine = x.r.pick().text();
        x.sec(1); CHECK(x.saved == 1 && x.r.pick().text() == mine);
        x.m.set<int32_t>(RankWorld::NET + 0x2F4, 99); x.sec(1); CHECK(x.saved == 1);      // おかしな値は覚えない
        x.m.set<int32_t>(RankWorld::NET + 0x2F4, 3); x.sec(1); CHECK(x.saved == 2 && x.r.pick().c.chara == 3 && !x.r.pick().c.shadow && x.m.writes == 0);
    }
    const auto c = OnlineConfig::fromIni(Ini::parse("[online]\nrank_entry=true\nrank_pick=0, 1, 27, 0, 15, 7\n"), nullptr);
    CHECK(c.rankEntry && RankPick::parse(c.rankPick) && !OnlineConfig::fromIni(Ini::parse(""), nullptr).rankEntry);
}

TEST(rank_entry_search_conditions) {
    using C = RankEntry::Change; using E = RankEntry::End; using V = std::array<int, 6>;
    auto down = [](RankWorld& x, int n) { for (int i = 0; i < n; ++i) x.r.onKey(MenuKey::Down); };
    auto top = [](RankWorld& x) { x.r.openPage(false); x.r.onKey(MenuKey::Down); };   // 「エントリーする」の次は、先頭の行
    {   // 前の版の設定（6 個だけ）も読める。条件はゲームの初めの値
        const auto old = RankPick::parse("4, 1, 8, 7, -1, 10");
        CHECK(old && old->cond == (V{0, 0, 1, 0, 0, 0}) && RankPick::parse("4, 1, 8, 7, -1, 10, 1, 1, 2, 2, 4, 1")->cond == (V{1, 1, 2, 2, 4, 1}));
    }
    {   // 画面で選んだ条件でエントリーする。並びはゲームの画面と同じ
        RankWorld x; x.in.on = false; x.r.setPick(RankPick::parse("0, 0, 0, 0, -1, 7")); x.sec(1); top(x); x.sec(0.1);
        const auto w = x.r.window();
        CHECK(w.rows[6].kind == UiRow::Kind::Section && w.rows[7].label == "エントリー形式" && w.rows[8].label == "エリア" && w.rows[9].label == "通信速度" && w.rows[10].label == "段位" && w.rows[11].label == "PSR" && w.rows[12].label == "試合完遂率");
        CHECK(w.rows[7].value == "ポップアップで連絡" && w.rows[10].value == "自分と同じくらいの段位");
        down(x, 6); CHECK(x.r.onKey(MenuKey::Right) == C::Pick && x.r.pick().cond[0] == 1 && x.r.window().rows[7].value == "クイック");
        down(x, 2); CHECK(x.r.onKey(MenuKey::Left) == C::Pick && x.r.pick().cond[4] == 4 && x.r.window().rows[9].value == "アンテナ 4 のみ");
        down(x, 1); CHECK(x.r.onKey(MenuKey::K7) == C::Pick && x.r.pick().cond[2] == 0);
        CHECK(x.conds() == (V{2, 4, 7, 9, 12, 17}) && x.m.writes == 0);   // 選んだだけでは書かない
        down(x, 4); CHECK(rankGo(x.r).selected); x.r.onKey(MenuKey::Enter); x.sec(4);
        CHECK(x.r.end() == E::Entered && x.conds() == (V{3, 4, 6, 9, 16, 17}) && x.m.writes == 2);
        const auto mine = x.r.pick().text(); x.sec(2); CHECK(x.saved == 0 && x.r.pick().text() == mine);
    }
    {   // ゲームが起動のたびに戻す初めの値では、覚えた条件を消さない。ゲームの画面で変えたら覚える
        RankWorld x; x.in.on = false; x.r.setPick(RankPick::parse("0, 0, 0, 0, -1, 7, 0, 0, 0, 0, 2, 0"));
        for (int i = 0; i < 6; ++i) x.m.set<int32_t>(RankWorld::NET + 0x2F4 + 4 * i, i == 4 ? -1 : i == 5 ? 7 : 0);
        x.go(4, 0x1C, 7); x.sec(1); CHECK(x.saved == 0 && x.r.pick().cond == (V{0, 0, 0, 0, 2, 0}));
        x.go(4, 0x21, 9); x.sec(0.5); x.conds({2, 4, 8, 9, 12, 17}); x.go(4, 0x1C, 7); x.sec(0.5);
        CHECK(x.saved == 1 && x.r.pick().cond == (V{0, 0, 2, 0, 0, 0}));
        x.go(0, 0); x.sec(0.2); x.conds({2, 4, 7, 9, 12, 17}); x.go(4, 0x1C, 7); x.sec(1);   // つなぎ直して戻っても、消さない
        CHECK(x.saved == 1 && x.r.pick().cond == (V{0, 0, 2, 0, 0, 0}) && x.m.writes == 0);
    }
    {   // 知らない番号が入っていたら、何も書かずにやめる
        RankWorld x; x.r.setPick(RankPick::parse("0, 0, 0, 0, -1, 7")); x.conds({2, 4, 5, 9, 12, 17}); x.sec(8);
        CHECK(x.r.end() == E::Failed && x.m.writes == 0 && x.asked.empty());
    }
}

TEST(tools_hud_bgm_graphics) {
    ColorGame g;
    Controller c = makeController(g, nullptr);
    double t = 0;
    int64_t frame = 0;
    auto run = [&](int n, bool moving = true) {
        for (int i = 0; i < n; ++i) { if (moving) g.m.set<int64_t>(FakeGame::P1 + 8, ++frame); c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; }
    };
    auto hud = [&] { return g.m.get<uint32_t>(ColorGame::HUD); };
    run(5);
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    CHECK(rowOf(c.toolsWindow(), "曲") < 0);         // 使えると分かるまでは出さない
    c.setBgmUsable(true);
    goRow(c, g.m, "曲");
    CHECK(!c.takeBgm());
    c.onToolKey(MenuKey::Right, g.m, &g.m); CHECK(!c.takeBgm());   // 選んだだけでは鳴らさない
    c.onToolKey(MenuKey::Enter, g.m, &g.m);
    auto id = c.takeBgm();
    CHECK(id && *id == 9 && !c.takeBgm());
    CHECK(c.scene().setBgm(g.m, g.m, 9) && g.m.get<int32_t>(ToolGame::INFO + 0x4AC) == 9);
    c.onToolKey(MenuKey::Right, g.m, &g.m); c.onToolKey(MenuKey::Enter, g.m, &g.m);
    id = c.takeBgm(); CHECK(id && *id == 5);                        // 端まで行ったら最初へ
    goRow(c, g.m, "体力ゲージ"); c.onToolKey(MenuKey::Enter, g.m, &g.m); run(1);
    CHECK(hud() == 5);                                              // ほかのビットは変えない
    c.onToolKey(MenuKey::Enter, g.m, &g.m); run(1); CHECK(hud() == 4);
    c.onToolKey(MenuKey::Enter, g.m, &g.m); run(1); CHECK(hud() == 5);
    c.releaseHud(g.m, &g.m); CHECK(hud() == 4);
    g.m.set<uint32_t>(ColorGame::HUD, 5); run(3); CHECK(hud() == 5);  // ゲームが立てた印は消さない
    g.m.set<uint32_t>(ColorGame::HUD, 4);
    (void)c.takeToolIni();
    goRow(c, g.m, "垂直同期"); c.onToolKey(MenuKey::Right, g.m, &g.m);
    CHECK(c.settings().graphics.vsync == 0);
    c.onToolKey(MenuKey::Right, g.m, &g.m); CHECK(c.settings().graphics.vsync == 1);
    c.onToolKey(MenuKey::Right, g.m, &g.m); CHECK(c.settings().graphics.vsync == -1);
    c.onToolKey(MenuKey::Left, g.m, &g.m); CHECK(c.settings().graphics.vsync == 1);
    const auto ch = c.takeToolIni();
    CHECK(ch.size() == 4 && ch[3].key == "vsync" && ch[3].value == "on");
    CHECK(Settings::fromIni(Ini::parse("[graphics]\nvsync = off\n"), nullptr).graphics.vsync == 0);
    CHECK(Settings::fromIni(Ini::parse("[graphics]\nvsync = game\n"), nullptr).graphics.vsync == -1);
}

TEST(reserved_keys) {
    uint8_t t[256];
    for (auto& x : t) x = 0x72;                      // 本物の表と同じ並びの一部
    for (int i = 0; i < 26; ++i) t['A' + i] = static_cast<uint8_t>(i);
    t[0x09] = 57; t[0x08] = 65; t[0x24] = 73; t[0x70] = 38;
    const KeySet k = keySet(t, {0x09, 0x24, 0x70, 0x90, 0, 300});
    CHECK(k.has(57) && k.has(73) && k.has(38));      // TAB（= START）・HOME・F1
    CHECK(!k.has(65) && !k.has(20) && !k.has(0));    // Backspace（= SELECT）・U・A は渡す
    CHECK(!k.has(0x72) && !k.has(-1) && !k.has(200));
    const KeySet none = keySet(t, {});
    for (int i = 0; i < 128; ++i) CHECK(!none.has(i));
}

TEST(tools_menu) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "p4im_test_tools";
    std::error_code ec;
    fs::remove_all(dir, ec);
    ToolGame g;
    Controller c = makeController(g, nullptr);
    c.setRecordDir(dir);
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    run(5);
    // SELECT: キャラ → ダミー → 道具 → キャラ（この試験ではキャラの画面は開けないので飛ばす）
    c.switchMenu(g.m); CHECK(c.menuOpen());
    c.switchMenu(g.m); CHECK(c.toolsOpen() && !c.menuOpen());
    c.switchMenu(g.m); CHECK(!c.toolsOpen() && c.menuOpen());
    c.switchMenu(g.m); CHECK(c.toolsOpen());
    c.onToolKey(MenuKey::Backspace, g.m, &g.m); CHECK(!c.anyMenuOpen());
    c.switchMenu(g.m); CHECK(c.toolsOpen());          // 最後に使ったもの
    auto go = [&](const char* label, const char* value = "") {
        const int to = rowOf(c.toolsWindow(), label, value);
        CHECK(to >= 0);
        for (int i = 0; i < 40; ++i) {
            const auto w = c.toolsWindow();
            int at = 0, n = 0;
            for (auto& r : w.rows) if (r.kind == UiRow::Kind::Field || r.kind == UiRow::Kind::Button) { if (r.selected) at = n; ++n; }
            if (at == to) return;
            c.onToolKey(MenuKey::Down, g.m, &g.m);
        }
        CHECK(false);
    };
    auto slot = [&](int n) { return ToolGame::REC + static_cast<uint64_t>(n - 1) * 0x12D4; };
    auto putSlot = [&](int n, InputFrames f) {
        g.m.set<int32_t>(slot(n) + 16, static_cast<int32_t>(f.size()));
        for (size_t i = 0; i < f.size(); ++i) g.m.set<uint16_t>(slot(n) + 20 + 2 * i, f[i]);
    };
    // メモリー 2 → ファイル → メモリー 3、左右の入れ替え
    putSlot(2, {6, 6, 6 | 0x40, 5});
    go("メモリー"); c.onToolKey(MenuKey::Right, g.m, &g.m); run(1);
    go("保存", "ファイルに残す"); c.onToolKey(MenuKey::Enter, g.m, &g.m);
    CHECK(c.lastMessage() == "保存しました");
    go("メモリー"); c.onToolKey(MenuKey::Right, g.m, &g.m); run(1);
    go("読み込み", "メモリー 3 に入れる"); c.onToolKey(MenuKey::Enter, g.m, &g.m); run(1);
    CHECK(g.m.get<int32_t>(slot(3) + 16) == 4 && g.m.get<uint16_t>(slot(3) + 24) == (6 | 0x40));
    go("左右"); c.onToolKey(MenuKey::Enter, g.m, &g.m);
    CHECK(g.m.get<uint16_t>(slot(3) + 24) == (4 | 0x40) && g.m.get<uint16_t>(slot(2) + 24) == (6 | 0x40));
    // 編集: 最初の区間を 1F 延ばして戻る。SELECT なら変えずに戻る
    go("編集"); c.onToolKey(MenuKey::Enter, g.m, &g.m);
    CHECK(c.toolsWindow().title == "録画の編集");
    c.onToolKey(MenuKey::Right, g.m, &g.m); c.switchMenu(g.m);
    CHECK(c.toolsOpen() && g.m.get<int32_t>(slot(3) + 16) == 4);
    c.onToolKey(MenuKey::Enter, g.m, &g.m); c.onToolKey(MenuKey::Right, g.m, &g.m); c.onToolKey(MenuKey::Backspace, g.m, &g.m);
    CHECK(c.toolsOpen() && g.m.get<int32_t>(slot(3) + 16) == 5);
    // 操作する側の切り替え: パッドの番号と「自分が動かす側」を一緒に変える。もう一度で戻る
    go("操作する側"); c.onToolKey(MenuKey::Enter, g.m, &g.m); run(1);
    CHECK(g.m.get<int32_t>(ToolGame::INFO + 0xC64) == 1 && g.m.get<int32_t>(ToolGame::INFO + 0xC68) == 0);
    CHECK(g.m.get<int32_t>(ToolGame::INFO + 0x4A4) == 1);
    go("操作する側", "2P"); c.onToolKey(MenuKey::Enter, g.m, &g.m); run(1);
    CHECK(g.m.get<int32_t>(ToolGame::INFO + 0xC64) == 0 && g.m.get<int32_t>(ToolGame::INFO + 0xC68) == 1);
    CHECK(g.m.get<int32_t>(ToolGame::INFO + 0x4A4) == 0);
    // ボタンの割り当て: 決定のボタンが離れてから、同時に押したものを登録する。← で消す
    c.takeToolIni();
    go("ボタン"); c.onToolKey(MenuKey::Enter, g.m, &g.m);
    CHECK(c.toolsWindow().title == "ボタンの割り当て");
    c.onPad(0x1000, g.m, &g.m);
    c.onToolKey(MenuKey::Enter, g.m, &g.m);
    CHECK(c.capturing());
    for (uint32_t b : {0x1000u, 0u, 0x2000000u, 0x2001000u, 0x1000u, 0u}) c.onPad(b, g.m, &g.m);
    CHECK(!c.capturing());
    auto ini = c.takeToolIni();
    CHECK(ini.size() == 1 && ini[0].section == "keys" && ini[0].key == "pad_save_state" && ini[0].value == "0x2001000");
    CHECK(c.toolsWindow().rows[1].value == "SELECT + A");
    c.onToolKey(MenuKey::Left, g.m, &g.m);
    CHECK(c.takeToolIni().at(0).value == "0" && c.toolsWindow().rows[1].value == "なし");
    c.onToolKey(MenuKey::Backspace, g.m, &g.m);
    // 再起動: 2 回押したときだけ。ほかのキーを押すと取り消し
    const auto last = [&] { return c.toolsWindow().rows.back(); };
    go("ゲームを再起動"); c.onToolKey(MenuKey::Enter, g.m, &g.m);
    CHECK(last().label != "ゲームを再起動" && !c.consumeRestart());
    c.onToolKey(MenuKey::Up, g.m, &g.m);
    CHECK(last().label == "ゲームを再起動");
    go("ゲームを再起動"); c.onToolKey(MenuKey::Enter, g.m, &g.m); c.onToolKey(MenuKey::Enter, g.m, &g.m);
    CHECK(c.consumeRestart() && !c.consumeRestart() && !c.toolsOpen());
    // 対戦が始まったら閉じる。オンラインで開いても、出るのは mod 自身の設定だけ
    c.onToolAction(Action::ToggleTools, g.m, &g.m); CHECK(c.toolsOpen());
    g.m.set<int32_t>(FakeGame::MAIN + 0x1000, 9);
    run(3);
    CHECK(!c.toolsOpen());
    c.onToolAction(Action::ToggleTools, g.m, &g.m); CHECK(c.toolsOpen());
    const auto net = c.toolsWindow();
    for (const char* no : {"一時停止", "コマ送り", "番号", "メモリー", "判定", "フレーム", "操作する側", "体力ゲージ"}) CHECK(rowOf(net, no) < 0);
    CHECK(rowOf(net, "言語 / Language") >= 0 && rowOf(net, "ボタン") >= 0);
    fs::remove_all(dir, ec);
}

TEST(tools_open_anywhere) {
    ColorGame g;
    Controller c = makeController(g, nullptr);
    c.setBgmUsable(true);
    c.setPaletteSource([](int ch, int col, bool persona, PaletteColors& p) {
        for (int i = 0; i < 256; ++i) p[static_cast<size_t>(i)] = ColorGame::orig(i);
        return ch == 0 && col == 3 && !persona;
    });
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i) { c.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; } };
    auto mode = [&](int v) { g.m.set<int32_t>(FakeGame::MAIN + 0x1000, v); };
    auto row = [&](const char* label) { for (auto& r : c.toolsWindow().rows) if (r.label == label) return r; return UiRow{}; };
    auto press = [&](const char* label, MenuKey k) { goRow(c, g.m, label); c.onToolKey(k, g.m, &g.m); };
    // メニュー: 曲の一覧はキャラ選択を開くまで無い
    mode(0);
    g.m.set<int32_t>(ColorGame::SEL + 0x740, 0);
    run(130);
    CHECK(c.perm().category == ModeCategory::Menu && c.perm().sound && !c.perm().cosmetic && !c.perm().overlay && !c.perm().trainingWrites);
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    CHECK(c.toolsOpen() && !row("曲").enabled);
    c.onToolKey(MenuKey::Backspace, g.m, &g.m);
    g.m.set<int32_t>(ColorGame::SEL + 0x740, 3);
    run(130);
    auto ini = c.takeToolIni();
    CHECK(ini.size() == 1 && ini[0].key == "bgm_owned" && ini[0].value == "5, 7, 9");
    CHECK(Settings::fromIni(Ini::parse("[tools]\nbgm_owned = 5, 7, x, 9\n"), nullptr).tools.bgmOwned == (std::vector<int>{5, 7, 9}));
    const int before = g.m.writes;
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    CHECK(row("曲").enabled);
    press("曲", MenuKey::Enter);
    CHECK(c.takeBgm().value_or(-1) == 7);
    // カラー: キャラと番号を選んで直す。メニューでは何も書かない
    press("カラー", MenuKey::Enter);
    CHECK(row("対象").value == "キャラを選ぶ" && c.toolsWindow().preview.chara == 0 && !c.toolsWindow().atRight);
    goRow(c, g.m, "カラー");
    for (int i = 0; i < 3; ++i) c.onToolKey(MenuKey::Right, g.m, &g.m);
    press("部分", MenuKey::Right);
    CHECK(!row("部分").swatches.empty() && c.toolsWindow().preview.color == 3);
    press("部分", MenuKey::Left);
    for (int i = 0; i < 3; ++i) press("色合い", MenuKey::K9);
    CHECK(c.colorsChanged() && c.saveColors("[colors]\n").find("0.3.body = all:30:0:0") != std::string::npos);
    press("対象", MenuKey::Right);
    CHECK(row("対象").value == "キャラを選ぶ");
    press("キャラ", MenuKey::Right); goRow(c, g.m, "カラー"); c.onToolKey(MenuKey::Left, g.m, &g.m);  // 陽介の 3 番（元の色は分からないまま）
    CHECK(!row("部分").enabled && row("色合い").enabled);
    for (int i = 0; i < 3; ++i) press("色合い", MenuKey::K9);
    run(60);
    CHECK(g.m.writes == before && c.toolsOpen());
    // 場面が変わったら閉じる。オフラインの対戦なら、1P（陽介の 3 番）に付く
    mode(3); run(60);
    CHECK(!c.toolsOpen() && c.perm().cosmetic && !c.perm().trainingWrites);
    const auto body = [&] { return g.m.get<uint32_t>(ColorGame::pal(0, 0) + 0x48 + 4); };
    CHECK(body() == tuneColor(ColorGame::orig(1), {30, 0, 0}));
    c.onToolAction(Action::ToggleTools, g.m, &g.m); press("カラー", MenuKey::Enter);
    CHECK(row("対象").value == "1P キャラ" && c.toolsWindow().atRight);
    c.onToolKey(MenuKey::Backspace, g.m, &g.m); c.onToolKey(MenuKey::Backspace, g.m, &g.m);
    // オンライン: 「付けない」なら何も書かない。付けるなら、同期する範囲の外にある色だけ
    g.ini += "\n[color]\nonline = false\n";
    const std::string mine = c.saveColors("[colors]\n");
    g.reload(0, 0);
    mode(9);
    auto online = [&](bool on) {
        std::string ini = g.ini;
        if (on) ini.replace(ini.rfind("online = false"), 14, "online = true");
        FakeGame f;
        f.ini = ini;
        Controller d = makeController(f, nullptr);
        d.loadColors(mine);
        const int w = g.m.writes;
        for (int i = 0; i < 60; ++i) { d.tick(g.m, t, 1920, 1080, &g.m); t += 1.0 / 60; }
        CHECK(!d.perm().sound && !d.perm().cosmetic && d.perm().cosmeticOnline && !d.perm().overlay && !d.perm().trainingWrites);
        return g.m.writes - w;
    };
    CHECK(online(false) == 0 && body() == ColorGame::orig(1));
    const uint64_t list = FakeGame::MAIN + 0x20000 + 0x600;
    const auto ptr = g.m.get<uint64_t>(list);
    g.m.set<uint64_t>(list, ColorGame::pal(0, 0) - 0x10);     // 色の表が、同期する範囲に入っている
    CHECK(online(true) == 0 && body() == ColorGame::orig(1));
    g.m.set<uint64_t>(list, 1);                               // 範囲の一覧が読めない
    CHECK(online(true) == 0);
    g.m.set<uint64_t>(list, ptr);
    CHECK(online(true) > 0 && body() == tuneColor(ColorGame::orig(1), {30, 0, 0}));
}

// 2 人をつなぐ偽の通信
struct FakeNet {
    struct End : ShareTransport {
        FakeNet* net = nullptr;
        uint64_t id = 0;
        std::vector<std::pair<uint64_t, std::string>> box;
        int sent = 0;
        size_t biggest = 0;
        uint64_t selfId() override { return id; }
        bool send(uint64_t to, const std::string& b) override {
            ++sent;
            biggest = std::max(biggest, b.size());
            for (auto& e : net->end) if (e.id == to) e.box.push_back({id, b});
            return true;
        }
        bool receive(uint64_t* from, std::string* b) override {
            if (box.empty()) return false;
            *from = box.front().first; *b = box.front().second;
            box.erase(box.begin());
            return true;
        }
    } end[2];
    FakeNet() { for (int i = 0; i < 2; ++i) { end[i].net = this; end[i].id = 0x0110000100000010ull + static_cast<uint64_t>(i); } }
};

TEST(share_limits) {
    // 1 通の大きさ
    CHECK(shareSizeOk(1) && shareSizeOk(2048) && !shareSizeOk(2049) && !shareSizeOk(0) && !shareSizeOk(-1) && !shareSizeOk(1ll << 32));
    FakeNet n;
    Share b;
    ShareLook lb;
    lb.chara = 5; lb.color = 3;
    const uint64_t A = n.end[0].id, stranger = 0x0110000100000099ull;
    double t = 0;
    auto drain = [&](uint64_t peer) { do { b.tick(t, n.end[1], peer, &lb, -1); t += 1.0 / 60; } while (!n.end[1].box.empty()); };
    auto put = [&](int type, const std::string& body, uint64_t from) {
        std::string m("P4IM\x01", 5);
        m += static_cast<char>(type); m += static_cast<char>(body.size() & 255); m += static_cast<char>(body.size() >> 8);
        n.end[1].box.push_back({from, m + body});
    };
    auto song = [&](int id, uint64_t from) { put(5, std::string{static_cast<char>(id), 0}, from); };
    // 頭と長さは正しくても、大きすぎる 1 通は使わない
    song(4, A); put(5, std::string(2041, '\x05'), A); put(1, std::string(60000, 'x'), A); drain(A);
    CHECK(b.peerBgm() == 4 && !b.connected());
    // 1 試合に読むのは 2000 通まで（ここまでに 3 通）。ほかの人からのものは数えないし、使わない
    for (int i = 0; i < 2500; ++i) song(9, stranger);
    drain(A); CHECK(b.peerBgm() == 4);
    for (int i = 3; i < 1999; ++i) song(5, A);
    song(6, A); drain(A); CHECK(b.peerBgm() == 6);           // ちょうど 2000 通目
    song(7, A); drain(A); CHECK(b.peerBgm() == 6);           // 2001 通目からは読まない
    put(1, "", A); drain(A); CHECK(!b.connected());
    b.reset(); song(8, A); drain(A); CHECK(b.peerBgm() == 8);  // 次の試合では、また読む
}

TEST(share_protocol) {
    FakeNet n;
    Share a, b;
    ShareLook la, lb;
    la.chara = 1; la.color = 2; la.pal[0].emplace().fill(0xFF112233); la.pal[7].emplace().fill(0xFF445566);
    lb.chara = 5; lb.color = 3;
    double t = 0;
    auto run = [&](int k, bool withB = true) { for (int i = 0; i < k; ++i, t += 1.0 / 60) { a.tick(t, n.end[0], n.end[1].id, &la, 7); if (withB) b.tick(t, n.end[1], n.end[0].id, &lb, -1); } };
    // 相手が入れていなければ、名乗る 1 通だけ
    run(600, false);
    CHECK(n.end[0].sent == 1 && !a.connected());
    run(120);
    CHECK(a.connected() && b.connected() && b.peerLook() && *b.peerLook() == la && a.peerLook() && *a.peerLook() == lb);
    CHECK(b.peerBgm() == 7 && a.peerBgm() == -1 && n.end[0].biggest < 1100);
    // 変えていなければ、もう送らない。変えたら送り直す
    const int s0 = n.end[0].sent;
    run(600); CHECK(n.end[0].sent == s0);
    la.pal[0]->fill(0xFF000001); run(300);
    CHECK(*b.peerLook() == la);
    // こわれたもの・知らない人からのものは捨てる
    const ShareLook keep = *b.peerLook();
    auto raw = [&](int type, std::string body, uint64_t from) {
        std::string m("P4IM\x01", 5);
        m += static_cast<char>(type); m += static_cast<char>(body.size() & 255); m += static_cast<char>(body.size() >> 8);
        n.end[1].box.push_back({from, m + body});
    };
    const uint64_t A = n.end[0].id;
    n.end[1].box.push_back({A, ""}); n.end[1].box.push_back({A, "P4IM"}); n.end[1].box.push_back({A, std::string(2000, 'x')});
    raw(3, std::string("\x01\x00\x63\x02\x00\x00", 6), A);                    // 居ないキャラ
    raw(3, std::string("\x01\x00\x01\x02\xff\xff", 6), A);                    // 無い表
    raw(4, std::string("\x01\x00\x09\x00", 4) + std::string(1024, 'z'), A);     // 範囲の外の番号
    raw(4, std::string("\x01\x00\x00\x00", 4) + std::string(100, 'z'), A);      // 短い
    raw(3, std::string("\x01\x00\x01\x02\x00\x00", 6), 0x0110000100000099ull);  // 別の人
    raw(5, std::string("\x05\x00", 2), 0x0110000100000099ull);
    raw(99, "", A);
    run(60);
    CHECK(*b.peerLook() == keep && b.peerBgm() == 7);
    // 途中から始め直した相手にも、また届く
    b.reset(); run(300);
    CHECK(b.connected() && b.peerLook() && *b.peerLook() == la);
}

TEST(bgm_pack_bytes) {
    // XACT 本体が受け付けて鳴らすことを確かめた形（1 バイトも違わないこと）
    std::vector<uint8_t> v(kBgmPackExtra + 4000, 0xCC);
    for (size_t i = 0; i < 4000; ++i) v[kBgmPcmAt + i] = static_cast<uint8_t>(i * 7);
    const size_t n = finishBgmPack(v.data(), "p4u2im_music_0", 4000, 44100, 2);
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; ++i) h = (h ^ v[i]) * 0x100000001b3ull;
    CHECK(n == 4608 && h == 0x9261c946e1f8cc57ull);
    CHECK(!finishBgmPack(v.data(), "", 4000, 44100, 2) && !finishBgmPack(v.data(), std::string(25, 'a'), 4000, 44100, 2));
    CHECK(!finishBgmPack(v.data(), "a", 0, 44100, 2) && !finishBgmPack(v.data(), "a", 4001, 44100, 2) && !finishBgmPack(v.data(), "a", 4000, 44100, 6));
    // 音量: 大きすぎる曲は下げ、小さい曲は割れる手前まで上げる
    CHECK(std::abs(bgmGain(0.44, 1) - 0.5) < 1e-9 && std::abs(bgmGain(0.11, 0.33) - 2) < 1e-9 && std::abs(bgmGain(0.05, 0.99) - 1) < 1e-9 && bgmGain(0, 0) == 1);
}

TEST(music_files_and_tools) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "p4im_music_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "sub");
    auto put = [&](const char* n) { std::ofstream(dir / fs::u8path(n)) << "x"; };
    for (auto n : {"b #1; 50%.mp3", "曲.M4A", "sub/a.wav", "memo.txt", "c.ogg"}) put(n);
    MusicFiles f;
    CHECK((f.refresh(), f.ids().empty()));
    f.setDir(dir);
    f.refresh();
    CHECK(f.ids().size() == 3);
    const int b = f.find("b #1; 50%.mp3"), a = f.find("sub/a.wav");
    CHECK(isMusicFile(b) && f.title(b) == "b #1; 50%" && f.title(a) == "a" && f.title(f.find("曲.M4A")) == "曲" && f.find("memo.txt") < 0);
    // 足しても消しても、同じ曲は同じ番号
    put("0.flac");
    fs::remove(dir / "sub" / "a.wav");
    f.refresh();
    CHECK(f.ids().size() == 3 && f.find("b #1; 50%.mp3") == b && !f.has(a) && f.title(a).empty() && f.path(a).empty());
    CHECK(unescapeName(escapeName("b #1; 50%=\"曲.mp3")) == "b #1; 50%=\"曲.mp3" && escapeName("a#;.mp3") == "a%23%3B.mp3" && unescapeName("100%") == "100%");
    const Ini ini = Ini::parse(Ini::setValue("[online]\n", "online", "bgm_file", escapeName("b #1; 50%.mp3")));
    CHECK(OnlineConfig::fromIni(ini, nullptr).bgmFile == "b #1; 50%.mp3" && OnlineConfig::fromIni(ini, nullptr).bgm == -1);

    // ツールで選べる。ゲームの曲の後ろに並ぶ
    ColorGame g;
    Controller c = makeController(g, nullptr);
    c.setBgmUsable(true);
    c.music().setDir(dir);
    double t = 0;
    auto run = [&](int k) { for (int i = 0; i < k; ++i, t += 1.0 / 60) { g.m.set<int32_t>(FakeGame::P1 + 8, static_cast<int32_t>(t * 60)); c.tick(g.m, t, 1920, 1080, &g.m); } };
    auto shown = [&](const char* label) { for (auto& r : c.toolsWindow().rows) if (r.label == std::string(label)) return r.value; return std::string(); };
    run(200);
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    CHECK(shown("曲を追加") == "ファイルを選ぶ");
    goRow(c, g.m, "曲を追加");
    c.onToolKey(MenuKey::Enter, g.m, &g.m);
    CHECK(c.consumeMusicPick() && !c.consumeMusicPick());
    // 選んだ曲は、画面を開き直さなくても選ばれて鳴る。取り消したら何も変わらない
    c.musicAdded(g.m, {}, false);
    CHECK(!c.takeBgm());
    const fs::path outside = fs::temp_directory_path() / "p4im_music_test_src";
    fs::remove_all(outside);
    fs::create_directories(outside);
    auto src = [&](const char* n, const char* text) { std::ofstream(outside / fs::u8path(n)) << text; return outside / fs::u8path(n); };
    const std::string added = importMusic(src("新曲.mp3", "one"), dir);
    CHECK(added == "新曲.mp3" && fs::exists(dir / fs::u8path(added)) && fs::exists(outside / fs::u8path("新曲.mp3")));
    CHECK(importMusic(outside / fs::u8path("新曲.mp3"), dir) == "新曲.mp3");                         // 同じ中身は写さない
    CHECK(importMusic(src("新曲.mp3", "two"), dir) == "新曲 (2).mp3");                               // 名前だけ同じ。前の曲は消さない
    { std::ifstream in(dir / fs::u8path("新曲.mp3")); std::string s; in >> s; CHECK(s == "one"); }
    CHECK(importMusic(dir / fs::u8path("新曲.mp3"), dir) == "新曲.mp3");                             // もうフォルダの中にある
    CHECK(importMusic(src("memo.txt", "x"), dir).empty() && importMusic(outside / "none.mp3", dir).empty());
    c.musicAdded(g.m, {added}, false);
    CHECK(shown("曲") == "新曲");
    { const auto got = c.takeBgm(); CHECK(got && c.music().title(*got) == "新曲"); }
    c.musicAdded(g.m, {}, true);
    CHECK(!c.takeBgm() && c.lastMessage() == "追加できない曲がありました");
    for (auto n : {"新曲.mp3", "新曲 (2).mp3"}) fs::remove(dir / fs::u8path(n));
    fs::remove_all(outside);
    c.musicAdded(g.m, {}, false);
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    goRow(c, g.m, "曲");
    for (int i = 0; i < 10 && shown("曲") != "曲"; ++i) c.onToolKey(MenuKey::Right, g.m, &g.m);
    CHECK(shown("曲") == "曲");
    c.onToolKey(MenuKey::Enter, g.m, &g.m);
    auto id = c.takeBgm();
    CHECK(id && isMusicFile(*id) && c.music().title(*id) == "曲");
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    run(200);
    CHECK(!c.takeBgm());
    auto savedSong = [&] { std::string v = "-"; for (auto& x : c.takeToolIni()) if (x.key == "training_bgm_file") v = x.value; return v; };
    CHECK(savedSong() == escapeName("曲.M4A") && savedSong() == "-");
    // キャラを変えて読み直したら、もう一度鳴らす
    auto reload = [&] {
        const auto p = g.m.get<uint64_t>(FakeGame::MAIN + 0x2000);
        g.m.set<uint64_t>(FakeGame::MAIN + 0x2000, 0);
        run(30);
        g.m.set<uint64_t>(FakeGame::MAIN + 0x2000, p);
        run(100);
        return c.takeBgm();
    };
    CHECK(reload() == id);
    CHECK(!c.takeBgm());
    g.m.set<int32_t>(ToolGame::INFO + 0x4AC, 5);
    CHECK(reload() == id);
    // 次に起動したときも、トレーニングに入ると鳴る。1 回だけ
    auto fresh = [&](const std::string& name) {
        ColorGame h;
        h.ini.insert(h.ini.find("[tools]\n") + 8, "training_bgm_file = " + escapeName(name) + "\n");
        Controller d = makeController(h, nullptr);
        d.setBgmUsable(true);
        d.music().setDir(dir);
        d.music().refresh();
        std::vector<std::string> got;
        auto go = [&](int k, int mode) {
            h.m.set<int32_t>(FakeGame::MAIN + 0x1000, mode);
            for (int i = 0; i < k; ++i, t += 1.0 / 60) { h.m.set<int32_t>(FakeGame::P1 + 8, static_cast<int32_t>(t * 60)); d.tick(h.m, t, 1920, 1080, &h.m); if (auto x = d.takeBgm()) got.push_back(d.music().title(*x)); }
        };
        go(300, 5);
        const size_t first = got.size();
        d.bgmFailed();                       // 鳴らせなくても、同じトレーニングの間は繰り返さない
        go(300, 5);
        CHECK(got.size() == first);
        go(700, 0); go(300, 5);             // 出て、入り直した
        CHECK(got.size() == first * 2);
        return got;
    };
    CHECK((fresh("曲.M4A") == std::vector<std::string>{"曲", "曲"}));
    CHECK(fresh("消した曲.mp3").empty() && fresh("").empty());
    // HOME の画面で選んでも、覚えて鳴らす。ゲームの曲に戻したら忘れる
    {
        ColorGame h;
        constexpr uint64_t I = ToolGame::INFO;
        h.ini.insert(h.ini.find("[scene]\n") + 8, "char_change = true\nnet = $main+0x48000\nvs_ctr = $main+0x48800\ntasks = $main+0x48900\nload_task_vtable = 1\n");
        for (uint64_t o = 0x454; o < 0x4A4; o += 4) h.m.set<int32_t>(I + o, 0);
        h.m.set<int32_t>(I + 0x8C, 2); h.m.set<int32_t>(I + 0x90, 9); h.m.set<int32_t>(I + 0x94, 12); h.m.set<int32_t>(I + 0xBD0, 0); h.m.set<int32_t>(FakeGame::MAIN + 0x48000 + 0x2D4, 0);
        h.m.set<int32_t>(FakeGame::MAIN + 0x48000, 0);
        Controller d = makeController(h, nullptr);
        d.setBgmUsable(true);
        d.music().setDir(dir);
        auto go = [&](int k) { std::string got; for (int i = 0; i < k; ++i, t += 1.0 / 60) { h.m.set<int32_t>(FakeGame::P1 + 8, static_cast<int32_t>(t * 60)); d.tick(h.m, t, 1920, 1080, &h.m); if (auto x = d.takeBgm()) got += d.music().title(*x) + ";"; } return got; };
        auto saved = [&] { std::string v = "-"; for (auto& x : d.takeToolIni()) if (x.key == "training_bgm_file") v = x.value; return v; };
        auto choose = [&](const std::string& want) {
            h.m.set<int32_t>(I + 0xBD0, 0);
            d.toggleCharMenu(h.m);
            CHECK(d.scene().menuOpen());
            for (int i = 0; i < 11; ++i) d.onCharKey(MenuKey::Down, h.m, &h.m);
            auto now = [&] { for (auto& r : d.scene().menuWindow().rows) if (r.label == "曲") return r.value; return std::string(); };
            for (int i = 0; i < 10 && now() != want; ++i) d.onCharKey(MenuKey::Right, h.m, &h.m);
            CHECK(now() == want);
            d.onCharKey(MenuKey::Enter, h.m, &h.m); d.onCharKey(MenuKey::Enter, h.m, &h.m);
            CHECK(!d.scene().menuOpen());
        };
        CHECK(go(200).empty());
        choose("曲");
        CHECK(saved() == escapeName("曲.M4A") && h.m.get<int32_t>(I + 0x4AC) == 7 && go(100).empty() && go(300) == "曲;" && go(300).empty());
        choose(bgmName(9));
        CHECK(saved().empty() && h.m.get<int32_t>(I + 0x4AC) == 9 && go(400).empty());
    }
    {   // タイトル画面（一覧に無いモード）でも追加できる。鳴らしはしない
        ColorGame h;
        Controller d = makeController(h, nullptr);
        d.setBgmUsable(true);
        d.music().setDir(dir);
        h.m.set<int32_t>(FakeGame::MAIN + 0x1000, 99);
        for (int i = 0; i < 10; ++i) d.tick(h.m, i / 60.0, 1920, 1080, &h.m);
        CHECK(d.perm().category == ModeCategory::Unknown && !d.pauseUsable());
        d.onToolAction(Action::ToggleTools, h.m, &h.m);
        goRow(d, h.m, "曲を追加");
        d.onToolKey(MenuKey::Enter, h.m, &h.m);
        CHECK(d.consumeMusicPick());
        d.musicAdded(h.m, {"曲.M4A"}, false);
        CHECK(!d.takeBgm() && d.toolsWindow().caption == "曲を追加しました");
    }
    // ツールでゲームの曲を選び直したら、もう鳴らさない
    (void)c.takeToolIni();
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    goRow(c, g.m, "曲");
    CHECK(shown("曲") == "曲");
    for (int i = 0; i < 10 && shown("曲") != bgmName(7); ++i) c.onToolKey(MenuKey::Right, g.m, &g.m);
    c.onToolKey(MenuKey::Enter, g.m, &g.m);
    CHECK(c.takeBgm() == 7 && savedSong().empty());
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    CHECK(!reload());
    fs::remove_all(dir);
}

TEST(share_in_online_match) {
    ColorGame g[2];
    FakeNet n;
    constexpr uint64_t R = FakeGame::ROOM, Q = FakeGame::MATCH, S0 = 0x220000000ull, S1 = 0x220001000ull;
    std::unique_ptr<Controller> c[2];
    double t = 0;
    int64_t frame = 0;
    for (int p = 0; p < 2; ++p) {
        auto& m = g[p].m;
        for (uint64_t s : {S0, S1}) for (int i = 0; i < 0x80; ++i) m.set<uint8_t>(s + i, 0);
        m.set<uint32_t>(S0 + 0x38, 2); m.set<uint32_t>(S1 + 0x38, 3);
        m.set<uint64_t>(S0 + 8, n.end[0].id); m.set<uint64_t>(S1 + 8, n.end[1].id);
        m.set<uint64_t>(R + 0x189B0, S0); m.set<uint64_t>(R + 0x189B8, S1); m.set<uint64_t>(R + 0x18978, p ? S1 : S0);
        m.set<int32_t>(ToolGame::INFO + 0x47C, 1);  // 2 人とも花村の同じカラー（同じ番号でも、側ごとに別の色になる）
        m.set<int32_t>(Q + 0x240, 1); m.set<int32_t>(Q + 0x2D4, 1);
        m.set<int32_t>(FakeGame::MAIN + 0x1000, 8);
        std::string own = "[tools]\n";
        g[p].ini.insert(g[p].ini.find(own) + own.size(), p ? "bgm_owned = 5, 7\n" : "bgm_owned = 5, 7, 9\n");
        own = "[online]\n";
        g[p].ini.insert(g[p].ini.find(own) + own.size(), p ? "bgm = 7\n" : "");
        c[p] = std::make_unique<Controller>(makeController(g[p], nullptr));
        c[p]->setShareTransport(&n.end[p]);
        c[p]->setBgmUsable(true);
        c[p]->loadColors(p ? "[colors]\n1.2.body = all:-60:0:0\n" : "[colors]\n1.2.body = all:30:0:0\n1.2.persona = all:90:0:0\n");
    }
    std::vector<int> songs[2];
    auto run = [&](int k) {
        for (int i = 0; i < k; ++i, t += 1.0 / 60) {
            ++frame;
            for (int p = 0; p < 2; ++p) {
                g[p].m.set<int64_t>(FakeGame::P1 + 8, frame);
                c[p]->tick(g[p].m, t, 1920, 1080, &g[p].m);
                if (auto id = c[p]->takeBgm()) songs[p].push_back(*id);
            }
        }
    };
    auto body = [&](int p, int side, int sub = 0) { return g[p].m.get<uint32_t>(ColorGame::pal(side, sub) + 0x48 + 4); };
    const uint32_t a = tuneColor(ColorGame::orig(1), {30, 0, 0}), b = tuneColor(ColorGame::orig(1), {-60, 0, 0}), pe = tuneColor(ColorGame::orig(1), {90, 0, 0});
    run(400);
    CHECK(c[0]->share().connected() && c[1]->share().connected());
    for (int p = 0; p < 2; ++p) CHECK(body(p, 0) == a && body(p, 1) == b && body(p, 0, 1) == pe && body(p, 1, 1) == ColorGame::orig(1));
    // カットインも、1P は 1P の色、2P は 2P の色になる（相手の色は、届いた色）
    for (int p = 0; p < 2; ++p) {
        PaletteColors sheet;
        for (size_t i = 0; i < 256; ++i) sheet[i] = ColorGame::orig(static_cast<int>(i));
        const uint32_t want[4] = {a, pe, b, ColorGame::orig(1)};
        for (int i = 0; i < 4; ++i) { PaletteColors s = sheet; CHECK(c[p]->recolorCutin(g[p].m, i, s) == (i != 3)); CHECK(s[1] == want[i] && s[0] == sheet[0]); }
    }
    // 届いた色で、キャラやエフェクトを透明にはできない。エフェクトの色も届く
    {
        FakeNet n2;
        FakeGame f;
        f.ini = g[0].ini;
        const uint64_t fx = ColorGame::pal(1, 3);  // 2P のエフェクトの表（1 枚）
        g[0].m.set<uint64_t>(ColorGame::ITEMS + 0x1000 + 8 * (2 * 8 + 3), fx);
        g[0].m.set<int32_t>(fx + 0x1048, 256); g[0].m.set<int32_t>(fx + 0x104C, 32);
        g[0].reload(1, 3);
        Controller d = makeController(f, nullptr);
        d.setShareTransport(&n2.end[0]);
        Share other;
        ShareLook l;
        l.chara = 1; l.color = 2;
        l.pal[0].emplace().fill(0x00123456);
        l.pal[3].emplace().fill(0x00654321);
        for (int i = 0; i < 300; ++i, t += 1.0 / 60) { d.tick(g[0].m, t, 1920, 1080, &g[0].m); other.tick(t, n2.end[1], n2.end[0].id, &l, -1); }
        CHECK(body(0, 1) == ((ColorGame::orig(1) & 0xFF000000) | 0x123456));
        CHECK(g[0].m.get<uint32_t>(ColorGame::pal(1, 3) + 0x48) == ColorGame::orig(0));  // 0 番は元のまま
        CHECK(g[0].m.get<uint32_t>(ColorGame::pal(1, 3) + 0x48 + 4) == ((ColorGame::orig(1) & 0xFF000000) | 0x654321));
        for (int i = 0; i < 300; ++i, t += 1.0 / 60) { l.pal[0].reset(); l.pal[3].reset(); d.tick(g[0].m, t, 1920, 1080, &g[0].m); other.tick(t, n2.end[1], n2.end[0].id, &l, -1); }
        CHECK(body(0, 1) == b);  // この mod が最初に見た色（前の Controller が付けた色）に戻る
        run(60);
    }
    for (auto& x : c) {                              // ログの文: 自分と相手の色の数・画面に付いた数・曲
        const std::string s = x->shareNote();
        CHECK((s.find("カラー 3（変えた色の表 2") != std::string::npos && s.find("カラー 3（変えた色の表 1") != std::string::npos));
        CHECK(s.find("相手") != std::string::npos && s.find(bgmName(7)) != std::string::npos && s.find("書けなかった") == std::string::npos);
        CHECK(s.find("画面に付いた数 0") == std::string::npos);
    }
    CHECK(songs[0] == std::vector<int>{7} && songs[1] == std::vector<int>{7});  // 片方が選んだ曲が、両方で 1 回鳴る
    // 両方が選んだら 1P の曲。相手が持っていない曲は、相手のほうでは鳴らない
    auto pick = [&](int p, const char* title) {
        c[p]->onToolAction(Action::ToggleTools, g[p].m, &g[p].m);
        goRow(*c[p], g[p].m, "対戦中の曲");
        for (int i = 0; i < 5; ++i) {
            for (auto& r : c[p]->toolsWindow().rows) if (r.label == std::string("対戦中の曲") && r.value == title) i = 9;
            if (i < 9) c[p]->onToolKey(MenuKey::Right, g[p].m, &g[p].m);
        }
        c[p]->onToolAction(Action::ToggleTools, g[p].m, &g[p].m);
    };
    pick(0, bgmName(5).c_str()); run(120);
    CHECK(songs[0].back() == 5 && songs[1].back() == 5);
    pick(0, bgmName(9).c_str()); run(120);
    CHECK(songs[0].back() == 9 && songs[1].back() == 7);
    // 札の番号が自分のものと違えば、何も送らない。「しない」でも送らない
    for (int off = 0; off < 2; ++off) {
        FakeNet n2;
        std::string ini = g[0].ini;
        if (off) ini.insert(ini.find("[online]\n") + 9, "share = off\n");
        else n2.end[0].id += 0x100;
        FakeGame f;
        f.ini = ini;
        Controller d = makeController(f, nullptr);
        d.setShareTransport(&n2.end[0]);
        for (int i = 0; i < 200; ++i, t += 1.0 / 60) d.tick(g[0].m, t, 1920, 1080, &g[0].m);
        CHECK(n2.end[0].sent == 0 && (!off || d.online().link().other == 0));
    }
}

// 2 人とも設定がオンで、2 人とも読み込みが終わったときだけ、オンラインの対戦カードを飛ばす
struct CardPair {
    static constexpr uint64_t R = FakeGame::ROOM, Q = FakeGame::MATCH, S0 = 0x220000000ull, S1 = 0x220001000ull;
    static constexpr uint64_t VS = FakeGame::MAIN + 0x50000, LIST = 0x230000000ull, INFO = ToolGame::INFO;
    ColorGame g[2];
    FakeNet n;
    std::unique_ptr<Controller> c[2];
    double t = 0;
    int count = 0;
    CardPair(const char* on0, const char* on1) {
        for (int p = 0; p < 2; ++p) {
            auto& m = g[p].m;
            for (uint64_t s : {S0, S1}) for (int i = 0; i < 0x80; ++i) m.set<uint8_t>(s + i, 0);
            m.set<uint32_t>(S0 + 0x38, 2); m.set<uint32_t>(S1 + 0x38, 3);
            m.set<uint64_t>(S0 + 8, n.end[0].id); m.set<uint64_t>(S1 + 8, n.end[1].id);
            m.set<uint64_t>(R + 0x189B0, S0); m.set<uint64_t>(R + 0x189B8, S1); m.set<uint64_t>(R + 0x18978, p ? S1 : S0);
            m.set<uint8_t>(R + 0x18468, 2);
            m.set<int32_t>(Q + 0x240, 1); m.set<int32_t>(Q + 0x2D4, 1); m.set<int32_t>(Q + 0x2D8, 0);
            m.set<int32_t>(FakeGame::MAIN + 0x1000, 8);
            m.set<int32_t>(INFO + 0x8C, 0); m.set<int32_t>(INFO + 0x90, 4); m.set<int32_t>(INFO + 0x94, 7);
            m.set<int32_t>(VS + 4, 0); m.set<int32_t>(VS + 8, 0x1E4); m.set<int32_t>(VS + 0x190, 0x1000);  // 前の試合のカードの残り
            m.set<uint64_t>(FakeGame::MAIN + 0x58000, LIST); m.set<uint64_t>(LIST + 8, LIST + 0x1000);
            m.set<uint64_t>(LIST + 0x1018, LIST + 0x2000);
            m.set<uint64_t>(LIST + 0x2000, FakeGame::MAIN + 0x599250); m.set<uint64_t>(LIST + 0x2008, 0);
            m.set<int32_t>(LIST + 0x2000 + 0x79AC, 2); m.set<int32_t>(LIST + 0x2000 + 0x79B4, 0);
            auto put = [&](const std::string& sec, const std::string& text) { g[p].ini.insert(g[p].ini.find(sec) + sec.size(), text); };
            put("[online]\n", p ? on1 : on0);
            put("[scene]\n", "vs_skip = true\nvs_skip_auto = true\nvs_skip_modes = 4, 9\nnet = $main+0x130000\nvs_ctr = $main+0x50000\ntasks = $main+0x58000\nload_task_vtable = 0x599250\n");
            c[p] = std::make_unique<Controller>(makeController(g[p], nullptr));
            c[p]->setShareTransport(&n.end[p]);
        }
    }
    void run(int k, bool with1 = true) {
        for (int i = 0; i < k; ++i, t += 1.0 / 60) {
            ++count;
            for (int p = 0; p < (with1 ? 2 : 1); ++p) {
                auto& m = g[p].m;
                if (m.get<int32_t>(INFO + 0x94) == 0xB && !(flags(p) & 0x1000)) m.set<int32_t>(VS + 8, count);
                c[p]->setPressed(true);
                c[p]->tick(m, t, 1920, 1080, &m);
            }
        }
    }
    int32_t flags(int p) { return g[p].m.get<int32_t>(VS + 0x190); }
    void scene(int s) { for (auto& x : g) { x.m.set<int32_t>(INFO + 0x94, s); if (s == 0xB) x.m.set<int32_t>(VS + 0x190, 0); } }
    void loaded(int p, int v = 3) { g[p].m.set<int32_t>(LIST + 0x2000 + 0x79B4, v); }
    int skipped(int p) { return c[p]->scene().onlineSkipped(); }
};
TEST(online_card_skip_needs_both) {
    const char *on = "card_skip = true\n", *alone = "card_skip = true\nshare = off\n";
    {
        CardPair x(on, alone);                       // 共有を切っていても、カードだけで使える
        x.run(120);
        CHECK(x.c[0]->share().peerCard() == 1 && x.c[1]->share().peerCard() == 1);
        CHECK(!x.skipped(0) && !x.skipped(1));       // キャラ選択では何もしない
        x.scene(0xB); x.run(60);
        CHECK(x.flags(0) == 0 && x.flags(1) == 0);   // 2 人とも読み込み中
        x.loaded(0); x.run(60);
        CHECK(x.flags(0) == 0 && x.flags(1) == 0);   // 片方だけ終わった。ボタンや vs_skip_auto でも飛ばない
        x.loaded(1); x.run(3);
        CHECK(x.flags(0) == 0x1000 && x.flags(1) == 0x1000 && x.skipped(0) == 1 && x.skipped(1) == 1);
        x.scene(0xC); x.run(200);
        CHECK(x.skipped(0) == 1 && x.skipped(1) == 1);
        // 次の試合。前の試合の合図では飛ばない
        x.loaded(0, 0); x.loaded(1, 0);
        x.scene(7); x.run(60);
        CHECK(x.c[0]->share().peerCard() == 1);
        x.scene(0xB); x.loaded(0); x.run(60);
        CHECK(x.flags(0) == 0);
        x.loaded(1); x.run(3);
        CHECK(x.skipped(0) == 2 && x.skipped(1) == 2);
    }
    {
        CardPair x(on, alone);                       // 途中で部屋の情報が切れて、つなぎ直しても同じ
        x.run(60);
        for (auto& e : x.g) e.m.set<int32_t>(CardPair::Q + 0x2D4, 0);
        x.run(60);
        for (auto& e : x.g) e.m.set<int32_t>(CardPair::Q + 0x2D4, 1);
        x.run(120); x.scene(0xB); x.loaded(0); x.loaded(1); x.run(5);
        CHECK(x.skipped(0) == 1 && x.skipped(1) == 1);
    }
    auto never = [&](const char* a, const char* b, auto&& change) {
        CardPair x(a, b);
        change(x);
        x.run(120); x.scene(0xB); x.loaded(0); x.loaded(1);
        change(x);
        x.run(120);
        CHECK(!x.skipped(0) && !x.skipped(1) && x.flags(0) == 0 && x.flags(1) == 0);
    };
    auto all = [](uint64_t at, int32_t v) { return [=](CardPair& x) { for (auto& e : x.g) e.m.set<int32_t>(at, v); }; };
    never(on, "", [](CardPair&) {});                                                  // 相手がオフ
    never("", "", [](CardPair&) {});                                                  // 既定はオフ
    never(on, on, all(CardPair::Q + 0x240, 0));                                       // ランクマッチ
    never(on, on, all(CardPair::Q + 0x2DC, 2));                                       // 観戦
    never(on, on, [](CardPair& x) { for (auto& e : x.g) e.m.set<uint8_t>(CardPair::R + 0x18468, 3); });  // 3 人以上の部屋
    never(on, on, all(CardPair::Q + 0x2D8, 1));                                       // 通信の異常
    never(on, on, all(CardPair::VS + 4, 1));
    never(on, on, all(CardPair::INFO + 0x8C, 0x10000));
    never(on, on, all(CardPair::INFO + 0x90, 9));                                     // モードが合わない
    never(on, on, [](CardPair& x) { x.g[1].m.set<int32_t>(CardPair::Q + 0x240, 0); });  // 片方だけ条件に合わない
    {
        CardPair x(on, on);                          // 相手が mod を入れていない
        x.scene(0xB); x.loaded(0); x.run(300, false);
        CHECK(!x.skipped(0) && x.n.end[0].sent == 1);
    }
    {
        CardPair x(on, "");                          // ツールで切り替えられて、すぐ相手に伝わる
        auto& m = x.g[1].m;
        x.run(120);
        CHECK(x.c[0]->share().peerCard() == 0);
        x.c[1]->onToolAction(Action::ToggleTools, m, &m);
        goRow(*x.c[1], m, "対戦カード");
        x.c[1]->onToolKey(MenuKey::Right, m, &m);
        bool saved = false;
        for (auto& v : x.c[1]->takeToolIni()) saved |= v.section == "online" && v.key == "card_skip" && v.value == "true";
        CHECK(saved);
        x.run(30);
        CHECK(x.c[0]->share().peerCard() == 1);
        x.c[1]->onToolKey(MenuKey::Right, m, &m);
        x.run(30);
        CHECK(x.c[0]->share().peerCard() == 0);
    }
}

// 対戦中の入室のお知らせ
struct JoinGame : CardPair {
    std::map<uint64_t, std::string> names;
    int asked = 0;
    static constexpr uint64_t kBase = 0x0110000100000010ull;  // 0 と 1 が対戦している 2 人、2 以降がほかの人
    static uint64_t card(int i) { return R + 0x18478 + 0xA0 * static_cast<uint64_t>(i); }
    FakeMemory& m() { return g[0].m; }
    Controller& ctl() { return *c[0]; }
    explicit JoinGame(const char* ini = "", int host = 1) : CardPair(ini, "") {
        for (int i = 0; i < 8; ++i) for (int k = 0; k < 0xA0; ++k) m().set<uint8_t>(card(i) + k, 0);
        m().set<int32_t>(R + 0x18430, 1);
        m().set<uint64_t>(R + 0x18978, card(0)); m().set<uint64_t>(R + 0x18980, card(host));
        m().set<uint64_t>(R + 0x189B0, card(0)); m().set<uint64_t>(R + 0x189B8, card(1));
        put(0, 0, -1); put(1, 1, 30);
        ctl().setNameOf([this](uint64_t id) { ++asked; auto it = names.find(id); return it == names.end() ? std::string() : it->second; });
    }
    void put(int slot, int who, int ping) {
        m().set<uint16_t>(card(slot) + 2, 2); m().set<uint64_t>(card(slot) + 8, kBase + static_cast<uint64_t>(who)); m().set<int16_t>(card(slot) + 0x62, static_cast<int16_t>(ping));
    }
    void leave(int slot) { m().set<uint16_t>(card(slot) + 2, 0); }
    void sec(double s) { for (const double end = t + s; t < end; t += 1.0 / 60) ctl().tick(m(), t, 1920, 1080, &m()); }
    const std::vector<JoinLine>& lines() { return ctl().joins().lines(); }
};

// 再戦: 2 台ぶんの偽のゲーム。結果の画面 → 部屋 → キャラ選択を、本物と同じ番号で進める
struct RematchPair : CardPair {
    static constexpr uint64_t SEL = FakeGame::MAIN + 0x760000, CONF = FakeGame::MAIN + 0x761000, POP = FakeGame::MAIN + 0x762000;
    int ready[2] = {0, 0}, pressed[2] = {0, 0}, edges[2] = {0, 0};
    bool last[2] = {false, false};
    uint32_t lastBits[2] = {0, 0};
    std::vector<uint32_t> keys[2];                 // 自動で押したボタンの順
    std::function<void(int, uint32_t)> onKey;      // 偽のゲームの反応
    static uint64_t card(int i) { return R + 0x18478 + 0xA0 * static_cast<uint64_t>(i); }
    RematchPair(const char* on0 = "rematch = true\n", const char* on1 = "rematch = true\n") : CardPair(on0, on1) {
        for (int p = 0; p < 2; ++p) {
            auto& m = g[p].m;
            for (int i = 0; i < 8; ++i) for (int k = 0; k < 0xA0; ++k) m.set<uint8_t>(card(i) + k, 0);
            for (int i = 0; i < 2; ++i) { m.set<uint16_t>(card(i) + 2, 2); m.set<uint64_t>(card(i) + 8, n.end[i].id); m.set<uint32_t>(card(i) + 0x38, 0x1002u | static_cast<uint32_t>(i)); }
            m.set<uint64_t>(R + 0x189B0, card(0)); m.set<uint64_t>(R + 0x189B8, card(1)); m.set<uint64_t>(R + 0x18978, card(p));
            m.set<int32_t>(R + 0x18430, 1); m.set<uint32_t>(R + 0x18460, 0x10); m.set<uint8_t>(R + 0x1846A, 0);
            m.set<int32_t>(Q, 7); m.set<int32_t>(Q + 4, 0x53); m.set<int32_t>(Q + 0x1C, 1); m.set<int32_t>(Q + 0xAC, 0); m.set<int32_t>(Q + 0xBC, 0);
            for (int i = 0; i < 2; ++i) m.set<int32_t>(SEL + 0x37C + 4 * i, 2);
            m.set<int32_t>(CONF, 2);
            for (int i = 0; i < 0x40; ++i) m.set<uint8_t>(POP + 0x20 + i, 0);
            m.set<int32_t>(POP + 0x230, 0);
            g[p].ini.insert(g[p].ini.find("[scene]\n") + 8, "select = $main+0x760000\nconfirm = $main+0x761000\npopup = $main+0x762000\n");
            c[p] = std::make_unique<Controller>(makeController(g[p], nullptr));
            c[p]->setShareTransport(&n.end[p]);
        }
    }
    void sec(double s, bool with1 = true) {
        for (const double end = t + s; t < end; ) {
            run(1, with1);
            for (int p = 0; p < 2; ++p) {
                if (c[p]->takeRoomReady()) { ++ready[p]; if (accept) for (auto& x : g) flag(x.m, p, 8, true); }
                const uint32_t bits = c[p]->rematch().press();
                if (bits && bits != lastBits[p]) keys[p].push_back(bits);
                lastBits[p] = bits;
                if (onKey && bits) onKey(p, bits);
                const bool now = bits != 0;
                pressed[p] += now;
                edges[p] += now && !last[p];
                last[p] = now;
            }
        }
    }
    bool accept = true;
    static void flag(FakeMemory& m, int i, uint32_t bit, bool on) { const auto v = m.get<uint32_t>(card(i) + 0x38); m.set<uint32_t>(card(i) + 0x38, on ? v | bit : v & ~bit); }
    void popup(int p, const char* name, bool open) {
        for (size_t i = 0; i <= std::strlen(name); ++i) g[p].m.set<char>(POP + 0x20 + i, name[i]);
        g[p].m.set<int32_t>(POP + 0x230, open);
    }
    void picks(int a, int b) { for (auto& x : g) { x.m.set<int32_t>(SEL + 0x37C, a); x.m.set<int32_t>(SEL + 0x380, b); } }
    void result() { scene(0xC); sec(2); scene(0x1C); sec(1); }
    void room() {
        for (auto& x : g) { x.m.set<int32_t>(Q + 0x2D4, 0); x.m.set<int32_t>(Q + 4, 0x4F); for (int i = 0; i < 2; ++i) flag(x.m, i, 0x1008, false); }
        scene(0x19);
    }
    void select() { for (auto& x : g) { x.m.set<int32_t>(Q + 0x2D4, 1); x.m.set<int32_t>(Q + 4, 0x53); } scene(7); }
    void pad(int p, uint32_t b) { c[p]->onPad(b, g[p].m, &g[p].m); }
    void key(int p, MenuKey k) { c[p]->onRematchKey(k, t); }
    void both() { key(0, MenuKey::Enter); key(1, MenuKey::Enter); sec(0.5); }
    Rematch::Phase phase(int p) { return c[p]->rematch().phase(); }
};

TEST(rematch_needs_both_and_plays_through) {
    using P = Rematch::Phase;
    {
        RematchPair x;
        x.sec(2);
        CHECK(x.phase(0) == P::Idle && !x.c[0]->anyMenuOpen());
        const int w = x.g[0].m.writes;
        x.scene(0xC); x.sec(1);
        CHECK(x.phase(0) == P::Idle);
        x.scene(0x1C); x.sec(0.3);
        CHECK(x.phase(0) == P::Ask && x.phase(1) == P::Ask && x.c[0]->anyMenuOpen());
        x.key(0, MenuKey::Enter);                    // 出た直後の連打では決まらない
        CHECK(x.phase(0) == P::Ask);
        x.sec(0.7);
        x.key(0, MenuKey::Enter); x.sec(0.3);
        CHECK(x.phase(0) == P::Wait && x.phase(1) == P::Ask);
        CHECK(uiText(x.c[1]->rematch().window())[1].find("相手は") != std::string::npos);
        x.pad(1, 0x1000); x.sec(0.1); x.pad(1, 0); x.sec(0.1);  // A は何でもない
        CHECK(x.phase(1) == P::Ask);
        x.pad(1, 0x2000); x.sec(0.1); x.pad(1, 0); x.sec(0.3);  // ゲームの決定（B）で「はい」
        CHECK(x.phase(0) == P::Agreed && x.phase(1) == P::Agreed && !x.c[0]->anyMenuOpen());
        x.sec(0.5);
        CHECK(!x.ready[0] && x.edges[0] == 1 && x.edges[1] == 1);  // 結果の画面を送る。1 回だけ
        CHECK(x.c[0]->rematch().cover() && x.c[0]->rematch().stage() == 0);
        x.popup(0, "RSLTPOP_SERVERACCESS", true); x.sec(4);
        CHECK(x.edges[0] == 1 && x.edges[1] == 2);   // 知らない案内には答えない。何も起きなければ、もう一度押す
        CHECK(!x.c[0]->rematch().cover() && x.c[0]->rematch().notice() != x.c[1]->rematch().notice());
        x.popup(0, "RSLTPOP_SERVERACCESS", false); x.sec(10);
        CHECK(x.edges[0] == 1 && x.edges[1] == 3 && x.c[0]->rematch().cover());
        x.pressed[0] = x.pressed[1] = x.edges[0] = x.edges[1] = 0;
        x.room(); x.sec(0.5);
        CHECK(!x.ready[0] && x.phase(0) == P::Room);
        x.sec(0.5);
        CHECK(x.ready[0] == 1 && x.ready[1] == 1 && x.phase(0) == P::Ready);
        x.sec(4);
        CHECK(x.ready[0] == 1 && !x.pressed[0]);     // 1 回だけ
        x.select(); x.sec(0.2);
        CHECK(x.phase(0) == P::Select && !x.pressed[0]);
        x.sec(1);
        CHECK(x.edges[0] >= 3 && x.edges[1] >= 3);
        for (auto& g : x.g) g.m.set<int32_t>(RematchPair::SEL + 0x37C, 6);  // 1P が決まった
        x.sec(0.1);
        const int a = x.pressed[0], b = x.pressed[1];
        x.sec(1);
        CHECK(x.pressed[0] == a && x.pressed[1] > b);
        x.picks(8, 7); x.sec(0.1);                   // 2P がステージを選び、1P は待つ
        const int a7 = x.pressed[0], b7 = x.pressed[1];
        x.sec(1);
        CHECK(x.pressed[0] == a7 && a7 == a && x.pressed[1] > b7);
        x.picks(9, 9); x.sec(0.1);
        x.scene(0xB); x.sec(1);
        const int d = x.pressed[1];
        x.scene(0xC); x.sec(3);
        CHECK(x.pressed[1] == d && x.pressed[0] == a && x.phase(0) == P::Idle && x.phase(1) == P::Idle);
        CHECK(x.g[0].m.writes == w && x.c[0]->rematch().notice().empty());   // メモリには書かない
        x.scene(0x1C); x.sec(1);                     // 次の試合のあとも、また聞く
        CHECK(x.phase(0) == P::Ask && x.phase(1) == P::Ask && x.c[0]->rematch().count() == 1);
    }
    {
        RematchPair x;                               // 片方が断る
        x.result();
        x.key(0, MenuKey::Enter); x.sec(0.3);
        x.key(1, MenuKey::Up); x.key(1, MenuKey::Enter); x.sec(0.5);
        CHECK(!x.c[0]->rematch().cover());
        CHECK(x.phase(0) == P::Idle && x.phase(1) == P::Idle && !x.c[0]->rematch().notice().empty());
        x.room(); x.sec(5); x.select(); x.sec(5);
        CHECK(!x.ready[0] && !x.ready[1] && !x.pressed[0] && !x.pressed[1]);
    }
    {
        RematchPair x;                               // ゲームの取り消し（D）で「いいえ」。開いたときから押したままのボタンでは決まらない
        x.scene(0xC); x.sec(2); x.pad(0, 0x8000); x.pad(1, 0x2000); x.scene(0x1C); x.sec(2);
        CHECK(x.phase(0) == P::Ask && x.phase(1) == P::Ask);
        x.pad(0, 0); x.sec(0.1); x.pad(0, 0x8000); x.sec(0.3);
        CHECK(x.phase(0) == P::Idle && x.phase(1) == P::Idle);
    }
    {
        RematchPair x;                               // 答えないまま時間切れ
        x.result();
        x.key(0, MenuKey::Enter); x.sec(13);
        CHECK(x.phase(0) == P::Idle && x.phase(1) == P::Idle && !x.c[0]->anyMenuOpen());
    }
    for (const char* off : {"", "rematch = false\nshare = off\n"}) {   // 片方がオフ
        RematchPair x("rematch = true\n", off);
        x.result(); x.sec(2);
        CHECK(x.phase(0) == P::Idle && x.phase(1) == P::Idle);
    }
}

// リプレイを保存するかの確認: 選んでおいたとおりに答える
TEST(rematch_answers_replay_question) {
    constexpr uint64_t CUR = RematchPair::POP + 0x274;
    for (int kind = 0; kind < 6; ++kind) {
        RematchPair x;
        const bool save = kind == 1 || kind == 2;
        for (auto& g : x.g) g.m.set<int32_t>(CUR, 1);
        int answer = -1;
        x.result();
        if (save) x.key(0, MenuKey::Down);
        x.both();
        x.onKey = [&](int p, uint32_t b) {
            auto& m = x.g[p].m;
            if (p || answer >= 0 || !m.get<int32_t>(RematchPair::POP + 0x230)) return;
            if (kind != 3 && b == (kind == 2 ? 8u : 1u)) m.set<int32_t>(CUR, 0);   // 縦に並んでいても、横でも
            if (b == 0x2000) { answer = m.get<int32_t>(CUR); x.popup(0, "RSLTPOP_ASK_REPLAY_SAVE", false); }
        };
        x.sec(0.3);
        x.keys[0].clear();
        if (kind == 3) { x.g[0].m.set<int32_t>(CUR, 5); }                          // カーソルが読めない値なら押さない
        x.popup(0, "RSLTPOP_ASK_REPLAY_SAVE", true); x.sec(0.2);
        CHECK(x.keys[0].empty());
        if (kind == 4) { x.pad(0, 4); x.sec(0.1); x.pad(0, 0); }                   // 本人が触ったら、本人に任せる
        if (kind == 5) x.c[0]->onToolAction(Action::ToggleTools, x.g[0].m, &x.g[0].m);  // 別の画面を開いている間も押さない
        x.sec(3);
        if (kind < 3) {
            CHECK(answer == (save ? 0 : 1));
            CHECK((x.keys[0] == (kind == 0 ? std::vector<uint32_t>{0x2000} : kind == 1 ? std::vector<uint32_t>{1, 0x2000} : std::vector<uint32_t>{1, 8, 0x2000})));
            x.keys[0].clear(); x.sec(6);
            CHECK(x.keys[0].empty() && x.c[0]->rematch().cover());                 // 答えたあとは、もう押さない
        } else {
            CHECK(answer == -1 && x.keys[0].empty());
            x.sec(2);
            CHECK(!x.c[0]->rematch().cover() && !x.c[0]->rematch().notice().empty());
        }
    }
    {
        RematchPair x;                               // 覆う画面: 部屋で案内が出たら外す。終わったら外す
        x.result(); x.both(); x.room(); x.sec(0.3);
        CHECK(x.c[0]->rematch().cover() && x.c[0]->rematch().stage() == 1);
        x.g[0].m.set<int32_t>(CardPair::Q + 0xBC, 5); x.sec(0.1);
        CHECK(!x.c[0]->rematch().cover() && x.c[1]->rematch().cover());
        x.g[0].m.set<int32_t>(CardPair::Q + 0xBC, 0); x.sec(2);
        CHECK(x.c[0]->rematch().cover() && x.c[0]->rematch().stage() == 2);
        x.select(); x.sec(0.2);
        CHECK(x.c[0]->rematch().cover() && x.c[0]->rematch().stage() == 3);
        x.popup(0, "OTHER", true); x.sec(0.1);
        CHECK(!x.c[0]->rematch().cover());
        x.pad(1, 8); x.sec(0.1);
        CHECK(x.c[1]->rematch().cover());
        x.pad(1, 0x8000); x.sec(0.1);
        CHECK(!x.c[1]->rematch().cover());
        x.popup(0, "OTHER", false); x.scene(0xB); x.sec(0.1);
        CHECK(!x.c[0]->rematch().cover());
    }
}

TEST(rematch_stops_when_things_differ) {
    using P = Rematch::Phase;
    for (int kind = 0; kind < 3; ++kind) {           // ランクマッチ・3 人部屋・観戦では聞かない
        RematchPair x;
        for (auto& g : x.g) {
            if (kind == 0) g.m.set<int32_t>(CardPair::Q + 0x240, 0);
            if (kind == 1) g.m.set<uint8_t>(CardPair::R + 0x18468, 3);
            if (kind == 2) g.m.set<int32_t>(CardPair::Q + 0x2DC, 2);
        }
        x.result(); x.sec(1);
        CHECK(x.phase(0) == P::Idle && x.phase(1) == P::Idle);
    }
    {
        for (int conf : {1, 2}) {                    // 部屋でキャンセルを押したらやめる。決定とキャンセルは設定で入れ替わる
            RematchPair x;
            for (auto& g : x.g) g.m.set<int32_t>(RematchPair::CONF, conf);
            const uint32_t yes = conf == 1 ? 0x8000 : 0x2000, no = conf == 1 ? 0x2000 : 0x8000;
            x.result(); x.both(); x.room(); x.sec(0.3);
            CHECK(x.c[0]->rematch().confirm() == yes);
            x.pad(0, no); x.pad(1, yes); x.sec(0.1); x.pad(0, 0); x.pad(1, 0); x.sec(4);
            CHECK(!x.ready[0] && x.phase(0) == P::Idle && x.ready[1] == 1);
        }
        RematchPair x;                               // 設定が読めなければ、ボタンは押さない
        for (auto& g : x.g) g.m.set<int32_t>(RematchPair::CONF, 77);
        x.result(); x.both(); x.sec(4); x.room(); x.sec(2); x.select(); x.sec(3);
        CHECK(x.ready[0] == 1 && !x.pressed[0] && !x.pressed[1]);
    }
    {
        RematchPair x;                               // 3 人目が入った・相手が抜けた・別の人になった
        for (int kind = 0; kind < 3; ++kind) {
            RematchPair y;
            y.result(); y.both(); y.room(); y.sec(0.5);
            auto& m = y.g[0].m;
            if (kind == 0) m.set<uint8_t>(CardPair::R + 0x18468, 3);
            if (kind == 1) m.set<uint16_t>(RematchPair::card(1) + 2, 0);
            if (kind == 2) m.set<uint64_t>(RematchPair::card(1) + 8, y.n.end[1].id + 5);
            y.sec(3);
            CHECK(!y.ready[0] && y.phase(0) == P::Idle);
        }
    }
    {
        RematchPair x;                               // 部屋の画面が受け付けないうちは待つ。小窓・部屋主の設定変更・場面の途中
        x.result(); x.both(); x.room();
        x.g[0].m.set<int32_t>(CardPair::Q + 0xBC, 5);
        x.g[1].m.set<uint8_t>(CardPair::R + 0x1846A, 0x20);
        x.sec(3);
        CHECK(!x.ready[0] && !x.ready[1] && x.phase(0) == P::Room);
        x.g[0].m.set<int32_t>(CardPair::Q + 0xBC, 0);
        x.g[1].m.set<uint8_t>(CardPair::R + 0x1846A, 0);
        x.sec(0.2);
        CHECK(x.ready[0] == 1 && x.ready[1] == 1);
    }
    {
        RematchPair x;                               // 選んでも受け付けられなければ、3 回であきらめる
        x.accept = false;
        x.result(); x.both(); x.room(); x.sec(15);
        CHECK(x.ready[0] == 3 && x.phase(0) == P::Idle);
    }
    {
        RematchPair x;                               // 前の試合の印が残っている間は待ち、消えてから選ぶ
        x.result(); x.both(); x.room();
        for (auto& g : x.g) for (int i = 0; i < 2; ++i) RematchPair::flag(g.m, i, 0x1008, true);
        x.sec(3);
        CHECK(!x.ready[0] && x.phase(0) == P::Ready);
        for (auto& g : x.g) for (int i = 0; i < 2; ++i) RematchPair::flag(g.m, i, 0x1008, false);
        x.sec(1);
        CHECK(x.ready[0] == 1 && x.phase(0) == P::Ready);
        RematchPair::flag(x.g[0].m, 0, 8, false);    // 本人が取り消した
        x.sec(5);
        CHECK(x.ready[0] == 1 && x.phase(0) == P::Idle);
    }
    {
        RematchPair x;                               // キャラ選択: 取り消しのボタンでだけ、手で選ぶのに戻る
        x.result(); x.both(); x.room(); x.sec(2); x.select(); x.sec(1);
        CHECK(x.pressed[0] > 0 && x.c[0]->rematch().hold());
        for (uint32_t k : {8u, 1u, 0x1000u, 0x4000u, 0x2000u}) { x.pad(0, k); x.sec(0.1); x.pad(0, 0); x.sec(0.1); }
        CHECK(x.phase(0) == P::Select && x.c[0]->rematch().hold());
        // ほかのメニューを開いて、取り消しと同じボタンで閉じても、やめたことにしない
        x.c[0]->onToolAction(Action::ToggleTools, x.g[0].m, &x.g[0].m); x.sec(0.1);
        x.pad(0, 0x8000); x.sec(0.1);
        x.c[0]->onToolAction(Action::ToggleTools, x.g[0].m, &x.g[0].m); x.sec(0.1); x.pad(0, 0); x.sec(0.1);
        CHECK(x.phase(0) == P::Select);
        x.pad(0, 0x8000); x.sec(0.1);
        const int a = x.pressed[0];
        x.pad(0, 0); x.sec(2);
        CHECK(x.pressed[0] == a && x.phase(0) == P::Idle && !x.c[0]->rematch().hold() && x.pressed[1] > 0);
    }
    {
        RematchPair x;                               // 相手が部屋で準備完了にしないまま
        x.result(); x.both(); x.room(); x.sec(31);
        CHECK(x.phase(0) == P::Idle && x.ready[0] == 1);
    }
}

TEST(practice_input_delay) {
    // 1 回の読み取り = ボタン 0〜25 を順に
    DelayLine d;
    auto poll = [&](uint32_t bits, int want) { uint32_t r = 0; for (uint32_t i = 0; i <= DelayLine::kLast; ++i) if (d.read(i, bits >> i & 1, want)) r |= 1u << i; return r; };
    CHECK(poll(5, 0) == 5 && poll(0x2000, 0) == 0x2000 && poll(0, 0) == 0);
    for (int n = 1; n <= kPracticeDelayMax; ++n) {
        for (int i = 0; i < 10; ++i) poll(0, n);
        std::vector<uint32_t> in, out;
        for (uint32_t i = 0; i < 40; ++i) { in.push_back((i * 2654435761u >> 7) & 0x3FFFFFF); out.push_back(poll(in.back(), n)); }
        bool same = true;
        for (size_t i = static_cast<size_t>(n); i < in.size(); ++i) same = same && out[i] == in[i - static_cast<size_t>(n)];
        CHECK(same);                                     // どのボタンも、ちょうど n フレーム遅れ、抜けない
    }
    // 押しっぱなしで切り替わっても、離したことにも、もう一度押したことにもならない
    for (int i = 0; i < 10; ++i) poll(0x10, 0);
    for (int i = 0; i < 10; ++i) CHECK(poll(0x10, 4) == 0x10);
    for (int i = 0; i < 4; ++i) CHECK(poll(0, 4) == 0x10);
    CHECK(poll(0, 4) == 0 && poll(0x20, 0) == 0 && poll(0x20, 0) == 0x20);
    CHECK(d.read(26, true, 4) && !d.read(31, false, 4) && poll(1, 99) == 1);
}

TEST(practice_delay_only_in_training) {
    ToolGame g;
    g.ini += "\n[training]\nframe_counter = $main+0x7000\nframe_counter_type = i32\n";
    g.m.set<int32_t>(FakeGame::MAIN + 0x7000, 0);
    Controller c = makeController(g, nullptr);
    double t = 0; int64_t f = 0;
    auto run = [&](int k, bool move = true) { for (int i = 0; i < k; ++i, t += 1.0 / 60) { if (move) ++f; g.m.set<int32_t>(FakeGame::MAIN + 0x7000, static_cast<int32_t>(f)); c.tick(g.m, t, 1920, 1080, &g.m); } };
    run(5);
    CHECK(c.perm().trainingWrites && c.practiceDelay() == 0);
    c.onToolAction(Action::ToggleTools, g.m, &g.m); goRow(c, g.m, "入力遅延の練習");
    for (int i = 0; i < 3; ++i) c.onToolKey(MenuKey::Right, g.m, &g.m);
    run(1);
    CHECK(c.practiceDelay() == 0);                       // メニューの操作は遅らせない
    c.onToolAction(Action::ToggleTools, g.m, &g.m); run(2);
    CHECK(c.practiceDelay() == 3);
    bool saved = false;
    for (auto& i : c.takeToolIni()) saved = saved || (i.key == "practice_delay" && i.value == "3");
    CHECK(saved);
    run(40, false); CHECK(c.practiceDelay() == 0);       // ゲームのメニューなどで止まっている
    run(2); CHECK(c.practiceDelay() == 3);
    for (int mode : {8, 0, 4}) { g.m.set<int32_t>(FakeGame::MAIN + 0x1000, mode); run(3); CHECK(c.perm().category == ModeCategory::Training || c.practiceDelay() == 0); }
}

TEST(share_colors_added_outside_the_mod) {
    ColorGame g[2];
    FakeNet n;
    constexpr uint64_t R = FakeGame::ROOM, Q = FakeGame::MATCH, S0 = 0x220000000ull, S1 = 0x220001000ull;
    std::unique_ptr<Controller> c[2];
    double t = 0;
    int64_t frame = 0;
    for (int p = 0; p < 2; ++p) {
        auto& m = g[p].m;
        for (uint64_t s : {S0, S1}) for (int i = 0; i < 0x80; ++i) m.set<uint8_t>(s + i, 0);
        m.set<uint32_t>(S0 + 0x38, 2); m.set<uint32_t>(S1 + 0x38, 3);
        m.set<uint64_t>(S0 + 8, n.end[0].id); m.set<uint64_t>(S1 + 8, n.end[1].id);
        m.set<uint64_t>(R + 0x189B0, S0); m.set<uint64_t>(R + 0x189B8, S1); m.set<uint64_t>(R + 0x18978, p ? S1 : S0);
        m.set<int32_t>(ToolGame::INFO + 0x47C, 1);
        m.set<int32_t>(Q + 0x240, 1); m.set<int32_t>(Q + 0x2D4, 1);
        m.set<int32_t>(FakeGame::MAIN + 0x1000, 8);
        c[p] = std::make_unique<Controller>(makeController(g[p], nullptr));
        c[p]->setShareTransport(&n.end[p]);
    }
    // 1P の人は、ゲームのファイルを差し替えて体の色を変えてある（その人のゲームでは、最初からその色）
    for (uint64_t at : {0x48ull, 0x848ull}) for (int i = 1; i < 256; ++i) g[0].m.set<uint32_t>(ColorGame::pal(0, 0) + at + 4 * static_cast<uint64_t>(i), 0xFF336699);
    auto run = [&](int k) {
        for (int i = 0; i < k; ++i, t += 1.0 / 60) { ++frame; for (int p = 0; p < 2; ++p) { g[p].m.set<int64_t>(FakeGame::P1 + 8, frame); c[p]->tick(g[p].m, t, 1920, 1080, &g[p].m); } }
    };
    auto body = [&](int p, int side, int sub = 0) { return g[p].m.get<uint32_t>(ColorGame::pal(side, sub) + 0x48 + 4); };
    run(600);
    CHECK((body(1, 0) & 0xFFFFFF) == 0x336699 && body(0, 0) == 0xFF336699);                        // 相手の画面にも付いた
    CHECK(body(1, 1) == ColorGame::orig(1) && body(0, 1) == ColorGame::orig(1) && body(1, 0, 1) == ColorGame::orig(1));  // ほかはそのまま
    const int sent = n.end[0].sent + n.end[1].sent;
    run(600);
    CHECK(n.end[0].sent + n.end[1].sent == sent && (body(1, 0) & 0xFFFFFF) == 0x336699);           // 送り続けない・行ったり来たりしない
    // 共有を切っている相手には送らない
    {
        FakeNet n2;
        Share a, b;
        ShareLook l; l.chara = 1; l.color = 2;
        LookSums s; s.chara = 1; s.color = 2; s.sum[0] = 5;
        double u = 0;
        for (int i = 0; i < 300; ++i, u += 1.0 / 60) { a.setSums(s); a.tick(u, n2.end[0], n2.end[1].id, nullptr, -1); b.tick(u, n2.end[1], n2.end[0].id, &l, -1); }
        CHECK(a.connected() && !b.peerSums());
        for (int i = 0; i < 300; ++i, u += 1.0 / 60) { a.tick(u, n2.end[0], n2.end[1].id, &l, -1); b.setWant({1, 2, 1}); b.tick(u, n2.end[1], n2.end[0].id, &l, -1); }
        CHECK(b.peerSums() && *b.peerSums() == s && a.peerWant() && a.peerWant()->mask == 1);
        auto raw = [&](int type, std::string body) { std::string m("P4IM\x01", 5); m += static_cast<char>(type); m += static_cast<char>(body.size()); m += '\0'; n2.end[1].box.push_back({n2.end[0].id, m + body}); };
        raw(12, std::string(34, '\x7f')); raw(12, std::string(33, '\1')); raw(13, std::string("\x01\x02\xff\xff", 4)); raw(13, std::string(3, '\1')); raw(13, std::string("\x63\x02\x01\x00", 4));
        b.tick(u, n2.end[1], n2.end[0].id, &l, -1);
        CHECK(*b.peerSums() == s && !b.peerWant());     // こわれたものは捨てる
    }
}

TEST(join_notice_shows_who_came_in) {
    {
        JoinGame x;
        x.names[JoinGame::kBase + 2] = " Ann\n ";
        x.put(2, 3, 50);                        // 対戦の始めからいた人は知らせない
        x.sec(3);
        CHECK(x.lines().empty() && x.asked == 0);
        const int w = x.m().writes, sent = x.n.end[0].sent;
        x.put(3, 2, -1);
        x.sec(0.3);
        CHECK(x.lines().size() == 1 && x.lines()[0].name == "Ann" && x.lines()[0].ping == -1 && !x.lines()[0].toMe && !x.lines()[0].left);
        x.sec(6);                               // ping がまだなら、5 秒を過ぎても待つ
        CHECK(x.lines().size() == 1);
        x.put(3, 2, 45);
        x.sec(0.3);
        CHECK(x.lines().size() == 1 && x.lines()[0].ping == 45);
        x.sec(2);
        CHECK(x.lines().size() == 1);
        x.sec(1.2);
        CHECK(x.lines().empty() && x.ctl().joins().joined() == 1);
        x.sec(5);
        CHECK(x.lines().empty() && x.m().writes == w && x.n.end[0].sent == sent);  // 1 回だけ。書き込みも送信もしない
    }
    {
        JoinGame x("", 0);                      // 自分が部屋主。ping がすぐ分かれば 5 秒で消える。名前は後から分かることがある
        x.sec(1);
        x.put(2, 2, 120);
        x.sec(0.3);
        CHECK(x.lines().size() == 1 && x.lines()[0].toMe && x.lines()[0].name.empty() && x.lines()[0].ping == 120);
        x.names[JoinGame::kBase + 2] = "Bob";
        x.sec(0.2);
        CHECK(x.lines()[0].name == "Bob");
        x.sec(5);
        CHECK(x.lines().empty());
    }
    {
        JoinGame x;                             // ping が分からないまま出ていく・いつまでも分からない
        x.sec(1);
        x.put(2, 2, -1); x.sec(1);
        x.leave(2); x.sec(0.3);
        CHECK(x.lines().size() == 1 && x.lines()[0].left && x.lines()[0].ping == -1);
        x.sec(5);
        CHECK(x.lines().empty());
        x.put(2, 2, -1); x.sec(0.3);            // 入り直したら、また知らせる
        CHECK(x.lines().size() == 1 && !x.lines()[0].left && x.ctl().joins().joined() == 2);
        x.sec(11);
        CHECK(x.lines().size() == 1);
        x.sec(2);
        CHECK(x.lines().empty());
    }
    {
        JoinGame x;                             // 一覧が一瞬読めない・一瞬消えるだけでは、知らせ直さない
        x.sec(1);
        x.leave(1); x.sec(0.5); x.put(1, 1, 30); x.sec(0.5);
        x.m().set<int32_t>(JoinGame::R + 0x18430, 0); x.sec(5); x.m().set<int32_t>(JoinGame::R + 0x18430, 1);
        x.leave(1); x.put(4, 1, 30);            // 札の場所が変わっても同じ人
        x.sec(0.5);
        CHECK(x.lines().empty());
        for (int i = 0; i < 4; ++i) x.put(4 + i, 5 + i, 10);  // まとめて来たら 3 行まで
        x.sec(0.3);
        CHECK(x.lines().size() == 3);
    }
    // 出さない場面
    auto never = [](const char* ini, auto&& change) {
        JoinGame x(ini);
        change(x);
        x.sec(1);
        x.put(2, 2, 40);
        x.sec(1);
        CHECK(x.lines().empty() && x.asked == 0);
    };
    never("join_notice = false\n", [](JoinGame&) {});
    never("", [](JoinGame& x) { x.m().set<int32_t>(JoinGame::Q + 0x240, 0); });   // ランクマッチ
    never("", [](JoinGame& x) { x.m().set<int32_t>(JoinGame::Q + 0x2DC, 2); });   // 観戦
    never("", [](JoinGame& x) { x.m().set<int32_t>(JoinGame::Q + 0x2D4, 0); });   // 対戦中でない
    {
        JoinGame x;                             // 対戦が終わったら消える。次の対戦では、その間に来た人は知らせない
        x.sec(1);
        x.put(2, 2, -1); x.sec(0.3);
        x.m().set<int32_t>(JoinGame::Q + 0x2D4, 0); x.sec(0.1);
        CHECK(x.lines().empty());
        x.put(3, 3, 20);
        x.m().set<int32_t>(JoinGame::Q + 0x2D4, 1); x.sec(1);
        CHECK(x.lines().empty() && x.ctl().joins().joined() == 0);
        // ツールで切り替える
        auto& m = x.m();
        x.ctl().onToolAction(Action::ToggleTools, m, &m);
        goRow(x.ctl(), m, "入室のお知らせ");
        x.ctl().onToolKey(MenuKey::Right, m, &m);
        bool saved = false;
        for (auto& v : x.ctl().takeToolIni()) saved |= v.section == "online" && v.key == "join_notice" && v.value == "false";
        CHECK(saved);
        x.put(4, 4, 20); x.sec(1);
        CHECK(x.lines().empty());
    }
    // 名前の整え方
    CHECK(cleanName("a\tb\x7F" "c") == "abc" && cleanName("   ").empty() && cleanName("\xE3\x81").empty());
    CHECK(cleanName("\xE2\x80\xAE" "abc\xE2\x81\xA6") == "abc" && cleanName("\xC2\x85x") == "x");
    CHECK(cleanName("番長…") == "番長…" && cleanName(std::string(30, 'a')) == std::string(20, 'a') + "…");
    CHECK(pingBars(59) == 4 && pingBars(60) == 3 && pingBars(199) == 2 && pingBars(200) == 1 && pingBars(300) == 0);
}

// ---------------------------------------------------------------- 部屋で同じ mod の人を見分ける
struct ModRoom {
    static constexpr uint64_t R = 0x150000000ull, Q = 0x151000000ull, kBase = 0x0110000100000020ull;
    struct End : ShareTransport {
        ModRoom* room = nullptr;
        uint64_t id = 0;
        std::vector<std::pair<uint64_t, std::string>> box;
        std::map<uint64_t, int> sent;
        size_t biggest = 0;
        uint64_t selfId() override { return id; }
        bool send(uint64_t to, const std::string& b) override {
            ++sent[to];
            biggest = std::max(biggest, b.size());
            for (auto& p : room->who) if (p.net.id == to && p.mod) p.net.box.push_back({id, b});
            return true;
        }
        bool receive(uint64_t* from, std::string* b) override {
            if (box.empty()) return false;
            *from = box.front().first; *b = box.front().second;
            box.erase(box.begin());
            return true;
        }
    };
    struct Who { FakeMemory m; End net; RoomMods mods; bool mod = true, on = true, in = false; };
    std::vector<Who> who;
    AddrExpr room = AddrExpr::parse("0x150000000"), match = AddrExpr::parse("0x151000000");
    double t = 0;
    explicit ModRoom(int n) : who(static_cast<size_t>(n)) {
        for (int i = 0; i < n; ++i) {
            auto& w = who[static_cast<size_t>(i)];
            w.net.room = this;
            w.net.id = id(i);
            w.mods.setNameOf([](uint64_t v) { return "P" + std::to_string(v - kBase); });
            for (int k = 0; k < 0x700; ++k) w.m.set<uint8_t>(R + 0x18400 + k, 0);
            w.m.set<uint32_t>(R + 0x18460, 0x0C000111);
            w.m.set<int32_t>(Q, 7);
        }
    }
    static uint64_t id(int i) { return kBase + static_cast<uint64_t>(i); }
    void show(int at, int i, bool here) {  // at の画面の一覧で、i がいる・いない
        auto& m = who[static_cast<size_t>(at)].m;
        const uint64_t c = R + 0x18478 + 0xA0 * static_cast<uint64_t>(i);
        m.set<uint16_t>(c + 2, here ? 2 : 0); m.set<uint64_t>(c + 8, id(i));
        if (at == i) { m.set<int32_t>(R + 0x18430, here); m.set<uint64_t>(R + 0x18978, here ? c : 0); }
    }
    void put(int i, bool here) {
        who[static_cast<size_t>(i)].in = here;
        for (int k = 0; k < static_cast<int>(who.size()); ++k) { show(k, i, here); if (here && who[static_cast<size_t>(k)].in) show(i, k, true); }
    }
    void sec(double s) {
        for (const double end = t + s; t < end; t += 1.0 / 60)
            for (auto& w : who) if (w.mod) w.mods.tick(w.m, room, match, w.on, t, &w.net);
    }
    std::string names(int i) { std::string s; for (auto& n : who[static_cast<size_t>(i)].mods.names()) s += n; return s; }
};

TEST(room_mods_find_each_other) {
    {
        ModRoom x(8);                                // 8 人の部屋。1 と 4 は mod を入れていない
        x.who[1].mod = x.who[4].mod = false;
        for (int i = 0; i < 8; ++i) x.put(i, true);
        x.sec(1.5);
        CHECK(x.names(0) == "P2P3P5P6P7" && x.names(7) == "P0P2P3P5P6");
        CHECK(x.who[0].mods.others() == 7 && x.who[0].mods.found() == 5 && x.who[0].mods.has(ModRoom::id(2)) && !x.who[0].mods.has(ModRoom::id(1)));
        x.sec(60);
        CHECK(x.who[0].net.sent[ModRoom::id(1)] == 4 && x.who[0].net.sent[ModRoom::id(4)] == 4);  // 返事が無ければ 4 回でやめる
        CHECK(x.who[0].net.sent[ModRoom::id(2)] <= 2 && x.who[0].net.sent.count(ModRoom::id(0)) == 0 && x.who[0].net.biggest == 8);
        CHECK(x.who[0].m.writes == 0);
        x.put(3, false); x.sec(1);
        CHECK(x.names(0) == "P2P3P5P6P7");           // 一瞬消えただけでは忘れない
        x.sec(2);
        CHECK(x.names(0) == "P2P5P6P7" && x.names(3).empty() && !x.who[3].mods.inRoom() && x.who[0].mods.others() == 6);
        const int before = x.who[0].net.sent[ModRoom::id(3)];
        x.sec(20);
        CHECK(x.who[0].net.sent[ModRoom::id(3)] == before);  // 出ていった人には送らない
        x.put(3, true); x.sec(1.5);
        CHECK(x.names(0) == "P2P3P5P6P7" && x.names(3) == "P0P2P5P6P7");
    }
    {
        ModRoom x(2);                                // 相手の一覧に自分がまだ出ていないうちに合図が届いても、出てから返事をする
        x.show(0, 0, true); x.show(0, 1, true); x.show(1, 1, true); x.sec(1);
        CHECK(x.names(0).empty() && x.who[1].net.sent.empty());
        x.show(1, 0, true); x.sec(1);
        CHECK(x.names(0) == "P1" && x.names(1) == "P0");
    }
    {
        ModRoom x(2);                                // 部屋にいない人からの合図・壊れた合図
        x.put(0, true); x.sec(0.5);
        x.who[0].net.box.push_back({ModRoom::id(1), std::string("P4IM\x01\x01\x00\x00", 8)});
        for (const char* bad : {"", "P4IM", "xxxxxxxxxxxxxxxx"}) x.who[0].net.box.push_back({ModRoom::id(1), bad});
        x.sec(15);
        CHECK(x.who[0].net.sent.empty() && x.names(0).empty() && x.who[0].net.box.empty());
    }
    auto never = [](auto&& change) {                 // 送らない場面
        ModRoom x(2);
        x.put(0, true); x.put(1, true);
        change(x.who[0]);
        x.sec(5);
        CHECK(x.who[0].net.sent.empty() && x.names(0).empty() && x.names(1).empty());
    };
    never([](ModRoom::Who& w) { w.on = false; });
    never([](ModRoom::Who& w) { w.m.set<uint32_t>(ModRoom::R + 0x18460, 0x0C000110); });   // ランクマッチ
    never([](ModRoom::Who& w) { w.m.set<int32_t>(ModRoom::Q, 6); });                       // 部屋の外
    never([](ModRoom::Who& w) { w.m.set<int32_t>(ModRoom::R + 0x18430, 0); });
    never([](ModRoom::Who& w) { w.net.id += 100; });                                       // 自分の番号が合わない
    {
        ModRoom x(2);                                // 途中で切ると消え、入れ直すとまた探す。前の版の相手は、対戦の共有で分かる
        x.put(0, true); x.put(1, true); x.sec(1);
        CHECK(x.names(0) == "P1");
        x.who[0].on = false; x.sec(0.1);
        CHECK(x.names(0).empty());
        x.who[0].on = true; x.sec(1.5);
        CHECK(x.names(0) == "P1");
        ModRoom y(2);
        y.who[1].mod = false;
        y.put(0, true); y.put(1, true); y.sec(1);
        CHECK(y.names(0).empty());
        y.who[0].mods.tick(y.who[0].m, y.room, y.match, true, y.t, &y.who[0].net, ModRoom::id(1));
        y.sec(1);
        CHECK(y.names(0) == "P1");
    }
}

TEST(room_mods_shown_in_game) {
    JoinGame x;
    struct Net : ShareTransport {
        std::vector<std::pair<uint64_t, std::string>> box;
        int sent = 0;
        uint64_t selfId() override { return JoinGame::kBase; }
        bool send(uint64_t, const std::string&) override { ++sent; return true; }
        bool receive(uint64_t* f, std::string* b) override { if (box.empty()) return false; *f = box.front().first; *b = box.front().second; box.erase(box.begin()); return true; }
    } net;
    auto& m = x.m();
    m.set<uint32_t>(JoinGame::R + 0x18460, 0x111);
    m.set<int32_t>(JoinGame::Q, 7);
    x.names[JoinGame::kBase + 2] = "Ann";
    x.ctl().setRoomTransport(&net);
    x.sec(1);
    CHECK(net.sent == 1 && x.ctl().roomModNames().empty());
    x.put(2, 2, 40); x.sec(0.3);
    CHECK(x.lines().size() == 1 && !x.lines()[0].mod);
    net.box.push_back({JoinGame::kBase + 2, std::string("P4IM\x01\x01\x00\x00", 8)});
    x.sec(0.3);
    CHECK(x.lines().size() == 1 && x.lines()[0].mod && x.ctl().roomModNames() == "Ann" && x.ctl().roomMods().found() == 1);
    m.set<int32_t>(JoinGame::Q + 0x2D4, 0);          // 試合の外（部屋）では、パネルに名前を出す
    x.sec(0.3);
    std::string all;
    for (auto& s : uiText(x.ctl().panelWindow())) all += s + "|";
    CHECK(all.find("Ann") != std::string::npos && all.find("1 / 2 人") != std::string::npos);
    x.ctl().onToolAction(Action::ToggleTools, m, &m);
    goRow(x.ctl(), m, "同じ mod の人");
    x.ctl().onToolKey(MenuKey::Right, m, &m);
    bool saved = false;
    for (auto& v : x.ctl().takeToolIni()) saved |= v.section == "online" && v.key == "room_mods" && v.value == "false";
    CHECK(saved);
    const int sent = net.sent;
    x.sec(5);
    CHECK(net.sent == sent && x.ctl().roomModNames().empty());
}

// ---------------------------------------------------------------- 言語

// かな・漢字があるか（・や記号は数えない）
static bool hasJa(const std::string& s, bool kanji = true) {
    for (size_t i = 0; i + 2 < s.size(); ++i) {
        const unsigned a = static_cast<uint8_t>(s[i]), b = static_cast<uint8_t>(s[i + 1]), c = static_cast<uint8_t>(s[i + 2]);
        if (a < 0xE3 || a > 0xE9) continue;
        const unsigned u = (a & 15) << 12 | (b & 63) << 6 | (c & 63);
        if ((u >= 0x3041 && u <= 0x3096) || (u >= 0x30A1 && u <= 0x30FA) || (kanji && u >= 0x3400 && u <= 0x9FFF)) return true;
    }
    return false;
}

struct LangScope {  // 終わったら日本語に戻す
    explicit LangScope(Lang l) { setLang(l); }
    ~LangScope() { setLang(Lang::Ja); }
};

// 入力遅延。ゲームの入力のやり取り（準備・書く・送る・受け取る・先読みの直し）を 2 台分まねて、2 人の使った入力が最後まで同じになるかを見る
struct DelayPair : CardPair {
    struct Packet { int at, round, count; std::vector<uint16_t> in; };
    static constexpr int kStride = 0x2328;
    std::deque<Packet> wire[2];             // p が受け取るもの
    std::map<int, uint16_t> guess[2];       // 先読みで使った相手の入力
    std::vector<uint16_t> used[2][2];       // [台][人] そのラウンドで最後に使われた入力
    int now = 0, lag = 4;
    uint32_t seed = 1;
    int stuck[2] = {0, 0};
    bool lostState = false;
    bool changedConfirmed = false;          // 届いたと扱って使ったあとの入力が変わった（＝同期ずれ）
    bool tickOn[2] = {true, true};
    DelayPair(int a, int b, const char* more = "") : CardPair(cfg(a, more).c_str(), cfg(b, more).c_str()) {
        for (auto& x : g) {
            auto& m = x.m;
            m.set<int32_t>(R + 0x183C4, 3); m.set<int32_t>(R + 0x183CC, 1); m.set<uint8_t>(R + 0x18394, 0); m.set<uint16_t>(R + 0x1839C, 777);
            m.set<uint32_t>(R + 0x18384, 0x30A030A); m.set<uint32_t>(R + 0x18388, 0x3030303); m.set<int32_t>(R + 0x1838C, 0); m.set<int32_t>(R + 0x18390, 0);
        }
        loaded(0); loaded(1);
    }
    static std::string cfg(int v, const char* more) { return "input_delay = " + std::to_string(v) + "\n" + more; }
    FakeMemory& m(int p) { return g[p].m; }
    int table(int p) { return m(p).get<uint8_t>(R + 0x18394); }
    uint64_t countAt(int p, int side) { return R + 0x18384 + (side + table(p) * 2) * 2; }
    int count(int p, int side) { return m(p).get<uint16_t>(countAt(p, side)); }
    uint64_t inputAt(int p, int side, int f) { return R + 0x6A44 + static_cast<uint64_t>((side + table(p) * 2) * kStride + f) * 2; }
    int frame(int p) { return m(p).get<uint16_t>(R + 0x1839C); }
    int own(int p) { return count(p, p) - frame(p); }
    void tickMod(int p) { if (tickOn[p]) c[p]->tick(m(p), t, 1920, 1080, &m(p)); }
    void prepare(int p, int round) {
        const int t1 = table(p) ? 0 : 1;
        m(p).set<uint8_t>(R + 0x18394, static_cast<uint8_t>(t1));
        m(p).set<uint32_t>(R + 0x18384 + t1 * 4, 0x00030003); m(p).set<int32_t>(R + 0x1838C + t1 * 4, round);
        m(p).set<uint16_t>(R + 0x1839C, 0); m(p).set<int32_t>(R + 0x183CC, 0);
        for (int side : {0, 1}) for (int f = 0; f < 400; ++f) m(p).set<uint16_t>(inputAt(p, side, f), 0);
        guess[p].clear();
        used[p][0].assign(400, 0); used[p][1].assign(400, 0);
    }
    void receive(int p) {
        while (!wire[p].empty() && wire[p].front().at <= now) {
            const Packet k = wire[p].front();
            wire[p].pop_front();
            const int o = 1 - p, have = count(p, o);
            if (k.round != m(p).get<int32_t>(R + 0x1838C + table(p) * 4) || k.count - have > 20 || k.count < have) continue;
            for (size_t i = 0; i < k.in.size(); ++i) {
                const int f = k.count - 1 - static_cast<int>(i);
                const uint16_t old = m(p).get<uint16_t>(inputAt(p, o, f));
                if (f < have && f < frame(p) && old != k.in[i]) changedConfirmed = true;
                m(p).set<uint16_t>(inputAt(p, o, f), k.in[i]);
            }
            m(p).set<uint16_t>(countAt(p, o), static_cast<uint16_t>(k.count));
        }
        for (auto it = guess[p].begin(); it != guess[p].end();)  // 先読みが届いた入力と違えば巻き戻して直す
            if (it->first < count(p, 1 - p)) { used[p][1 - p][static_cast<size_t>(it->first)] = m(p).get<uint16_t>(inputAt(p, 1 - p, it->first)); it = guess[p].erase(it); }
            else ++it;
    }
    void step(int p, int round) {
        const int f = frame(p), o = 1 - p;
        if (count(p, o) > f) m(p).set<int32_t>(R + 0x183CC, 1);
        else if (!m(p).get<int32_t>(R + 0x183CC)) { ++stuck[p]; return; }     // 相手の最初の入力を待つ
        const int first = guess[p].empty() ? 0 : guess[p].begin()->first;     // ゲームは 0 を「先読みしていない」と扱う
        if (first && f - first >= 12) return;                                 // 先読みの上限で待つ
        if (!guess[p].empty() && f - guess[p].begin()->first >= 12) lostState = true;  // 戻る先の保存（12 個）が消える
        if (count(p, o) <= f && count(p, o) == 0) lostState = true;           // 表の手前を読む
        const int at = count(p, p);
        seed = seed * 1103515245 + 12345;
        m(p).set<uint16_t>(inputAt(p, p, at), static_cast<uint16_t>(1 + (seed >> 16 & 0x1FF)));  // ラウンドの一番始めから、でたらめに押し続ける
        m(p).set<uint16_t>(countAt(p, p), static_cast<uint16_t>(at + 1));
        Packet k{now + lag, round, at + 1, {}};
        for (int i = 0; i < 20 && at - i >= 0; ++i) k.in.push_back(m(p).get<uint16_t>(inputAt(p, p, at - i)));
        wire[o].push_back(k);
        used[p][p][static_cast<size_t>(f)] = m(p).get<uint16_t>(inputAt(p, p, f));
        const int have = count(p, o);
        if (have <= f) guess[p][f] = 0;
        used[p][o][static_cast<size_t>(f)] = m(p).get<uint16_t>(inputAt(p, o, have > f ? f : have - 1));
        m(p).set<uint16_t>(R + 0x1839C, static_cast<uint16_t>(f + 1));
    }
    // start1 = 2 台目が何フレーム遅れて準備を終えるか
    void playRound(int round, int frames, int start1) {
        const int start = now;
        bool ready[2] = {false, false};
        for (int i = 0; i < frames + 60 + start1; ++i, ++now, t += 1.0 / 60)
            for (int p : {0, 1}) {
                receive(p);
                if (!ready[p]) { if (now >= start + (p ? start1 : 0)) { prepare(p, round); ready[p] = true; } }
                else if (frame(p) < frames) step(p, round);
                tickMod(p);
            }
    }
    bool same(int frames) {
        for (int side : {0, 1}) for (int f = 0; f < frames; ++f) if (used[0][side][static_cast<size_t>(f)] != used[1][side][static_cast<size_t>(f)]) return false;
        return true;
    }
    void enter() { scene(7); run(90); scene(0xB); run(60); scene(0xC); }
};
// オンラインのトレーニングの個別設定。ゲームへの差し込みをまねて、2 台が同じ値を返すかを見る
struct TrainPair : CardPair {
    struct Hook {  // win/train_hook.cpp と同じ動き
        bool in = false, on = false; int asked = 0, match = -1; TrainValues v[2];
        void apply(const TrainOut& o) {
            if (o.match != match) { match = o.match; on = false; asked = 0; }
            if (!o.on) on = false;
            if (o.on && !on) { v[0] = o.value[0]; v[1] = o.value[1]; on = true; }
            in = o.hook;
        }
        int ask(int side, size_t item) {
            const int game = trainItems()[item].game;
            if (!in) return game;
            if (!asked) asked = on ? 2 : 1;
            return on && asked == 2 && v[side][item] != kTrainGame ? v[side][item] : game;
        }
    } hook[2];
    TrainPair(const char* a, const char* b) : CardPair(a, b) {}
    void go(int k, bool with0 = true, bool with1 = true) {
        for (int i = 0; i < k; ++i, t += 1.0 / 60) for (int p : {0, 1}) {
            if (!(p ? with1 : with0)) continue;
            c[p]->setTrainHook(hook[p].in, static_cast<TrainAsked>(hook[p].asked));
            c[p]->tick(g[p].m, t, 1920, 1080, &g[p].m);
            hook[p].apply(c[p]->trainSet().out());
        }
    }
    static size_t item(const char* key) { for (size_t i = 0; i < kTrainItems; ++i) if (std::string(trainItems()[i].key) == key) return i; return 99; }
    bool same() { bool ok = true; for (int side : {0, 1}) for (size_t i = 0; i < kTrainItems; ++i) ok &= hook[0].ask(side, i) == hook[1].ask(side, i); return ok; }
    bool game() { bool ok = true; for (auto& h : hook) for (int side : {0, 1}) for (size_t i = 0; i < kTrainItems; ++i) ok &= h.ask(side, i) == trainItems()[i].game; return ok; }
    void enter() { scene(7); go(120); scene(0xB); go(90); scene(0xC); go(5); }
};
TEST(train_values_text) {
    CHECK(trainItems().size() == kTrainItems && trainCharas().size() == 14);
    for (auto& i : trainItems()) CHECK((i.labels.empty() || static_cast<int>(i.labels.size()) == i.max) && i.game <= i.max && i.max < 255);
    const auto v = trainFromText("junpei_score:30, junpei_cry:0, aigis_ammo_max:121, nothing:1, rise_analyze:x, junpei_count:, marie_weather:4");
    CHECK(trainToText(v) == "junpei_score:30, junpei_cry:0, marie_weather:4");
    CHECK(trainFromText(trainToText(v)) == v && trainToText(trainNone()).empty() && trainFromText("") == trainNone());
    CHECK(trainLabel(static_cast<int>(TrainPair::item("junpei_score")), 30) == "30" && trainLabel(static_cast<int>(TrainPair::item("junpei_cry")), 1) == "発動しない" && trainLabel(0, 0) == "通常" && trainLabel(0, 255) == "ゲームのまま");
}
TEST(train_values_agree_between_two) {
    const size_t score = TrainPair::item("junpei_score"), cry = TrainPair::item("junpei_cry"), rise = TrainPair::item("rise_analyze");
    const char* A = "train_set = true\ntrain_values = junpei_score:30, junpei_cry:0\n", *B = "train_set = true\ntrain_values = junpei_score:5, rise_analyze:0\n";
    TrainPair x(A, B);
    x.enter();
    CHECK(x.hook[0].in && x.hook[1].in && x.hook[0].on && x.hook[1].on);
    CHECK(x.same() && x.hook[0].ask(0, score) == 30 && x.hook[0].ask(1, score) == 5 && x.hook[1].ask(0, cry) == 0 && x.hook[1].ask(1, cry) == 1 && x.hook[0].ask(1, rise) == 0 && x.hook[0].ask(0, rise) == 1);
    x.go(60);
    CHECK(x.c[0]->trainSet().used() && x.c[1]->trainSet().used());
    // 試合の途中で値やオン・オフを変えても、今の試合は変わらない
    auto& m = x.g[0].m;
    x.c[0]->onToolAction(Action::ToggleTools, m, &m); goRow(*x.c[0], m, "トレーニングの個別設定");
    x.c[0]->onToolKey(MenuKey::Right, m, &m); x.go(60);
    CHECK(x.same() && x.hook[0].ask(0, score) == 30 && x.c[0]->trainSet().used());
    // 3 人目が来ても、合図が切れても変わらない
    for (auto& g : x.g) g.m.set<uint8_t>(TrainPair::R + 0x18468, 3);
    x.go(300);
    CHECK(x.same() && x.hook[1].ask(0, score) == 30);
    for (auto& g : x.g) g.m.set<uint8_t>(TrainPair::R + 0x18468, 2);
    // 次の試合からは、切ったので使わない
    x.enter();
    CHECK(x.game() && !x.hook[0].in && !x.hook[1].in);
    // もう一度オンにして値を変えると、その次から
    x.c[0]->onToolKey(MenuKey::Right, m, &m);
    x.c[0]->onToolKey(MenuKey::Enter, m, &m);
    CHECK(x.c[0]->toolsWindow().title == "トレーニングの個別設定");
    for (int i = 0; i < 20; ++i) { x.c[0]->toolsWindow(); bool found = false; for (auto& r : x.c[0]->toolsWindow().rows) found |= r.label == "得点"; if (found) break; goRow(*x.c[0], m, "キャラクター"); x.c[0]->onToolKey(MenuKey::Right, m, &m); }
    goRow(*x.c[0], m, "得点"); x.c[0]->onToolKey(MenuKey::K9, m, &m); x.c[0]->onToolKey(MenuKey::Right, m, &m);
    std::string saved;
    for (auto& v : x.c[0]->takeToolIni()) if (v.section == "online" && v.key == "train_values") saved = v.value;
    CHECK(saved == "junpei_score:41, junpei_cry:0");
    x.go(30);
    CHECK(x.game());
    x.enter();
    CHECK(x.same() && x.hook[1].ask(0, score) == 41 && x.hook[1].ask(1, score) == 5);
}
TEST(train_values_need_both_and_the_right_room) {
    const char* on = "train_set = true\ntrain_values = junpei_score:30\n", *off = "train_values = junpei_score:30\n";
    auto native = [](const char* a, const char* b, const std::function<void(TrainPair&)>& edit) {
        TrainPair x(a, b);
        edit(x);
        x.enter();
        CHECK(x.game() && !x.hook[0].on && !x.hook[1].on);
        x.go(60);
        CHECK(x.game() && !x.c[0]->trainSet().used() && !x.c[1]->trainSet().used());
        return x.hook[0].in || x.hook[1].in;
    };
    CHECK(!native(off, off, [](TrainPair&) {}));
    CHECK(!native(on, off, [](TrainPair&) {}));
    CHECK(!native("", on, [](TrainPair&) {}));
    CHECK(!native(on, on, [](TrainPair& x) { for (auto& g : x.g) g.m.set<int32_t>(TrainPair::Q + 0x240, 0); }));   // ランクマッチ
    CHECK(!native(on, on, [](TrainPair& x) { for (auto& g : x.g) g.m.set<uint8_t>(TrainPair::R + 0x18468, 3); }));  // 3 人の部屋
    CHECK(!native(on, on, [](TrainPair& x) { for (auto& g : x.g) g.m.set<int32_t>(TrainPair::Q + 0x2DC, 2); }));    // 観戦
    {   // 片方のゲームだけ、約束より先に値を尋ねた。2 人ともゲームの値に戻り、次の試合からはまた使える
        TrainPair x(on, on);
        x.scene(7); x.go(120); x.scene(0xB);
        x.hook[1].ask(0, 0);
        x.go(60); x.scene(0xC); x.go(5);
        x.same(); x.go(120);
        CHECK(x.game() && !x.c[0]->trainSet().used() && !x.c[1]->trainSet().used());
        x.enter();
        CHECK(x.same() && x.hook[0].ask(0, TrainPair::item("junpei_score")) == 30);
    }
    {   // 自分が使い始めたあとで、相手が使えなかったと分かった
        TrainPair x(on, on);
        x.scene(7); x.go(120); x.scene(0xB); x.go(60);
        CHECK(x.hook[0].on && x.hook[1].on);
        x.hook[1].on = false; x.hook[1].asked = 1;
        x.scene(0xC); x.hook[0].ask(0, 0); x.go(120);
        CHECK(x.game() && x.c[0]->trainSet().failed() && x.c[1]->trainSet().failed());
    }
    {   // 差し込めなかった側がいれば使わない
        TrainPair x(on, on);
        for (int i = 0; i < 300; ++i) { if (i == 120) x.scene(0xB); if (i == 220) x.scene(0xC); x.go(1); x.hook[1].in = false; }
        CHECK(!x.hook[1].on && !x.c[1]->trainSet().used());
        x.hook[0].ask(0, 0); x.go(120);
        CHECK(!x.c[0]->trainSet().used() || x.c[0]->trainSet().failed() || !x.hook[0].on);
    }
}
TEST(train_values_hints_in_match) {
    const char* A = "train_set = true\ntrain_values = junpei_score:30\n", *B = "train_set = true\n";
    auto hints = [](TrainPair& x, int p) { std::string s; for (auto& r : x.c[p]->panelWindow().rows) if (r.kind == UiRow::Kind::Text && r.tone == UiRow::Tone::Warn) s += r.label.substr(0, 12) + "|"; return s; };
    auto stat = [](TrainPair& x, int p) { for (auto& r : x.c[p]->panelWindow().rows) if (r.label == "個別設定") return r.value; return std::string(); };
    auto prep = [](TrainPair& x, int c0, int c1, int set, int role = 1) {
        for (auto& g : x.g) {
            g.m.set<int32_t>(FakeGame::MAIN + 0x135000, set); g.m.set<int32_t>(TrainPair::Q + 0x2DC, role);
            g.m.set<int32_t>(TrainPair::INFO + 0x454, c0); g.m.set<int32_t>(TrainPair::INFO + 0x47C, c1);
        }
    };
    auto set = [](TrainPair& x, int v) { for (auto& g : x.g) g.m.set<int32_t>(FakeGame::MAIN + 0x135000, v); };
    const std::string game = std::string("ゲームのトレ").substr(0, 12) + "|", mine = std::string("自分のキャラ").substr(0, 12) + "|", theirs = std::string("相手が、まだ").substr(0, 12) + "|", next = std::string("変えた値は、").substr(0, 12) + "|", again = std::string("選んだ値は、").substr(0, 12) + "|";
    TrainPair x(A, B);
    prep(x, 14, 14, 0);
    x.enter(); x.same(); x.go(60);
    CHECK(hints(x, 0).empty());                                   // 始まってすぐは出さない
    x.go(200);
    CHECK(hints(x, 0) == game + theirs && hints(x, 1) == game + mine && stat(x, 0) == "通常");
    set(x, 1); x.go(5);
    CHECK(hints(x, 0) == theirs && hints(x, 1) == mine && stat(x, 0) == "選んだ値");
    auto& m = x.g[1].m;                                            // 試合の途中で値を選んだ
    x.c[1]->onToolAction(Action::ToggleTools, m, &m); goRow(*x.c[1], m, "トレーニングの個別設定"); x.c[1]->onToolKey(MenuKey::Enter, m, &m);
    goRow(*x.c[1], m, "キャラクター");
    for (int i = 0; i < 14; ++i) { bool f = false; for (auto& r : x.c[1]->toolsWindow().rows) f |= r.label == "得点"; if (f) break; x.c[1]->onToolKey(MenuKey::Right, m, &m); }
    goRow(*x.c[1], m, "得点"); x.c[1]->onToolKey(MenuKey::Right, m, &m); x.go(5);
    CHECK(hints(x, 1) == next);
    x.enter(); x.same(); x.go(200);
    CHECK(hints(x, 0).empty() && hints(x, 1).empty() && x.hook[0].ask(1, TrainPair::item("junpei_score")) == 0);
    set(x, 2); x.go(5); CHECK(!hints(x, 0).empty()); set(x, 1);
    {   // 相手がまだオンにしていない・個別設定の無いキャラどうし・ふつうの対戦
        TrainPair y(A, ""); prep(y, 14, 14, 1); y.enter(); y.go(250); CHECK(hints(y, 0) == again && hints(y, 1).empty());
        TrainPair z(A, B); prep(z, 0, 15, 0); z.enter(); z.go(250); CHECK(hints(z, 0).empty() && hints(z, 1).empty());
        TrainPair w(A, B); prep(w, 14, 14, 0, 0); w.enter(); w.go(250); CHECK(hints(w, 0).empty() && hints(w, 1).empty());
    }
}
TEST(net_delay_keeps_both_sides_in_sync) {
    for (int a = 0; a <= 6; ++a)
        for (int b : {0, 1, 2, 3, 6})
            for (int lag : {1, 4, 9}) {
                DelayPair x(a, b);
                x.lag = lag;
                x.enter();
                const int want = std::max(a, b), code = delayCode(want);
                for (int r = 0; r < 3; ++r) {
                    x.playRound(r + (r ? 0 : 7), 90, r ? lag % 3 : 5);
                    CHECK(x.own(0) == want && x.own(1) == want);
                    CHECK(x.same(90) && !x.changedConfirmed && !x.lostState && x.frame(0) == 90 && x.frame(1) == 90);
                    CHECK(x.c[0]->netDelay().current() == code && x.c[1]->netDelay().current() == code && !x.c[0]->netDelay().failed() && !x.c[1]->netDelay().failed());
                }
                CHECK(x.c[0]->netDelay().rounds() == 3 && x.c[1]->netDelay().rounds() == 3);
            }
}
TEST(net_delay_needs_both_and_the_right_room) {
    using Edit = std::function<void(DelayPair&)>;
    auto native = [](int a, int b, Edit edit, const char* more = "") {
        DelayPair x(a, b, more);
        edit(x);
        x.scene(7); x.run(90); edit(x); x.scene(0xB); x.run(60); edit(x); x.scene(0xC);
        x.playRound(7, 60, 3);
        CHECK(x.own(0) == 3 && x.own(1) == 3 && x.same(60) && !x.changedConfirmed);
        CHECK(!x.c[0]->netDelay().agreed() && !x.c[1]->netDelay().agreed());
    };
    native(-1, -1, [](DelayPair&) {});
    native(0, -1, [](DelayPair&) {});
    native(1, -1, [](DelayPair&) {});                                                             // 片方だけ
    native(-1, 6, [](DelayPair&) {});
    native(0, 0, [](DelayPair& x) { for (int p : {0, 1}) x.m(p).set<int32_t>(DelayPair::Q + 0x240, 0); });
    native(0, 0, [](DelayPair& x) { for (int p : {0, 1}) x.m(p).set<uint8_t>(DelayPair::R + 0x18468, 3); });
    native(1, 1, [](DelayPair& x) { for (int p : {0, 1}) x.m(p).set<int32_t>(DelayPair::Q + 0x240, 0); });   // ランクマッチ
    native(1, 1, [](DelayPair& x) { for (int p : {0, 1}) x.m(p).set<uint8_t>(DelayPair::R + 0x18468, 3); }); // 3 人の部屋
    native(1, 1, [](DelayPair& x) { x.m(1).set<int32_t>(DelayPair::R + 0x183C4, 1); });          // 直接つながっていない
    native(1, 1, [](DelayPair& x) { x.tickOn[1] = false; x.c[1]->setShareTransport(nullptr); }); // 相手が mod を入れていない
    {   // 共有を切っていても使える。選び直しは対戦カードに入るまで
        DelayPair x(1, 2, "share = off\n");
        x.scene(7); x.run(90);
        CHECK(x.c[0]->netDelay().agreed() == 2 && x.c[1]->netDelay().agreed() == 2 && x.c[0]->netDelay().peerWant() == 2);
        x.scene(0xB); x.run(10);
        for (int p : {0, 1}) x.m(p).set<uint8_t>(DelayPair::R + 0x18468, 3);                     // カードの間に 3 人目が来ても、2 人の約束は変わらない
        x.run(10); x.scene(0xC);
        x.playRound(7, 60, 4);
        CHECK(x.own(0) == 2 && x.own(1) == 2 && x.same(60));
        // 次の試合。3 人のままなら使わない
        x.scene(7); x.run(90); x.scene(0xB); x.run(30); x.scene(0xC); x.playRound(8, 60, 4);
        CHECK(x.own(0) == 3 && x.own(1) == 3 && x.same(60));
        // 2 人に戻れば、また約束する。先に戻った側の合図が早すぎても、送り直しで届く
        for (int p : {0, 1}) x.m(p).set<uint8_t>(DelayPair::R + 0x18468, 2);
        x.m(0).set<int32_t>(DelayPair::INFO + 0x94, 7); x.run(40);
        x.m(1).set<int32_t>(DelayPair::INFO + 0x94, 7); x.run(90);
        x.scene(0xB); x.run(30); x.scene(0xC); x.playRound(9, 60, 4);
        CHECK(x.own(0) == 2 && x.own(1) == 2 && x.same(60) && !x.changedConfirmed);
    }
    {   // 片方だけ間に合わなかったら、まだ動き出していない側は戻し、次のラウンドからは 2 人ともゲームのまま
        DelayPair x(5, 5);
        x.enter();
        x.playRound(7, 40, 2);
        CHECK(x.own(0) == 5 && x.own(1) == 5);
        x.tickOn[1] = false;                                                                     // 2 台目の mod が準備の間に動けなかった
        const int s = x.now;
        x.prepare(0, 1); x.prepare(1, 1); x.tickMod(0);
        CHECK(x.count(0, 0) == 5 && x.count(1, 1) == 3 && s == x.now);
        x.step(1, 1); x.tickOn[1] = true; x.t += 1.0 / 60; x.tickMod(1); x.tickMod(0); x.tickMod(0);
        CHECK(x.count(0, 0) == 3 && x.c[0]->netDelay().failed() && x.c[1]->netDelay().failed());
        for (int i = 0; i < 40; ++i, ++x.now, x.t += 1.0 / 60) for (int p : {0, 1}) { x.receive(p); x.step(p, 1); x.tickMod(p); }
        CHECK(!x.changedConfirmed);
        x.playRound(2, 40, 2);
        CHECK(x.own(0) == 3 && x.own(1) == 3 && x.same(40) && !x.changedConfirmed);
    }
    {   // 0F で相手だけ間に合わなかったとき。まだ動いていなければ、フレームも動き出しの印も元に戻る
        DelayPair x(0, 0);
        x.enter();
        x.playRound(7, 40, 2);
        CHECK(x.own(0) == 0 && x.own(1) == 0 && x.stuck[0] == 0 && x.stuck[1] == 0);
        x.tickOn[1] = false;
        x.prepare(0, 1); x.prepare(1, 1); x.tickMod(0);
        CHECK(x.count(0, 0) == 1 && x.frame(0) == 1 && x.m(0).get<int32_t>(DelayPair::R + 0x183CC) == 1);
        x.step(1, 1); x.tickOn[1] = true; x.t += 1.0 / 60; x.tickMod(1); x.tickMod(0); x.tickMod(0);
        CHECK(x.count(0, 0) == 3 && x.frame(0) == 0 && x.m(0).get<int32_t>(DelayPair::R + 0x183CC) == 0 && x.c[0]->netDelay().failed());
        x.playRound(2, 40, 2);
        CHECK(x.own(0) == 3 && x.own(1) == 3 && x.same(40) && !x.changedConfirmed);
    }
    {   // メニューの順番と設定の書き方
        CHECK(delayCode(-1) == 0 && delayCode(0) == kDelayZero && delayFrames(kDelayZero) == 0 && delayCode(6) == 6 && delayCode(7) == 0);
    }
    {   // 試合の途中で合図が切れても、決めた値は最後のラウンドまで守る
        DelayPair x(1, 1);
        x.enter();
        x.playRound(7, 40, 2);
        x.c[0]->setShareTransport(nullptr);
        x.playRound(1, 40, 2);
        CHECK(x.own(0) == 1 && x.own(1) == 1 && x.same(40) && !x.changedConfirmed);
    }
}
TEST(i18n_basics) {
    CHECK(lang() == Lang::Ja && std::string(tr("保存")) == "保存" && trf("{1}-{0}", 1, "x") == "x-1");
    CHECK(langFromCode("pt") == Lang::Pt && !langFromCode("auto") && !langFromCode("xx"));
    CHECK(langFromLocale("zh-TW") == Lang::Zh && langFromLocale("pt-BR") == Lang::Pt && langFromLocale("fr-FR") == Lang::En && langFromLocale("ja-JP") == Lang::Ja && langFromLocale("") == Lang::En);
    LangScope s(Lang::Es);
    CHECK(std::string(tr("保存")) == "Guardar" && std::string(tr("訳の無い文")) == "訳の無い文");
    CHECK(std::string(tr("シャドウ")) == "Sombra" && std::string(trc("曲", "シャドウ")) == "Shadow");  // 曲名は公式の英題
    for (Lang l : {Lang::En, Lang::Zh, Lang::Ko, Lang::Pt, Lang::Es, Lang::Ja}) {  // 皆月 翔 と ミナヅキ ショウ は、どの言語でも別の書き方
        setLang(l);
        std::set<std::string> names;
        for (int i = 0; i < kCharaCount; ++i) names.insert(charaName(i));
        CHECK(names.size() == static_cast<size_t>(kCharaCount));
    }
}

// ソースの中の日本語は全部 tr などを通っていて、訳がそろっていること
TEST(i18n_everything_translated) {
    namespace fs = std::filesystem;
    std::map<std::string, const TrRow*> table;
    for (size_t i = 0; i < kTrCount; ++i) {
        const TrRow& r = kTrTable[i];
        CHECK(table.emplace(r.text[0], &r).second);  // 同じキーが 2 つない
        auto marks = [](const std::string& s) { std::multiset<char> m; for (size_t k = 0; k + 2 < s.size(); ++k) if (s[k] == '{' && s[k + 2] == '}') m.insert(s[k + 1]); return m; };
        for (int l = 1; l < kLangs; ++l) {
            const std::string t = r.text[l] ? r.text[l] : "";
            const bool list = t.find("ja 日本語, en English") != std::string::npos;  // 言語の名前の一覧
            const bool ok = !t.empty() && marks(t) == marks(r.text[0]) && (list || !hasJa(t, l != static_cast<int>(Lang::Zh)));
            if (!ok) std::printf("  訳がおかしい: %s [%d] %s\n", r.text[0], l, t.c_str());
            CHECK(ok);
        }
    }
    std::set<std::string> used;
    int files = 0;
    for (auto& f : fs::recursive_directory_iterator(fs::path(P4IM_SOURCE_DIR) / "src")) {
        const std::string name = f.path().filename().u8string(), ext = f.path().extension().u8string();
        if ((ext != ".cpp" && ext != ".hpp") || name.rfind("i18n", 0) == 0) continue;
        if (name == "flow_log.cpp") continue;  // 計測用のファイルの中身。画面には出ず、ふだんはオフなので訳さない
        ++files;
        std::ifstream in(f.path(), std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        const std::string s = ss.str();
        for (size_t i = 0; i < s.size(); ++i) {
            if (s.compare(i, 2, "//") == 0) { i = s.find('\n', i); if (i == std::string::npos) break; continue; }
            if (s.compare(i, 7, "R\"INI(\n") == 0) { i = s.find(")INI\"", i) + 4; continue; }
            if (s[i] == '\'') { i += s[i + 1] == '\\' ? 3 : 2; continue; }
            if (s[i] != '"') continue;
            const size_t open = i;
            std::string text;
            for (++i; i < s.size() && s[i] != '"'; ++i) {
                if (s[i] != '\\') { text += s[i]; continue; }
                ++i;
                text += s[i] == 'n' ? '\n' : s[i] == 'r' ? '\r' : s[i];
            }
            auto before = [&](const std::string& w) { return open >= w.size() && s.compare(open - w.size(), w.size(), w) == 0; };
            if (before("trc(")) continue;                                       // 場面の名前
            const bool wrapped = before("tr(") || before("trf(") || before("N_(");
            if (wrapped) used.insert(text);
            const bool ok = wrapped ? table.count(text) || !hasJa(text) : !hasJa(text);
            if (!ok) std::printf("  %s: %s %s\n", name.c_str(), wrapped ? "訳が無い" : "tr を通っていない", text.c_str());
            CHECK(ok);
        }
    }
    CHECK(files > 40);
    for (auto& [k, r] : table) {
        const bool ok = used.count(k) || k.find('@') != std::string::npos || k.rfind("溜", 0) == 0;
        if (!ok) std::printf("  使われていない訳: %s\n", k.c_str());
        CHECK(ok);
    }
}

// ---------------------------------------------------------------- 新しい版の確認
static std::string releaseJson(const std::string& tag) {
    return "{\"tag_name\":\"" + tag + "\",\"draft\":false,\"body\":\"a \\\"b\\\" \\u3042\\n[]{}\",\"author\":{\"id\":-1.5e3,\"x\":null},\"assets\":[{\"name\":\"other.zip\",\"size\":5000,\"digest\":null,\"browser_download_url\":\"https://x/\"},"
           "{\"name\":\"d3d9.dll\",\"size\":1304064,\"digest\":\"sha256:x\",\"browser_download_url\":\"https://x/d3d9.dll\"}]}";
}
TEST(hitbox_layers) {
    std::vector<ScreenRect> v;
    int n = 0;
    for (BoxKind k : {BoxKind::Hit, BoxKind::Push, BoxKind::Hurt, BoxKind::Throw, BoxKind::Hurt}) { ScreenRect r; r.kind = k; r.player = n++; v.push_back(r); }
    layerBoxes(v);
    CHECK(v[0].player == 2 && v[1].player == 4 && v[2].kind == BoxKind::Push && v[3].kind == BoxKind::Throw && v[4].kind == BoxKind::Hit);
    CHECK(scaleAlpha(0x40123456, 100) == 0x40123456 && scaleAlpha(0x40123456, 0) == 0x00123456 && scaleAlpha(0x40123456, 50) == 0x20123456 && scaleAlpha(0xC0123456, 200) == 0xFF123456);
    CHECK(Settings::fromIni(Ini::parse("[hitbox]\nline = 99\nfill = -5\n"), nullptr).colors.line == 10 && Settings::fromIni(Ini::parse("[hitbox]\nfill = -5\n"), nullptr).colors.fill == 0);
    CHECK(Settings::fromIni(Ini::parse(""), nullptr).colors.line == 1);
    ToolGame g;  // ツールで変えて、設定に残る
    Controller c = makeController(g, nullptr);
    for (int i = 0; i < 40; ++i) c.tick(g.m, i / 60.0, 1920, 1080, &g.m);
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    goRow(c, g.m, "判定");
    CHECK(c.view().hitboxes); c.onToolKey(MenuKey::Left, g.m, &g.m); CHECK(!c.view().hitboxes); c.onToolKey(MenuKey::Right, g.m, &g.m); CHECK(c.view().hitboxes);
    c.onToolKey(MenuKey::Enter, g.m, &g.m); CHECK(c.toolsWindow().title == "判定");
    goRow(c, g.m, "枠の太さ"); c.onToolKey(MenuKey::Right, g.m, &g.m);
    CHECK(c.settings().colors.line == 2);
    for (int i = 0; i < 9; ++i) c.onToolKey(MenuKey::Right, g.m, &g.m);
    CHECK(c.settings().colors.line == 10);
    goRow(c, g.m, "塗りの濃さ"); c.onToolKey(MenuKey::Left, g.m, &g.m);
    CHECK(c.settings().colors.fill == 80);
    const auto ini = c.takeToolIni();
    CHECK(ini.size() >= 2 && ini.back().section == "hitbox" && ini.back().key == "fill" && ini.back().value == "80");
}
TEST(hitbox_filter) {
    ScreenRect r;
    BoxFilter f;
    for (BoxKind k : {BoxKind::Hurt, BoxKind::Hit, BoxKind::Push, BoxKind::Throw}) for (int p : {0, 1, 2}) { r.kind = k; r.player = p; CHECK(f.shows(r)); }
    f.push = false; r.kind = BoxKind::Push; CHECK(!f.shows(r)); r.kind = BoxKind::Throw; CHECK(f.shows(r));
    f.side[0] = false; r.kind = BoxKind::Hit; r.player = 0; CHECK(!f.shows(r)); r.player = 1; CHECK(f.shows(r)); r.player = 2; CHECK(f.shows(r));  // 持ち主が分からないものは残す
    f.side[1] = false; CHECK(!f.shows(r));
    // v18 までの設定（show_push が投げ間合いも兼ねていた）を引き継ぐ
    auto old = Settings::fromIni(Ini::parse("[hitbox]\nshow_push = false\n"), nullptr).boxes;
    CHECK(!old.push && !old.throwRange && old.hurt && old.hit && old.origin && old.side[0] && old.side[1]);
    // 画面で選ぶと、その種類だけ消えて、設定に残る
    ToolGame g;
    Controller c = makeController(g, nullptr);
    double t = 0;
    auto run = [&](int n) { for (int i = 0; i < n; ++i, t += 1.0 / 60) { c.tick(g.m, t, 1920, 1080, &g.m); } };
    run(40);
    auto count = [&](BoxKind k, int p) { return std::count_if(c.rects().begin(), c.rects().end(), [&](const ScreenRect& q) { return q.kind == k && q.player == p; }); };
    const auto hurt0 = count(BoxKind::Hurt, 0), hurt1 = count(BoxKind::Hurt, 1);
    CHECK(hurt0 > 0 && hurt1 > 0 && c.origins().size() == 2);
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    goRow(c, g.m, "判定"); c.onToolKey(MenuKey::Enter, g.m, &g.m);
    goRow(c, g.m, "1P"); c.onToolKey(MenuKey::Enter, g.m, &g.m); run(1);
    CHECK(count(BoxKind::Hurt, 0) == 0 && count(BoxKind::Hurt, 1) == hurt1 && c.origins().size() == 1);
    c.onToolKey(MenuKey::Enter, g.m, &g.m);
    goRow(c, g.m, "喰らい判定"); c.onToolKey(MenuKey::Right, g.m, &g.m); run(1);
    CHECK(count(BoxKind::Hurt, 0) == 0 && count(BoxKind::Hurt, 1) == 0 && c.origins().size() == 2);
    c.takeToolIni();
    goRow(c, g.m, "押し合い判定"); c.onToolKey(MenuKey::Right, g.m, &g.m);
    std::string text = "[hitbox]\n";
    for (auto& i : c.takeToolIni()) text += i.key + " = " + i.value + "\n";
    const auto kept = Settings::fromIni(Ini::parse(text), nullptr).boxes;
    CHECK(!kept.push && kept.throwRange);
    c.onToolKey(MenuKey::Backspace, g.m, &g.m); CHECK(c.toolsOpen() && c.toolsWindow().title == "ツール");
    c.onToolKey(MenuKey::Enter, g.m, &g.m); CHECK(c.toolsWindow().title == "判定");
    c.switchMenu(g.m); CHECK(c.toolsOpen() && c.toolsWindow().title == "ツール");
}
TEST(game_rect_16_9) {
    auto is = [](int sw, int sh, int x, int y, int w, int h) { const auto r = gameRect(sw, sh); return r.x == x && r.y == y && r.w == w && r.h == h; };
    CHECK(is(1920, 1080, 0, 0, 1920, 1080) && is(1280, 720, 0, 0, 1280, 720) && is(3840, 2160, 0, 0, 3840, 2160) && is(1366, 768, 0, 0, 1366, 768));
    CHECK(is(3440, 1440, 440, 0, 2560, 1440) && is(2560, 1080, 320, 0, 1920, 1080) && is(5120, 1440, 1280, 0, 2560, 1440));  // 横長は左右が帯
    CHECK(is(1920, 1200, 0, 60, 1920, 1080) && is(1024, 768, 0, 96, 1024, 576));                                             // 縦長は上下が帯
    CHECK(is(0, 0, 0, 0, 0, 0));
}
TEST(update_versions) {
    auto newer = [](const char* a, const char* b) { return newerThan(*parseVersion(a), *parseVersion(b)); };
    CHECK(newer("v19", "18") && newer("18", "18-test2") && newer("18.1", "18") && newer("19-test", "18") && !newer("17", "18-test2") && !newer("18", "18") && !newer("9", "18") && !newer("18-test2", "18"));
    for (auto bad : {"", "v", "vv1", "18beta", "18.", "18-", "12345", "-1", "1.2.3", "../18"}) CHECK(!parseVersion(bad));
    for (auto v : {"19", "19.2", "", "19/../x", "https://evil.example/", "19-test"}) CHECK(updatePageUrl(v).rfind("https://github.com/agoeater/P4U2-Improvement-Mod/releases", 0) == 0);  // 返事に何が書いてあっても、開くのはここだけ
    CHECK(updatePageUrl("19") == std::string(kUpdatePage) + "/tag/v19" && updatePageUrl("19/../x") == kUpdatePage);
}
TEST(update_pick_release) {
    bool ok = false;
    auto pick = [&](const std::string& j, const char* now = "18") { return pickUpdate(j, now, &ok); };
    auto r = pick("[" + releaseJson("v18") + "," + releaseJson("v20") + "," + releaseJson("v19") + "]");
    CHECK(ok && r && r->version == "20");
    CHECK(!pick("[" + releaseJson("v18") + "," + releaseJson("v17") + "]") && ok);
    CHECK(!pick("[]") && ok);
    CHECK(pick("[" + releaseJson("v18") + "]", "18-test3") && ok);                          // 試しの版からは、同じ番号の正式な版へ
    CHECK(!pick("[" + releaseJson("v19-test") + "," + releaseJson("latest") + "]") && ok);
    std::string draft = releaseJson("v19");
    draft.replace(draft.find("\"draft\":false"), 13, "\"draft\":true");
    CHECK(!pick("[" + draft + "]") && ok);
    // こわれた返事
    const std::string good = "[" + releaseJson("v19") + "]";
    for (size_t n = 0; n < good.size(); n += 3) { CHECK(!pick(good.substr(0, n)) && !ok); }
    CHECK(!pick("{\"message\":\"API rate limit exceeded\"}") && !ok);
    CHECK(!pick(std::string(100000, '[')) && !ok);
    CHECK(!pick(good + "x") && !ok);
}
struct MenuGame : ColorGame {  // オフラインのメインメニュー
    MenuGame() {
        const std::string sc = "[scene]\n";
        ini.insert(ini.find(sc) + sc.size(), "net = $main+0x130000\nvs_ctr = $main+0x50000\ntasks = $main+0x58000\nload_task_vtable = 0x599250\nquick_scenes = 25\n");
        m.set<int32_t>(MAIN + 0x1000, 0);
        m.set<int32_t>(MATCH, 0); m.set<int32_t>(MATCH + 0x2D4, 0);
        m.set<int32_t>(INFO + 0x90, 13); m.set<int32_t>(INFO + 0x94, 25); m.set<int32_t>(INFO + 0x98, 0xFFFF);
        m.set<int32_t>(INFO + 0xBD0, 0); m.set<int32_t>(INFO + 0xBD4, 0);
    }
};
TEST(rank_entry_in_the_tools) {
    MenuGame g;
    const std::string on = "[online]\n";
    CHECK(g.ini.find(on) != std::string::npos);
    g.ini.insert(g.ini.find(on) + on.size(), "rank_state = $main+0x150000\n");
    g.m.set<int32_t>(g.MAIN + 0x150000, 0);
    for (int i = 0; i < 0x320; i += 4) g.m.set<int32_t>(g.MATCH + i, 0);
    for (int i = 0; i < 6; ++i) g.m.set<int32_t>(g.MATCH + 0xFC + 4 * i, std::array<int, 6>{2, 4, 7, 9, 12, 17}[i]);
    auto c = makeController(g, nullptr);
    double t = 0;
    auto run = [&](double s) { for (const double e = t + s; t < e; t += 1.0 / 60) c.tick(g.m, t, 1920, 1080, &g.m); };
    auto inis = [&] { std::string s; for (auto& i : c.takeToolIni()) if (i.section == "online") s += i.key + "=" + i.value + ";"; return s; };
    run(1); inis();
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    auto row = [&](const char* label) {
        for (int i = 0; i < 60; ++i) {
            for (auto& r : c.toolsWindow().rows) if (r.selected && r.label == label) return true;
            c.onToolKey(MenuKey::Down, g.m, &g.m);
        }
        return false;
    };
    CHECK(row("ランクマにエントリー"));
    c.onToolKey(MenuKey::Right, g.m, &g.m); CHECK(inis() == "rank_entry=true;auto_login=true;");   // ログインも要るので、一緒に入れる
    CHECK(row("自動ログイン")); c.onToolKey(MenuKey::Right, g.m, &g.m); CHECK(inis() == "auto_login=false;rank_entry=false;");
    CHECK(row("ランクマにエントリー"));
    c.onToolKey(MenuKey::Enter, g.m, &g.m);
    CHECK(!c.toolsOpen() && c.rankEntry().open() && c.anyMenuOpen());
    c.onRankKey(MenuKey::Right); CHECK(inis() == "rank_pick=1, 0, 0, 0, -1, 7, 0, 0, 1, 0, 0, 0;");
    c.switchMenu(g.m); CHECK(c.toolsOpen() && !c.rankEntry().open());
    CHECK(row("ランクマにエントリー")); c.onToolKey(MenuKey::Left, g.m, &g.m); c.onToolAction(Action::ToggleTools, g.m, &g.m); CHECK(!c.anyMenuOpen());
    // 自動ログイン → 画面 → エントリー
    run(1); CHECK(c.autoLogin().take()); run(0.5); CHECK(!c.rankEntry().open());
    g.m.set<int32_t>(g.MATCH, 1); g.m.set<int32_t>(g.MATCH + 4, 1); run(1);
    CHECK(c.rankEntry().open() && !c.rankEntry().take());
    const int before = g.m.writes;
    run(5); CHECK(!c.anyMenuOpen() && c.rankEntry().take() == RankEntry::kOpenMenu && g.m.writes == before + 1);
    c.onToolAction(Action::ToggleTools, g.m, &g.m); run(0.1); CHECK(c.rankEntry().end() == RankEntry::End::Stopped);   // 途中でメニューを開いたらやめる
    c.onToolAction(Action::ToggleTools, g.m, &g.m); run(0.1);
    // ランクマッチのメニューでは、HOME でこの画面が開く。モードがオンラインのままでも閉じない
    g.m.set<int32_t>(g.MATCH, 4); g.m.set<int32_t>(g.MATCH + 4, 0x1C); g.m.set<int32_t>(g.MATCH + 0xDC, 7); g.m.set<int32_t>(g.MATCH + 0x1C, 1); run(0.1);
    CHECK(c.rankEntry().atRankMenu() && !c.quickReady());
    c.toggleCharMenu(g.m); run(0.5); CHECK(c.rankEntry().open() && !c.scene().menuOpen());
    c.toggleCharMenu(g.m); CHECK(!c.anyMenuOpen());
    c.switchMenu(g.m); CHECK(c.rankEntry().open()); c.toggleCharMenu(g.m);
    g.m.set<int32_t>(g.MATCH + 4, 0x25); run(0.1); CHECK(!c.rankEntry().atRankMenu()); c.toggleCharMenu(g.m); CHECK(!c.rankEntry().open());
}
TEST(update_prompt) {
    UpdateInfo info;
    info.version = "99";
    struct Run {
        MenuGame g;
        std::unique_ptr<Controller> c;
        double t = 0;
        explicit Run(const std::string& extra = "") {
            g.ini += extra;
            c = std::make_unique<Controller>(makeController(g, nullptr));
        }
        void run(int k) { for (int i = 0; i < k; ++i, t += 1.0 / 60) c->tick(g.m, t, 1920, 1080, &g.m); }
        void key(MenuKey k) { c->onUpdateKey(k); }
        std::string selected() { for (auto& r : c->updateWindow().rows) if (r.selected) return r.label; return ""; }
        void go(const char* label) { for (int i = 0; i < 10 && selected() != label; ++i) key(MenuKey::Down); CHECK(selected() == label); }
    };
    {
        Run x;
        x.run(200);
        CHECK(!x.c->updateOpen());
        x.c->setUpdate(UpdateStage::Found, info);
        x.run(1);
        CHECK(x.c->updateOpen() && x.c->anyMenuOpen() && x.selected() == "あとで");      // 連打しても「はい」にならない
        x.key(MenuKey::Enter);
        CHECK(x.c->updateOpen() && x.c->takeUpdateRequest() == UpdateRequest::None);
        x.run(60); x.key(MenuKey::Enter);
        CHECK(!x.c->updateOpen() && x.c->takeUpdateRequest() == UpdateRequest::None);
        x.run(200);
        CHECK(!x.c->updateOpen());                                                        // 1 回の起動で 1 度だけ
        // あとからツールで選べる
        x.c->onToolAction(Action::ToggleTools, x.g.m, &x.g.m);
        goRow(*x.c, x.g.m, "アップデート");
        x.c->onToolKey(MenuKey::Enter, x.g.m, &x.g.m);
        CHECK(x.c->updateOpen() && !x.c->toolsOpen());
        for (auto& r : x.c->updateWindow().rows) CHECK(r.label != "アップデートする");      // mod は入れ替えない
        x.go("公開ページをブラウザで開く"); x.key(MenuKey::Enter);
        CHECK(x.c->takeUpdateRequest() == UpdateRequest::Page && x.c->takeUpdateRequest() == UpdateRequest::None);
    }
    {
        Run x;                                       // この版は聞かない
        x.run(200); x.c->setUpdate(UpdateStage::Found, info); x.run(60);
        x.go("この版はもう聞かない"); x.key(MenuKey::Enter);
        const auto ini = x.c->takeToolIni();
        CHECK(!x.c->updateOpen() && !ini.empty() && ini.back().section == "update" && ini.back().key == "skip" && ini.back().value == "99");
        Run y("\n[update]\nskip = 99\n");
        y.run(200); y.c->setUpdate(UpdateStage::Found, info); y.run(100);
        CHECK(!y.c->updateOpen());
        info.version = "100"; y.c->setUpdate(UpdateStage::Found, info); y.run(100);
        CHECK(y.c->updateOpen());                    // 次の版では、また聞く
        info.version = "99";
    }
    {
        Run x("\n[update]\ncheck = false\n");       // オフなら聞かない
        x.run(200); x.c->setUpdate(UpdateStage::Found, info); x.run(100);
        CHECK(!x.c->updateOpen());
    }
    auto quiet = [&](auto&& change) {
        Run x;
        change(x.g.m); x.run(200);
        x.c->setUpdate(UpdateStage::Found, info); x.run(200);
        CHECK(!x.c->updateOpen());
    };
    quiet([](FakeMemory& m) { m.set<int32_t>(FakeGame::MATCH, 7); });                    // オンラインの部屋
    quiet([](FakeMemory& m) { m.set<int32_t>(FakeGame::MATCH + 0x2D4, 1); });            // 対戦中
    quiet([](FakeMemory& m) { m.set<int32_t>(FakeGame::MAIN + 0x1000, 5); m.set<int32_t>(ToolGame::INFO + 0x94, 12); });  // トレーニング
    {
        Run x;                                       // 聞いている間にメニューを離れたら、閉じる
        x.run(200); x.c->setUpdate(UpdateStage::Found, info); x.run(60);
        CHECK(x.c->updateOpen());
        x.g.m.set<int32_t>(ToolGame::INFO + 0x94, 7); x.run(1);
        CHECK(!x.c->updateOpen());
    }
    for (Lang l : {Lang::En, Lang::Zh, Lang::Ko, Lang::Pt, Lang::Es}) {  // どの段階でも、訳し残しが無く、必ず閉じられる
        LangScope s(l);
        Run x;
        x.run(5);
        for (auto st : {UpdateStage::Idle, UpdateStage::Checking, UpdateStage::Latest, UpdateStage::Found, UpdateStage::CheckFailed}) {
            x.c->onToolAction(Action::ToggleTools, x.g.m, &x.g.m);
            x.c->setUpdate(st, info); x.run(20);
            goRow(*x.c, x.g.m, tr("アップデート"));
            x.c->onToolKey(MenuKey::Enter, x.g.m, &x.g.m);
            CHECK(x.c->updateOpen());
            for (auto& line : uiText(x.c->updateWindow())) CHECK(!hasJa(line, l != Lang::Zh));
            x.run(20); x.key(MenuKey::Backspace);
            CHECK(!x.c->updateOpen());
        }
    }
}

// 画面を言語ごとに組み立てて、日本語が残らないこと
TEST(i18n_screens) {
    for (Lang l : {Lang::En, Lang::Ko, Lang::Pt, Lang::Es, Lang::Zh}) {
        LangScope s(l);
        ColorGame g;
        Controller c = makeController(g, nullptr);
        for (int i = 0; i < 30; ++i) c.tick(g.m, i / 60.0, 1920, 1080, &g.m);
        int rows = 0;
        auto check = [&](const UiWindow& w) {
            for (auto& t : uiText(w)) {
                ++rows;
                if (t.find("日本語") != std::string::npos) continue;
                const bool ok = !hasJa(t, l != Lang::Zh);
                if (!ok) std::printf("  %s: %s\n", langCode(l), t.c_str());
                CHECK(ok);
            }
        };
        check(c.panelWindow());
        c.onToolAction(Action::ToggleTools, g.m, &g.m); check(c.toolsWindow());
        for (int page = 0; page < 40; ++page) {  // 全部の行で決定してみる（最後の行は再起動なので押さない）
            const auto w = c.toolsWindow();
            check(w);
            c.onToolKey(MenuKey::Down, g.m, &g.m);
        }
        goRow(c, g.m, tr("判定")); c.onToolKey(MenuKey::Enter, g.m, &g.m);
        CHECK(c.toolsWindow().rows.size() > 10); check(c.toolsWindow());
        c.onToolKey(MenuKey::Enter, g.m, &g.m); check(c.toolsWindow()); c.onToolKey(MenuKey::Enter, g.m, &g.m);  // 全部オフのときも
        c.onToolKey(MenuKey::Backspace, g.m, &g.m);
        goRow(c, g.m, tr("カラー")); c.onToolKey(MenuKey::Enter, g.m, &g.m);
        for (int i = 0; i < 3; ++i) c.tick(g.m, 1 + i / 60.0, 1920, 1080, &g.m);
        check(c.toolsWindow());
        c.onToolKey(MenuKey::Backspace, g.m, &g.m); c.onToolKey(MenuKey::Backspace, g.m, &g.m);
        c.toggleCharMenu(g.m); check(c.scene().menuWindow());
        c.toggleCharMenu(g.m);
        c.switchMenu(g.m); c.switchMenu(g.m); check(c.menuWindow());
        CHECK(rows > 60);
    }
}

TEST(i18n_switch_in_tools) {
    ColorGame g;
    Controller c = makeController(g, nullptr);
    for (int i = 0; i < 20; ++i) c.tick(g.m, i / 60.0, 1920, 1080, &g.m);
    LangScope s(Lang::Ja);
    c.onToolAction(Action::ToggleTools, g.m, &g.m);
    goRow(c, g.m, "言語 / Language");
    c.takeToolIni();
    c.onToolKey(MenuKey::Right, g.m, &g.m);
    CHECK(lang() == Lang::En && c.toolsWindow().title == "Tools");
    auto ini = c.takeToolIni();
    CHECK(ini.size() == 1 && ini[0].section == "general" && ini[0].key == "language" && ini[0].value == "en");
    c.onToolKey(MenuKey::Left, g.m, &g.m); c.onToolKey(MenuKey::Left, g.m, &g.m);
    CHECK(lang() == Lang::Es);
}

// 戦績のファイルは、どの言語で書いたものでも読める
TEST(i18n_csv_any_language) {
    MatchRecord m;
    m.time = "2026-12-26 12:34:56";
    m.result = MatchRecord::Result::Win;
    m.me = 22; m.opp = 16;                          // 鳴上 悠（シャドウ）対 皆月 翔
    m.rank0 = {22, 2, 0}; m.rank1 = {23, 0, 0};
    m.color0 = {3, 51, 80}; m.color1 = {3, 52, 81};
    m.psr0 = 500; m.psr1 = 508; m.oppRank = 25; m.oppColor = 7; m.oppPsr = 480;
    for (int w = 0; w < kLangs; ++w) {
        LangScope s(static_cast<Lang>(w));
        const auto line = matchCsvLine(m);
        CHECK(splitList(line).size() == splitList(matchCsvHeader()).size());
        for (int r = 0; r < kLangs; ++r) {
            setLang(static_cast<Lang>(r));
            CHECK(!parseMatchCsv(matchCsvHeader()));
            auto back = parseMatchCsv(line);
            const bool ok = back && back->me == 22 && back->opp == 16 && back->rank0.rank == 22 && back->rank1.rank == 23 && back->oppRank == 25 && back->oppColor == 7 && back->result == m.result;
            if (!ok) std::printf("  %d → %d: %s\n", w, r, line.c_str());
            CHECK(ok);
        }
    }
}

// ---------------------------------------------------------------- 配布用の設定

TEST(default_settings) {
    const Ini def = defaultIni();
    std::vector<std::string> warn;
    const auto layout = GameLayout::fromIni(def, &warn);
    const auto s = Settings::fromIni(def, &warn);
    for (auto& w : warn) std::printf("  warn: %s\n", w.c_str());
    CHECK(warn.empty());
    CHECK(s.dummy.configured() && s.tools.enabled && s.replay.configured() && s.color.configured() && s.scene.configured() && s.online.configured() && layout.camera.configured() && layout.combo.configured());
    CHECK(s.gate.overlayAllowed.size() == 3);
    for (Lang l : {Lang::Ja, Lang::En, Lang::Zh, Lang::Ko, Lang::Pt, Lang::Es}) {  // ひな形は、どの言語でも初めの値と同じ中身
        LangScope scope(l);
        const std::string text = iniTemplate();
        const Ini own = Ini::parse(text);
        CHECK(text.find("$main") == std::string::npos);
        for (const char* k : {"panel", "hitboxes", "net", "tools", "pad_step"}) CHECK(own.has("keys", k) && own.get("keys", k) == def.get("keys", k));
        for (auto [a, b] : {std::pair{"general", "ui_accent"}, {"hitbox", "show_push"}, {"colors", "hit_edge"}, {"dummy", "player"}, {"online", "log"}, {"mode", "overlay_allowed"}, {"general", "language"}})
            CHECK(own.has(a, b) && own.get(a, b) == def.get(a, b));
        Ini all = def;
        all.overlay(own);
        std::vector<std::string> w2;
        Settings::fromIni(all, &w2); GameLayout::fromIni(all, &w2);
        CHECK(w2.empty());
    }
    {   // ひな形にある項目は、全部変えられる
        std::vector<std::string> no;
        const Ini own = Ini::parse(iniTemplate());
        CHECK(userSettings(own, &no).sections() == own.sections() && no.empty());
    }
    // 重ね方: 書いてある値だけが変わり、空の値は初めの値のまま
    Ini all = def;
    all.overlay(Ini::parse("[keys]\npanel = F12\nnet =\n[dummy]\nplayer = 1\n"));
    CHECK(all.get("keys", "panel") == "F12" && all.get("keys", "net") == "F4" && all.get("dummy", "player") == "1" && all.get("mode", "address") == def.get("mode", "address"));
    // 設定を何も書いていなくても、知らないモードでは判定を出さない・書き込まない
    Controller c(s, layout);
    FakeMemory m;
    for (int i = 0; i < 100; ++i) c.tick(m, i / 60.0, 1920, 1080, &m);
    CHECK(!c.perm().overlay && !c.perm().trainingWrites && !c.perm().replayWrites && c.rects().empty());
}

// p4u2im.ini から変えられるのは、ふつうの設定だけ。ゲームの中の場所や、オンラインの見分け方は変えられない
TEST(user_ini_cannot_change_internals) {
    const Ini def = defaultIni();
    // 初めの値のうち、使う人が変えてよいもののほかは、何を書いても変わらない
    std::set<std::pair<std::string, std::string>> user;
    for (Lang l : {Lang::Ja, Lang::En}) { LangScope scope(l); const Ini t = Ini::parse(iniTemplate()); for (auto& [s, kv] : t.sections()) for (auto& [k, v] : kv) user.insert({s, k}); }
    for (const char* k : {"enabled", "bgm_live"}) user.insert({"tools", k});
    for (const char* k : {"pixels_per_unit", "offset_x", "offset_y", "boxes_face_left", "box_y_down"}) user.insert({"hitbox", k});
    user.insert({"online", "flow_log"});
    Ini evil;
    int locked = 0;
    for (auto& [s, kv] : def.sections()) for (auto& [k, v] : kv) if (!user.count({s, k})) { evil.set(s, k, "0x1234"); ++locked; }
    CHECK(locked > 150);
    std::vector<std::string> no;
    CHECK(userSettings(evil, &no).sections().empty() && static_cast<int>(no.size()) == locked);
    // 大文字・空白・同じ見出しを何度も書いても同じ。初めの値に無い内部の項目や、知らない項目も使わない
    const Ini tricky = Ini::parse("[MODE]\n Address = $main+0x1\nONLINE_FLAG = $main+0x1\ntraining = 4\n[dummy]\nplay_state = $main+0x1\nPLAY_VALUE = 7\nplayer = 1\n[mode]\naddress = 0x7FF600001000\n"
                                  "[general]\nchain_d3d9 = C:\\x\\evil.dll\nany_version = true\n[scene]\nvs_skip_auto_modes = 4\n[nothing]\na = b\n[keys]\npanel = F12\n[hitbox]\npos_scale = 9\n");
    no.clear();
    Ini all = def;
    all.overlay(userSettings(tricky, &no));
    CHECK(all.get("dummy", "player") == "1" && all.get("keys", "panel") == "F12" && no.size() == 10);
    Ini want = def;
    want.set("dummy", "player", "1"); want.set("keys", "panel", "F12");
    CHECK(all.sections() == want.sections());
    // 使われる場所は、設定に何が書いてあっても初めのまま
    auto places = [](const Ini& i) {
        const auto s = Settings::fromIni(i, nullptr);
        const auto l = GameLayout::fromIni(i, nullptr);
        std::string t;
        for (auto* a : {&s.dummy.playState, &s.dummy.playSlot, &s.dummy.recordData, &s.tools.pauseFlag, &s.tools.stateManager, &s.tools.hudFlag, &s.tools.padSlots, &s.online.match, &s.online.session,
                        &s.scene.info, &s.scene.net, &s.scene.vsCtr, &s.scene.tasks, &s.replay.manager, &s.color.textures, &s.color.banks, &l.players.p1, &l.players.p2}) t += a->str() + ";";
        return t + std::to_string(s.dummy.playValue);
    };
    CHECK(places(all) == places(def) && places(all).find("invalid") == std::string::npos);
    // 前の形の、全部の項目が書いてある ini は、値が同じなら黙って読む
    no.clear();
    userSettings(def, &no);
    CHECK(no.empty());
    // オンラインの試合では、ini に何を書いても判定は出ない
    for (const char* text : {"[mode]\noverlay_allowed = online, training\n", "[mode]\noverlay_allowed = online\ntraining = 4\nonline = 99\nonline_flag = $main+0x1\n[online]\nmatch = $main+0x1\n"}) {
        Ini i = def;
        i.overlay(userSettings(Ini::parse(text)));
        const auto g = Settings::fromIni(i, nullptr).gate;
        CHECK(std::count(g.overlayAllowed.begin(), g.overlayAllowed.end(), ModeCategory::Online) == 0 && g.modes.classify(4) == ModeCategory::Online);
    }
    // ゲーム中の画面が書き込む項目は、次の起動でも読める
    std::string kept = "[dummy]\n";
    for (auto& [k, v] : DummyMenu::iniValues(DummyConfig{})) kept += k + " = 1\n";
    kept += "[scene]\nquick_last = 1\nstages_owned = 1\ncolors_owned = 1\n[update]\nskip = 1\n[online]\nbgm = 1\nbgm_file = 1\ntrain_values = 1\nrank_pick = 1\nauto_login = 1\nrank_entry = 1\ninput_delay = 1\nrematch = 1\ntrain_set = 1\njoin_notice = 1\nroom_mods = 1\ngraph = 1\nshare = 1\ncard_skip = 1\n"
            "[tools]\nbgm_owned = 1\ntraining_bgm_file = 1\npractice_delay = 1\nframe_stop = 1\n[hitbox]\nline = 1\nfill = 1\nshow_throw = 1\n[color]\nuse = 1\nonline = 1\n[graphics]\nvsync = 1\n[input]\nshow = 1\n[replay]\nside = 1\n[general]\nlanguage = 1\n[keys]\npad_step = 1\n";
    no.clear();
    userSettings(Ini::parse(kept), &no);
    CHECK(no.empty());
}

TEST(preview_make_rejects_garbage) {
    CHECK(!makePreview("", "") && !makePreview("FPAC", "FPAC") && !makePreview(std::string(0x1000, '\0'), std::string(0x1000, 'x')));
    std::string b("FPAC");
    auto u = [&](uint32_t v) { b.append(reinterpret_cast<const char*>(&v), 4); };
    u(0x40); u(0x50); u(1); u(0); u(16); u(0); u(0);
    b += std::string("CHSLDotbc.pac\0\0\0", 16); u(0); u(0xFFFFFFF0); u(0xFFFFFFF0); u(0);
    CHECK(!makePreview(b, b));
}

// 絵を作る: test_core --preview <chsldotv.pac> <charselectm_jpn.pac> <出力>
static int buildPreview(char** a) {
    std::string in[2];
    for (int i = 0; i < 2; ++i) {
        std::ifstream f(a[i], std::ios::binary);
        std::ostringstream ss;
        ss << f.rdbuf();
        in[i] = ss.str();
        in[i].resize(0x1400000);  // ゲームの読み込みと同じ、余りが 0 の置き場
    }
    const auto r = makePreview(in[0], in[1]);
    if (!r) { std::puts("作れません"); return 1; }
    std::ofstream(a[2], std::ios::binary) << *r;
    std::printf("%zu バイト\n", r->size());
    return 0;
}

// 設定ファイルの確認だけをする: test_core --ini <p4u2im.ini>（警告と、使える機能の一覧を出す）
static int checkIni(const char* path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { std::puts("開けません"); return 2; }
    std::stringstream ss;
    ss << f.rdbuf();
    Ini ini = defaultIni();
    std::vector<std::string> w, no;
    ini.overlay(userSettings(Ini::parse(ss.str()), &no));
    for (auto& x : no) std::printf("使わない項目: %s\n", x.c_str());
    const Settings s = Settings::fromIni(ini, &w);
    const GameLayout l = GameLayout::fromIni(ini, &w);
    for (auto& x : w) std::printf("警告: %s\n", x.c_str());
    std::printf("警告 %d 件 / ダミー %d 押し合い %d コンボ %d カメラ %d 入力 %d リプレイ %d カラー %d 場面 %d ツール %d 停止 %d 状態 %d パッド %d 側 %d HUD %d 曲 %d 無敵 %d/%d/%d オンライン %d/%d/%d\n",
                static_cast<int>(w.size()), s.dummy.configured(), l.push.configured(), l.combo.configured(), l.camera.configured(), s.input.configured(),
                s.replay.configured(), s.color.configured(), s.scene.configured(), s.tools.enabled, s.tools.pauseFlag.valid, s.tools.stateManager.valid,
                s.tools.padSlots.valid, s.tools.ownerSide.valid, s.tools.hudFlag.valid, s.tools.bgmLive,
                static_cast<int>(l.players.invuln.size()), static_cast<int>(l.players.invulnThrow.size()), static_cast<int>(l.players.invulnPoint.size()),
                s.online.configured(), s.online.ping.valid, s.online.pending.valid);
    return w.empty() ? 0 : 1;
}

// 前の形の設定（全部の項目を書いたもの）を、変えた項目だけの新しい形に直す: test_core --convert <前の p4u2im.ini> <新しい p4u2im.ini>
static int convertIni(const char* from, const char* to) {
    std::ifstream f(from, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    const Ini def = defaultIni(), old = userSettings(Ini::parse(ss.str()));
    std::string text = iniTemplate();
    for (auto& [s, kv] : old.sections())
        for (auto& [k, v] : kv) {
            if (v.empty() && !def.get(s, k).empty()) std::printf("空だった項目（初めの値になる）: [%s] %s = %s\n", s.c_str(), k.c_str(), def.get(s, k).c_str());
            if (v.empty() || v == def.get(s, k)) continue;
            std::printf("[%s] %s = %s（初めの値: %s）\n", s.c_str(), k.c_str(), v.c_str(), def.get(s, k).c_str());
            text = Ini::setValue(text, s, k, v);
        }
    Ini a = def, b = def;
    a.overlay(old);
    b.overlay(Ini::parse(text));
    if (a.sections() != b.sections()) { std::puts("中身が変わってしまうので、書きません"); return 1; }
    std::ofstream(to, std::ios::binary) << text;
    std::puts("実際に効く値は同じです");
    return 0;
}

int main(int argc, char** argv) {
    if (argc == 4 && std::string(argv[1]) == "--convert") return convertIni(argv[2], argv[3]);
    if (argc == 3 && std::string(argv[1]) == "--ini") return checkIni(argv[2]);
    if (argc == 5 && std::string(argv[1]) == "--preview") return buildPreview(argv + 2);
    for (auto& [name, fn] : registry()) {
        int before = g_fail;
        fn();
        std::printf("%s %s\n", g_fail == before ? "ok  " : "FAIL", name.c_str());
    }
    std::printf("\n%d checks passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
