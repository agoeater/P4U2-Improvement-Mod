#include "game_layout.hpp"
#include "i18n.hpp"

#include <set>
#include <map>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace p4im {

FieldSpec FieldSpec::parse(const std::string& raw) {
    FieldSpec f;
    std::string s = trim(raw);
    if (s.empty()) return f;
    size_t colon = s.find(':');
    if (colon == std::string::npos) return f;
    auto off = parseInt(s.substr(0, colon));
    if (!off) return f;
    std::string rest = trim(s.substr(colon + 1));
    struct { const char* tok; Op op; } ops[] = {{"==", Op::Eq}, {"!=", Op::Ne}, {"&", Op::Mask},
                                                {">", Op::Gt}, {"<", Op::Lt}};
    std::string typeStr = rest;
    for (auto& o : ops) {
        size_t p = rest.find(o.tok);
        if (p != std::string::npos) {
            auto v = parseInt(rest.substr(p + std::strlen(o.tok)));
            if (!v) return FieldSpec{};
            f.op = o.op;
            f.operand = *v;
            typeStr = rest.substr(0, p);
            break;
        }
    }
    auto t = parseValueType(typeStr);
    if (!t) return FieldSpec{};
    f.offset = *off;
    f.type = *t;
    f.valid = true;
    return f;
}

std::optional<double> FieldSpec::read(const IMemory& m, uint64_t base) const {
    if (!valid || base == 0) return std::nullopt;
    return readValue(m, base + static_cast<uint64_t>(offset), type);
}

std::optional<bool> FieldSpec::test(const IMemory& m, uint64_t base) const {
    auto v = read(m, base);
    if (!v) return std::nullopt;
    const int64_t i = static_cast<int64_t>(*v);
    switch (op) {
        case Op::Value: return *v != 0;
        case Op::Mask: return (i & operand) != 0;
        case Op::Eq: return i == operand;
        case Op::Ne: return i != operand;
        case Op::Gt: return i > operand;
        case Op::Lt: return i < operand;
    }
    return std::nullopt;
}

std::optional<double> GlobalValue::read(const IMemory& m) const {
    if (!addr.valid) return std::nullopt;
    auto a = resolve(addr, m);
    if (!a) return std::nullopt;
    return readValue(m, *a, type);
}

static GlobalValue globalFrom(const Ini& ini, const std::string& sec, const std::string& key,
                              std::vector<std::string>* warn) {
    GlobalValue g;
    std::string a = ini.get(sec, key);
    if (a.empty()) return g;
    g.addr = AddrExpr::parse(a);
    if (!g.addr.valid && warn) warn->push_back(trf("[{0}] {1} のアドレス式が読めません", sec, key) + ": " + a);
    std::string t = ini.get(sec, key + "_type", "i32");
    if (auto vt = parseValueType(t)) g.type = *vt;
    else if (warn) warn->push_back(trf("[{0}] {1} が読めません: {2}", sec, key + "_type", t));
    return g;
}

static FieldSpec fieldFrom(const Ini& ini, const std::string& sec, const std::string& key,
                           std::vector<std::string>* warn) {
    std::string s = ini.get(sec, key);
    if (s.empty()) return {};
    FieldSpec f = FieldSpec::parse(s);
    if (!f.valid && warn) warn->push_back(trf("[{0}] {1} が読めません（例: {2}）: {3}", sec, key, "0x1A0:i32", s));
    return f;
}

// カンマ区切りの条件（どれか 1 つでも成り立てばよい）
static std::vector<FieldSpec> fieldsFrom(const Ini& ini, const std::string& sec, const std::string& key,
                                         std::vector<std::string>* warn) {
    std::vector<FieldSpec> out;
    for (auto& s : splitList(ini.get(sec, key))) {
        if (trim(s).empty()) continue;
        FieldSpec f = FieldSpec::parse(s);
        if (f.valid) out.push_back(f);
        else if (warn) warn->push_back(trf("[{0}] {1} が読めません（例: {2}）: {3}", sec, key, "0x1A0:u32&0x10", s));
    }
    return out;
}

static bool anyOf(const std::vector<FieldSpec>& fs, const IMemory& m, uint64_t base) {
    for (auto& f : fs)
        if (auto v = f.test(m, base); v && *v) return true;
    return false;
}

static AddrExpr addrFrom(const Ini& ini, const std::string& sec, const std::string& key,
                         std::vector<std::string>* warn) {
    std::string s = ini.get(sec, key);
    if (s.empty()) return {};
    AddrExpr e = AddrExpr::parse(s);
    if (!e.valid && warn) warn->push_back(trf("[{0}] {1} のアドレス式が読めません", sec, key) + ": " + s);
    return e;
}

GameLayout GameLayout::fromIni(const Ini& ini, std::vector<std::string>* w) {
    GameLayout L;
    L.mode = globalFrom(ini, "mode", "address", w);
    L.onlineFlag = globalFrom(ini, "mode", "online_flag", w);
    L.frameCounter = globalFrom(ini, "training", "frame_counter", w);

    auto& P = L.players;
    P.p1 = addrFrom(ini, "players", "p1", w);
    P.p2 = addrFrom(ini, "players", "p2", w);
    P.posX = fieldFrom(ini, "players", "pos_x", w);
    P.posY = fieldFrom(ini, "players", "pos_y", w);
    P.facing = fieldFrom(ini, "players", "facing", w);
    P.facingRightValue = ini.getInt("players", "facing_right_value", 0);
    P.hp = fieldFrom(ini, "players", "hp", w);
    P.actionable = fieldFrom(ini, "players", "actionable", w);
    P.hitstun = fieldFrom(ini, "players", "hitstun", w);
    P.blockstun = fieldFrom(ini, "players", "blockstun", w);
    P.stateName = fieldFrom(ini, "players", "state_name", w);
    P.attackReady = fieldFrom(ini, "players", "attack_ready", w);
    P.invuln = fieldsFrom(ini, "players", "invuln", w);
    P.invulnThrow = fieldsFrom(ini, "players", "invuln_throw", w);
    P.invulnPoint = fieldsFrom(ini, "players", "invuln_point", w);
    P.armor = fieldFrom(ini, "players", "armor", w);
    P.guardType = fieldFrom(ini, "players", "guard_type", w);
    P.guardFlags = fieldFrom(ini, "players", "guard_flags", w);
    P.guardAttr = fieldFrom(ini, "players", "guard_attr", w);

    auto& U = L.push;
    {
        auto& O = L.object;
        const std::pair<FieldSpec*, const char*> keys[] = {
            {&O.isChar, "is_char"}, {&O.parent, "parent"}, {&O.parentCenter, "parent_center"}, {&O.holder, "holder"}, {&O.held, "held"},
            {&O.heldFollow, "held_follow"}, {&O.faceLink, "face_link"}, {&O.scaleLink, "scale_link"}, {&O.rotLink, "rot_link"},
            {&O.scaleX, "scale_x"}, {&O.scaleY, "scale_y"}, {&O.rot, "rot"}, {&O.boxLink, "box_link"}, {&O.centerStand, "center_stand"},
            {&O.centerCrouch, "center_crouch"}, {&O.centerLow, "center_low"}, {&O.centerAir, "center_air"}, {&O.centerNear, "center_near"},
            {&O.air, "air"}, {&O.crouch, "crouch"}, {&O.low, "low"}, {&O.hitState, "hit_state"}, {&O.hitOn, "hit_on"}, {&O.hitOff, "hit_off"},
            {&O.hits, "hits"}, {&O.hitsMax, "hits_max"}, {&O.hitList, "hit_list"}, {&O.hurtOff, "hurt_off"}, {&O.tall, "tall"}};
        O.configured = true;
        for (auto& k : keys) { *k.first = fieldFrom(ini, "object", k.second, w); O.configured = O.configured && k.first->valid; }
    }
    U.width = fieldFrom(ini, "push", "width", w);
    U.up = fieldFrom(ini, "push", "up", w);
    U.down = fieldFrom(ini, "push", "down", w);
    U.front = fieldFrom(ini, "push", "front", w);
    U.low = fieldFrom(ini, "push", "low", w);
    U.crouch = fieldFrom(ini, "push", "crouch", w);
    U.wide = fieldFrom(ini, "push", "wide", w);
    U.throwRange = fieldFrom(ini, "push", "throw_range", w);

    auto& C = L.combo;
    C.points = fieldFrom(ini, "combo", "points", w);
    C.rate = addrFrom(ini, "combo", "rate_table", w);
    C.stun = addrFrom(ini, "combo", "stun_table", w);
    C.charRate = fieldFrom(ini, "combo", "char_rate", w);
    C.awake = fieldFrom(ini, "combo", "awake", w);
    C.awakeRate = std::clamp(ini.getDouble("combo", "awake_rate", 0), 0.0, 200.0);
    C.shadow = addrFrom(ini, "combo", "shadow", w);
    C.shadowRate = std::clamp(ini.getDouble("combo", "shadow_rate", 0), 0.0, 200.0);
    C.entries = std::clamp(static_cast<int>(ini.getInt("combo", "entries", 39)), 1, 256);
    C.step = std::max(1, static_cast<int>(ini.getInt("combo", "step", 100)));

    auto& B = L.boxes;
    B.hurtPtr = fieldFrom(ini, "boxes", "hurt_ptr", w);
    B.hurtCount = fieldFrom(ini, "boxes", "hurt_count", w);
    B.hitPtr = fieldFrom(ini, "boxes", "hit_ptr", w);
    B.hitCount = fieldFrom(ini, "boxes", "hit_count", w);
    B.indirect = ini.getBool("boxes", "indirect", false);
    B.stride = ini.getInt("boxes", "stride", 0x14);
    B.x = fieldFrom(ini, "boxes", "x", w);
    B.y = fieldFrom(ini, "boxes", "y", w);
    B.w = fieldFrom(ini, "boxes", "w", w);
    B.h = fieldFrom(ini, "boxes", "h", w);
    B.shiftX = fieldFrom(ini, "boxes", "shift_x", w);
    B.shiftY = fieldFrom(ini, "boxes", "shift_y", w);
    B.maxBoxes = static_cast<int>(ini.getInt("boxes", "max_boxes", 64));
    if (B.maxBoxes < 1 || B.maxBoxes > 512) B.maxBoxes = 64;
    if (B.stride <= 0 || B.stride > 0x1000) {
        if (w) w->push_back(tr("[boxes] stride の値が不正です"));
        B.stride = 0x14;
    }
    B.configured = (B.hurtPtr.valid || B.hitPtr.valid) && B.x.valid && B.y.valid && B.w.valid && B.h.valid;

    L.entities.list = addrFrom(ini, "entities", "list", w);
    L.entities.count = static_cast<int>(ini.getInt("entities", "count", 0));
    if (L.entities.count < 0 || L.entities.count > 1024) L.entities.count = 0;
    L.entities.active = fieldFrom(ini, "entities", "active", w);
    L.entities.owner = fieldFrom(ini, "entities", "owner", w);
    L.entities.configured = L.entities.list.valid && L.entities.count > 0;

    L.camera.x = globalFrom(ini, "camera", "x", w);
    L.camera.y = globalFrom(ini, "camera", "y", w);
    L.camera.zoom = globalFrom(ini, "camera", "zoom", w);
    L.camera.zoomInverse = ini.getBool("camera", "zoom_inverse", false);
    return L;
}

static uint64_t readPtr(const IMemory& m, uint64_t addr) {
    if (m.pointerSize() == 8) { auto v = readAs<uint64_t>(m, addr); return v ? *v : 0; }
    auto v = readAs<uint32_t>(m, addr);
    return v ? *v : 0;
}

std::vector<Box> GameReader::readBoxList(const IMemory& mem, uint64_t base, const FieldSpec& ptr,
                                         const FieldSpec& count, BoxKind kind) const {
    std::vector<Box> out;
    if (!ptr.valid || !count.valid) return out;
    auto n = count.read(mem, base);
    if (!n || *n <= 0) return out;
    const int cnt = static_cast<int>(*n);
    auto shift = [&](const FieldSpec& f) { const auto v = f.valid ? f.read(mem, base) : std::nullopt; return v && std::fabs(*v) < 5000 ? *v : 0.0; };
    const double dx = shift(L_.boxes.shiftX), dy = shift(L_.boxes.shiftY);
    if (cnt > L_.boxes.maxBoxes) return out;  // 異常値（読む場所の間違い）なら描かない
    const uint64_t arr = readPtr(mem, base + static_cast<uint64_t>(ptr.offset));
    if (arr == 0) return out;
    const auto& B = L_.boxes;
    for (int i = 0; i < cnt; ++i) {
        uint64_t boxAddr;
        if (B.indirect) {
            boxAddr = readPtr(mem, arr + static_cast<uint64_t>(i) * mem.pointerSize());
            if (boxAddr == 0) continue;
        } else {
            boxAddr = arr + static_cast<uint64_t>(i) * static_cast<uint64_t>(B.stride);
        }
        auto x = B.x.read(mem, boxAddr), y = B.y.read(mem, boxAddr);
        auto w = B.w.read(mem, boxAddr), h = B.h.read(mem, boxAddr);
        if (!x || !y || !w || !h) continue;
        if (!std::isfinite(*x) || !std::isfinite(*y) || !std::isfinite(*w) || !std::isfinite(*h)) continue;
        out.push_back(Box{kind, *x + dx, *y + dy, *w, *h});
    }
    return out;
}

namespace {
constexpr int kMaxLinks = 8;  // たどる深さ（壊れた値で回り続けないため）
double num(const IMemory& m, const FieldSpec& f, uint64_t b) { auto v = f.read(m, b); return v && std::isfinite(*v) ? *v : 0; }
bool on(const IMemory& m, const FieldSpec& f, uint64_t b) { return f.test(m, b).value_or(false); }
uint64_t link(const IMemory& m, const FieldSpec& f, uint64_t b) { return readPtr(m, b + static_cast<uint64_t>(f.offset)); }
}

double GameReader::objectPos(const IMemory& mem, uint64_t base, bool vertical, int depth) const {
    const auto& O = L_.object;
    const double own = num(mem, vertical ? L_.players.posY : L_.players.posX, base);
    if (!O.configured || depth >= kMaxLinks) return own;
    if (const uint64_t p = link(mem, O.parent, base)) return own + objectPos(mem, p, vertical, depth + 1);
    if (const uint64_t p = link(mem, O.parentCenter, base)) {
        double v = own + objectPos(mem, p, vertical, depth + 1);
        if (!vertical) return v;
        if (!on(mem, O.isChar, p)) return num(mem, O.tall, p) < 0 ? v + 200000 : v;
        if (on(mem, O.air, p)) return v + (num(mem, O.centerAir, p) + num(mem, O.centerNear, p)) / 2;
        return v + num(mem, on(mem, O.crouch, p) ? O.centerCrouch : on(mem, O.low, p) ? O.centerLow : O.centerStand, p);
    }
    if (on(mem, O.held, base) && on(mem, O.heldFollow, base))
        if (const uint64_t p = link(mem, O.holder, base)) return own + objectPos(mem, p, vertical, depth + 1);
    return own;
}

void GameReader::placeObject(const IMemory& mem, uint64_t base, CharSnapshot& s) const {
    s.posX = objectPos(mem, base, false);
    s.posY = objectPos(mem, base, true);
    uint64_t from = base;
    if (L_.object.configured)
        for (int i = 0; i < kMaxLinks; ++i) { const uint64_t p = link(mem, L_.object.faceLink, from); if (!p) break; from = p; }
    if (auto f = L_.players.facing.read(mem, from)) s.facingRight = static_cast<int64_t>(*f) == L_.players.facingRightValue;
}

void GameReader::shapeBoxes(const IMemory& mem, uint64_t base, std::vector<Box>& boxes) const {
    const auto& O = L_.object;
    if (!O.configured || boxes.empty()) return;
    uint64_t root = base, r = base;
    for (int i = 0; i < kMaxLinks; ++i) { const uint64_t p = link(mem, O.scaleLink, root); if (!p) break; root = p; }
    const auto rx = O.scaleX.read(mem, root), ry = O.scaleY.read(mem, root);
    const double sx = rx ? *rx / 1000 : 1, sy = ry ? *ry / 1000 : 1;
    double deg = 0;
    for (int i = 0; i < kMaxLinks && r; ++i) { deg += num(mem, O.rot, r); r = link(mem, O.rotLink, r); }
    deg = std::fmod(deg / 1000, 360);
    if (deg < 0) deg += 360;
    for (auto& b : boxes) {
        b.x *= sx; b.w *= sx; b.y *= sy; b.h *= sy;
        if (b.w < 0) { b.x += b.w; b.w = -b.w; }
        if (b.h < 0) { b.y += b.h; b.h = -b.h; }
        if (deg == 0) continue;
        // ゲームは四角の中心だけを回し、四角は縦横のまま（横倒しに近い角度なら、縦と横を入れ替える）
        const double a = deg * 3.14159265358979323846 / 180, cx = b.x + b.w / 2, cy = -(b.y + b.h / 2);
        const double nx = cx * std::cos(a) - cy * std::sin(a), ny = cy * std::cos(a) + cx * std::sin(a);
        if ((deg >= 45 && deg < 135) || deg >= 225) std::swap(b.w, b.h);
        b.x = nx - b.w / 2;
        b.y = -ny - b.h / 2;
    }
}

GameReader::HitUse GameReader::hitUse(const IMemory& mem, uint64_t base, uint64_t foe) const {
    const auto& O = L_.object;
    if (!O.configured) return HitUse::On;
    const auto st = O.hitState.test(mem, base), ok = O.hitOn.test(mem, base), off = O.hitOff.test(mem, base);
    const auto n = O.hits.read(mem, base), max = O.hitsMax.read(mem, base);
    if (!st || !ok || !off || !n || !max) return HitUse::On;  // 読めないときは、出すほうにする
    if (!*st || !*ok || *off || *max <= 0) return HitUse::Off;
    for (int i = 0; foe && i < *n && i < 32; ++i)
        if (readPtr(mem, base + static_cast<uint64_t>(O.hitList.offset) + 8ull * static_cast<uint64_t>(i)) == foe) return HitUse::Spent;
    return *n < *max ? HitUse::On : HitUse::Spent;
}

bool GameReader::canBeHit(const IMemory& mem, uint64_t base) const {
    const auto& O = L_.object;
    return !O.configured || !on(mem, O.hurtOff, base);
}

// 押し合い判定と、当たる距離が決まっている技（投げ）の届く範囲を足す
void GameReader::addPushBoxes(const IMemory& mem, PlayerState& ps) const {
    const auto& U = L_.push;
    if (!U.configured()) return;
    auto num = [&](const FieldSpec& f) { auto v = f.read(mem, ps.base); return v && std::isfinite(*v) ? *v : 0.0; };
    auto on = [&](const FieldSpec& f) { auto v = f.test(mem, ps.base); return v && *v; };
    double w = num(U.width), up = num(U.up), down = num(U.down), front = num(U.front);
    if (!(w > 0) || w > 5000 || up < 0 || up > 5000 || std::fabs(down) > 5000 || std::fabs(front) > 5000) return;  // 読む場所の間違い
    if (on(U.low)) up *= 0.25;
    else if (on(U.crouch)) up *= 0.8;
    else if (on(U.wide)) { w *= 2; front *= 2; }
    const Box push{BoxKind::Push, -w / 2, -down, w + front, up + down, true};
    if (!ps.frame.hitboxActive || !U.throwRange.valid) { ps.snap.boxes.push_back(push); return; }
    if (auto r = U.throwRange.read(mem, ps.base); r && *r >= 0 && *r < 5e6) {
        const double reach = *r / 1000.0;
        ps.snap.boxes.push_back(Box{BoxKind::Throw, push.x - reach, push.y, push.w + reach * 2, push.h, true});
    }
    ps.snap.boxes.push_back(push);
}

std::optional<ComboInfo> GameReader::readCombo(const IMemory& mem, uint64_t base) const {
    const auto& C = L_.combo;
    if (!C.configured()) return std::nullopt;
    auto pts = C.points.read(mem, base);
    auto table = resolve(C.rate, mem);
    if (!pts || !table) return std::nullopt;
    ComboInfo i;
    i.points = static_cast<int>(*pts);
    const uint64_t at = static_cast<uint64_t>(std::clamp(i.points / C.step, 0, C.entries - 1)) * 4;
    auto rate = readAs<int32_t>(mem, *table + at);
    if (!rate || *rate < 0 || *rate > 1000) return std::nullopt;
    i.rate = *rate;
    if (auto st = resolve(C.stun, mem))
        if (auto v = readAs<int32_t>(mem, *st + at); v && *v >= 0) i.stun = *v;
    return i;
}

// 無敵の種類。キャラ本人にも、ペルソナなどのオブジェクトにも使う（投げ無敵の残り時間は本人だけなので、ここには入れない）
uint8_t GameReader::readInv(const IMemory& mem, uint64_t base) const {
    const auto& P = L_.players;
    if (anyOf(P.invuln, mem, base)) return kInvAll;
    if (P.armor.valid && P.armor.test(mem, base).value_or(false)) return kInvPoint;
    if (!anyOf(P.invulnPoint, mem, base)) return 0;
    const auto type = P.guardType.read(mem, base), flags = P.guardFlags.read(mem, base), attr = P.guardAttr.read(mem, base);
    if (!type || !flags || !attr || *type != 0) return kInvPoint;  // 0 = すり抜ける、1 = 受け止める
    switch (static_cast<int>(*attr)) {
        case 0: break;
        case 1: return kInvHead;
        case 2: return kInvFoot;
        case 3: return kInvChest;
        default: return kInvPoint;
    }
    constexpr uint32_t kThrow = 0x40, kStrike = 0x80, kShot = 0x100;  // 効く相手
    constexpr uint32_t kNotOnlyThrow = 0x100000;                      // 外れていれば、投げだけに無敵（足立の D メギドラなど）
    const auto f = static_cast<uint32_t>(*flags);
    if (!(f & kNotOnlyThrow)) return kInvThrow;
    if (f & kStrike) return static_cast<uint8_t>(kInvAll | (f & kThrow ? 0 : kInvNotThrow));
    if (f & kShot) return kInvShot;
    return f & kThrow ? kInvThrow : 0;
}

PlayerState GameReader::readPlayer(const IMemory& mem, const AddrExpr& where, bool readBoxes) const {
    PlayerState ps;
    if (!where.valid) return ps;
    auto base = resolve(where, mem);
    if (!base || *base == 0) return ps;
    const auto& P = L_.players;
    auto x = P.posX.read(mem, *base), y = P.posY.read(mem, *base);
    if (!x || !y) return ps;
    ps.base = *base;
    ps.valid = true;
    ps.snap.valid = true;
    ps.snap.posX = *x;
    ps.snap.posY = *y;
    placeObject(mem, *base, ps.snap);
    if (auto hp = P.hp.read(mem, *base)) ps.frame.hp = ps.hp = static_cast<int64_t>(*hp);
    if (auto a = P.actionable.test(mem, *base)) { ps.frame.actionable = *a; ps.frameFlagsKnown = true; }
    if (auto h = P.hitstun.test(mem, *base)) ps.frame.hitstun = *h;
    if (auto b = P.blockstun.test(mem, *base)) ps.frame.blockstun = *b;
    if (P.stateName.valid) {
        static constexpr char kCommon[] = "CmnAct";
        char name[sizeof kCommon - 1];
        ps.frame.common = mem.read(*base + static_cast<uint64_t>(P.stateName.offset), name, sizeof name) && std::memcmp(name, kCommon, sizeof name) == 0;
    }
    if (P.stateName.valid && P.attackReady.valid) {
        static constexpr char kDash[] = "CmnActFDash";  // CmnActFDashStop も
        char name[sizeof kDash - 1];
        ps.frame.dashing = mem.read(*base + static_cast<uint64_t>(P.stateName.offset), name, sizeof name) && std::memcmp(name, kDash, sizeof name) == 0;
        ps.frame.dashReady = ps.frame.dashing && P.attackReady.test(mem, *base).value_or(false);
    }
    ps.snap.inv = ps.frame.invulnerable = readInv(mem, *base) | (anyOf(P.invulnThrow, mem, *base) ? kInvThrow : 0);
    ps.combo = readCombo(mem, *base);
    if (auto r = L_.combo.charRate.read(mem, *base); r && *r >= 1 && *r <= 200) ps.comboRate = static_cast<int>(*r);
    ps.awake = L_.combo.awake.test(mem, *base).value_or(false);
    if (readBoxes && L_.boxes.configured) {
        auto hurt = readBoxList(mem, *base, L_.boxes.hurtPtr, L_.boxes.hurtCount, BoxKind::Hurt);
        auto hit = readBoxList(mem, *base, L_.boxes.hitPtr, L_.boxes.hitCount, BoxKind::Hit);
        const auto use = hitUse(mem, *base, resolve(&where == &P.p1 ? P.p2 : P.p1, mem).value_or(0));
        if (use == HitUse::Off) hit.clear();
        for (auto& b : hit) b.spent = use == HitUse::Spent;
        shapeBoxes(mem, *base, hurt);
        shapeBoxes(mem, *base, hit);
        ps.frame.hitboxActive = ps.frame.bodyActive = !hit.empty();
        ps.snap.boxes = std::move(hurt);
        ps.snap.boxes.insert(ps.snap.boxes.end(), hit.begin(), hit.end());
        addPushBoxes(mem, ps);
    }
    return ps;
}

GameFrame GameReader::read(const IMemory& mem, bool readBoxes) const {
    GameFrame f;
    if (auto v = L_.mode.read(mem)) f.modeRaw = static_cast<int64_t>(*v);
    f.onlineFlagConfigured = L_.onlineFlag.configured();
    if (auto v = L_.onlineFlag.read(mem)) f.onlineFlag = static_cast<int64_t>(*v);
    if (auto v = L_.frameCounter.read(mem)) f.frameCounter = static_cast<int64_t>(*v);

    f.players[0] = readPlayer(mem, L_.players.p1, readBoxes);
    f.players[1] = readPlayer(mem, L_.players.p2, readBoxes);
    if (const auto a = resolve(L_.combo.shadow, mem))
        for (int p : {0, 1}) f.players[p].shadow = (readAs<int32_t>(mem, *a + static_cast<uint64_t>(p * L_.combo.shadowStride)).value_or(0) & L_.combo.shadowMask) != 0;

    if (readBoxes && L_.entities.configured && L_.boxes.configured) {
        if (auto list = resolve(L_.entities.list, mem)) {
            // 判定を貸しているオブジェクト（自分では当たらなくても、借りているほうの判定として効く）
            std::map<uint64_t, HitUse> lentHit;
            std::set<uint64_t> lentHurt;
            auto foeOf = [&](uint64_t e) -> uint64_t {
                const uint64_t own = e == f.players[0].base || e == f.players[1].base ? e : L_.entities.owner.valid ? link(mem, L_.entities.owner, e) : 0;
                return own == 0 ? 0 : own == f.players[0].base ? f.players[1].base : own == f.players[1].base ? f.players[0].base : 0;
            };
            auto lend = [&](uint64_t e) {
                if (!L_.object.configured || e == 0) return;
                const auto use = hitUse(mem, e, foeOf(e));
                const bool hurt = canBeHit(mem, e);
                uint64_t p = e;
                for (int k = 0; k < kMaxLinks && (p = link(mem, L_.object.boxLink, p)) != 0; ++k) {
                    auto& v = lentHit.emplace(p, HitUse::Off).first->second;
                    if (use == HitUse::On || v == HitUse::Off) v = use;
                    if (hurt) lentHurt.insert(p);
                }
            };
            lend(f.players[0].base);
            lend(f.players[1].base);
            for (int i = 0; L_.object.configured && i < L_.entities.count; ++i) {
                const uint64_t e = readPtr(mem, *list + static_cast<uint64_t>(i) * mem.pointerSize());
                if (e && (!L_.entities.active.valid || L_.entities.active.test(mem, e).value_or(false))) lend(e);
            }
            for (int i = 0; i < L_.entities.count; ++i) {
                uint64_t e = readPtr(mem, *list + static_cast<uint64_t>(i) * mem.pointerSize());
                if (e == 0 || e == f.players[0].base || e == f.players[1].base) continue;
                if (L_.entities.active.valid) {
                    auto on = L_.entities.active.test(mem, e);
                    if (!on || !*on) continue;  // 使われていない（終わった）オブジェクトは古い判定が残っているので読まない
                }
                auto x = L_.players.posX.read(mem, e), y = L_.players.posY.read(mem, e);
                if (!x || !y) continue;
                CharSnapshot s;
                s.valid = true;
                placeObject(mem, e, s);
                auto hurt = readBoxList(mem, e, L_.boxes.hurtPtr, L_.boxes.hurtCount, BoxKind::Hurt);
                auto hit = readBoxList(mem, e, L_.boxes.hitPtr, L_.boxes.hitCount, BoxKind::Hit);
                auto use = hitUse(mem, e, foeOf(e));
                if (const auto l = lentHit.find(e); l != lentHit.end() && use != HitUse::On && l->second != HitUse::Off) use = l->second;
                if (use == HitUse::Off) hit.clear();
                for (auto& b : hit) b.spent = use == HitUse::Spent;
                // 当たらない喰らい判定: 攻撃中（出てくる途中のペルソナなど）は無敵の色で出し、引っ込んだあとに残っているものは出さない
                if (!canBeHit(mem, e) && !lentHurt.count(e)) {
                    if (on(mem, L_.object.hitState, e)) s.inv = kInvAll;
                    else hurt.clear();
                } else if (!hurt.empty()) {
                    s.inv = readInv(mem, e);
                }
                shapeBoxes(mem, e, hurt);
                shapeBoxes(mem, e, hit);
                if (L_.entities.owner.valid) {
                    uint64_t own = readPtr(mem, e + static_cast<uint64_t>(L_.entities.owner.offset));
                    for (int p = 0; p < 2; ++p) {
                        if (own == 0 || own != f.players[p].base) continue;
                        s.owner = p;
                        if (!hit.empty()) f.players[p].frame.hitboxActive = true;
                    }
                }
                s.boxes = std::move(hurt);
                s.boxes.insert(s.boxes.end(), hit.begin(), hit.end());
                if (!s.boxes.empty()) f.entities.push_back(std::move(s));
            }
        }
    }

    if (L_.camera.configured()) {
        auto cx = L_.camera.x.read(mem), cz = L_.camera.zoom.read(mem);
        auto cy = L_.camera.y.read(mem);
        if (cx && cz && *cz > 0 && std::isfinite(*cz))
            f.camera = Camera{*cx, cy ? *cy : 0.0, L_.camera.zoomInverse ? 1.0 / *cz : *cz};
    }
    return f;
}

bool IMemoryWriter::writeBulk(uint64_t addr, const void* data, size_t n) {
    auto* p = static_cast<const uint8_t*>(data);
    for (size_t off = 0; off < n; off += 64) {
        const size_t k = n - off < 64 ? n - off : 64;
        if (!write(addr + off, p + off, k)) return false;
    }
    return true;
}

}  // namespace p4im
