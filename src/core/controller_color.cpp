// カラー編集の画面と、ゲームの色の表への反映。自分の画面の色だけが変わる。
#include <algorithm>
#include <cstdio>

#include "controller.hpp"
#include "i18n.hpp"
#include "state_save.hpp"

namespace p4im {

namespace {
constexpr uint64_t kBankStride = 0xBCC0, kBankCount = 0x18, kBankList = 0x824;
constexpr uint64_t kListItems = 8, kListCount = 0x14;
constexpr uint64_t kPalDirty = 0x14, kPalBase = 0x48, kPalWork = 0x848, kPalCount = 0x1048, kPalBits = 0x104C;
constexpr uint64_t kInfoStride = 0x28, kInfoChara = 0x454, kInfoColor = 0x460, kInfoPersona = 0x464;
const char* const kTargets[4] = {N_("1P キャラ"), N_("1P ペルソナ"), N_("2P キャラ"), N_("2P ペルソナ")};
constexpr uint32_t kFlashColor = 0xFFFF40FF;
constexpr int kCharaKoromaru = 18;                      // カットインに、もう 1 枚（コロマルの色）を使うキャラ
constexpr int kOverlaid = 28;                            // ゲームが別の色を重ねる数の上限（メガネ 20 色とシャドウタイプ 8 色）
constexpr int kFlash = 48;  // 選んだ部分を光らせるフレーム数
}  // namespace

std::optional<Controller::ColorPlace> Controller::colorPlace(const IMemory& mem, int target) const {
    const int side = target < 4 ? target / 2 : (target - 4) / 6, slot = target < 4 ? target % 2 : 2 + (target - 4) % 6;
    const bool persona = slot == 1;
    auto info = resolve(s_.scene.info, mem), banks = resolve(s_.color.banks, mem), tex = resolve(s_.color.textures, mem);
    if (!info || !banks || !tex) return std::nullopt;
    const uint64_t in = *info + kInfoStride * static_cast<uint64_t>(side), bank = *banks + kBankStride * static_cast<uint64_t>(side);
    auto i32 = [&](uint64_t a) { return readAs<int32_t>(mem, a).value_or(-1); };
    auto ptr = [&](uint64_t a) { return readAs<uint64_t>(mem, a).value_or(0); };
    const int ch = i32(in + kInfoChara), color = i32(in + (persona ? kInfoPersona : kInfoColor));
    const int idx = color * kPaletteSlots + slot, list = i32(bank + kBankList);
    if (ch < 0 || ch >= kCharaCount || color < 0 || (persona && !charaHasPersona(ch)) || idx >= i32(bank + kBankCount) || list < 0 || list >= i32(*tex + 0xC)) return std::nullopt;
    const uint64_t arr = ptr(*tex), obj = arr ? ptr(arr + 8 * static_cast<uint64_t>(list)) : 0;
    if (!obj || idx >= i32(obj + kListCount)) return std::nullopt;
    const uint64_t items = ptr(obj + kListItems), pal = items ? ptr(items + 8 * static_cast<uint64_t>(idx)) : 0;
    if (!pal || i32(pal + kPalCount) != 256 || i32(pal + kPalBits) != 32) return std::nullopt;
    const std::string file = ColorBook::key(ch, color, persona);
    const std::string key = slot < 2 ? file : file + "." + std::to_string(slot);
    return ColorPlace{pal, key, file, ch, slot, color, std::to_string(side + 1) + "P " + key};
}

const PaletteColors* Controller::fileColors(const std::string& fileKey, int chara, int slot) const {
    const auto* f = s_.color.use ? palettes_.find(book_.file(fileKey)) : nullptr;
    return f && f->file.chara == chara && f->file.pal[static_cast<size_t>(slot)] ? &*f->file.pal[static_cast<size_t>(slot)] : nullptr;
}

std::string Controller::editKey(const ColorSeen& t) const { return fileColors(t.fileKey, t.chara, t.slot) ? t.key + "@file" : t.key; }

void Controller::writePalette(IMemoryWriter& w, uint64_t pal, uint64_t at, const PaletteColors& from, const PaletteColors& to) {
    for (size_t i = 0; i < 256;) {  // 変わったところだけを書く（ゲームが上書きしているメガネの色などを壊さない）
        if (from[i] == to[i]) { ++i; continue; }
        size_t e = i;
        while (e < 256 && from[e] != to[e]) ++e;
        w.writeBulk(pal + at + i * 4, &to[i], (e - i) * 4);  // write は 64 バイト（16 色）まで
        i = e;
    }
    const int32_t dirty = 1;
    w.write(pal + kPalDirty, &dirty, 4);
}

// オンラインの対戦では、試合の結果に関わる範囲に絶対に書かない。範囲の一覧はゲームのロールバックの管理データにある。
// 一覧が読めないときは「中にある」とみなす
bool Controller::outsideSync(const IMemory& mem, uint64_t pal) {
    if (auto it = syncChecked_.find(pal); it != syncChecked_.end()) return it->second;
    auto m = resolve(s_.tools.stateManager, mem);
    const auto regions = m ? readStateRegions(mem, *m) : std::vector<StateRegion>{};
    if (regions.empty()) return false;
    bool out = true;
    for (auto& r : regions) out = out && (pal + kPalBits + 4 <= r.ptr || pal >= r.ptr + r.size);
    return syncChecked_[pal] = out;
}

void Controller::tickColors(const IMemory& mem, IMemoryWriter* writer) {
    if (!s_.tools.enabled || !s_.color.configured() || !writer || !colorsAllowed()) {
        for (auto& t : colorSeen_) t = {};
        syncChecked_.clear();
        return;
    }
    if (colorFlash_ > 0) --colorFlash_;
    if (!colorPage_ && colorFlash_ == 0 && ++colorTick_ % 10 != 0) return;
    peerShown_ = peerBlocked_ = 0;
    for (int i = 0; i < kColorTargets; ++i) {
        ColorSeen& t = colorSeen_[i];
        auto place = colorPlace(mem, i);
        const ShareLook* peer = place ? peerLook(*place, i < 4 ? i / 2 : (i - 4) / 6) : nullptr;
        if (place && !perm_.cosmetic && !outsideSync(mem, place->pal)) {
            peerBlocked_ += peer && peer->pal[static_cast<size_t>(place->slot)];
            place.reset();
            peer = nullptr;
        }
        const auto* file = place && !peer ? fileColors(place->fileKey, place->chara, place->slot) : nullptr;
        PaletteColors base, work;
        if (!place || (i >= 4 && !file && !peer && !colorOrig_.count(place->orig)) || !mem.read(place->pal + kPalBase, base.data(), sizeof base) ||
            !mem.read(place->pal + kPalWork, work.data(), sizeof work)) { t = {}; continue; }
        ColorOrig& o = colorOrig_[place->orig];
        const bool same = t.pal == place->pal && t.key == place->key;
        // 前に自分が書いた色なら、元の色は覚えている。違えば、ゲームが読み直した元の色
        if (!o.known || (base != o.orig && base != o.written)) { o.orig = o.written = base; o.known = true; }
        if (!same) { t = {}; t.pal = place->pal; t.key = place->key; t.fileKey = place->fileKey; t.orig = place->orig; t.chara = place->chara; t.slot = place->slot; t.shown = o.written; }
        static const ColorEdit none;
        const ColorEdit& e = s_.color.use && i < 4 && !peer ? book_.get(editKey(t)) : none;
        const auto* theirs = peer && peer->pal[static_cast<size_t>(t.slot)] ? &*peer->pal[static_cast<size_t>(t.slot)] : nullptr;
        PaletteColors want = theirs ? *theirs : file ? *file : o.orig;
        want[0] = o.orig[0];  // 0 番は透明
        if (theirs)  // 相手から届いた色は、透け具合だけ元のまま（キャラを見えなくする使い方をさせない）
            for (size_t k = 0; k < want.size(); ++k) want[k] = (want[k] & 0x00FFFFFF) | (o.orig[k] & 0xFF000000);
        want = e.apply(want);
        if (base != want) writePalette(*writer, t.pal, kPalBase, base, want);
        else if (theirs) ++peerShown_;  // 前に書いた色が、そのまま残っている
        // 画面に出ているほう。選んでいる部分は、しばらく光らせて場所が分かるようにする
        PaletteColors show = want;
        if (colorPage_ && i == colorTarget_ && colorFlash_ > 0 && colorFlash_ / 6 % 2 == 1) {
            const ColorPart p = colorPart();
            for (int k = p.first; k < p.first + p.count && p.count; ++k) show[static_cast<size_t>(k)] = kFlashColor;
        }
        const PaletteColors mineShown = show;
        // ゲームが別の色にしている所（選んだメガネの色、シャドウタイプの目など）は、名指しで変えていないかぎりそのままにする
        for (size_t k = 0; k < show.size(); ++k) {
            const bool mine = work[k] == t.shown[k] || work[k] == o.orig[k] || work[k] == o.written[k] || work[k] == kFlashColor;
            if (!mine && !e.touches(static_cast<int>(k)) && show[k] != kFlashColor) show[k] = work[k];
        }
        if (show != work) writePalette(*writer, t.pal, kPalWork, work, show);
        t.shown = mineShown;
        o.written = want;
    }
}

void Controller::releaseColors(const IMemory& mem, IMemoryWriter* writer) {
    if (!writer || !colorsAllowed()) return;
    for (int i = 0; i < kColorTargets; ++i) {
        const auto place = colorPlace(mem, i);
        const auto o = place ? colorOrig_.find(place->orig) : colorOrig_.end();
        PaletteColors base, work;
        if (place && !perm_.cosmetic && !outsideSync(mem, place->pal)) continue;
        if (o == colorOrig_.end() || !o->second.known || !mem.read(place->pal + kPalBase, base.data(), sizeof base) || base != o->second.written ||
            !mem.read(place->pal + kPalWork, work.data(), sizeof work)) continue;
        writePalette(*writer, place->pal, kPalBase, base, o->second.orig);
        PaletteColors back = work;
        for (size_t k = 0; k < back.size(); ++k)
            if (work[k] == base[k] || work[k] == kFlashColor || (colorSeen_[i].pal == place->pal && work[k] == colorSeen_[i].shown[k])) back[k] = o->second.orig[k];
        writePalette(*writer, place->pal, kPalWork, work, back);
        o->second.written = o->second.orig;
        colorSeen_[i] = {};
    }
}

bool Controller::recolorCutin(const IMemory& mem, int index, PaletteColors& c) const {
    const auto info = resolve(s_.scene.info, mem);
    if (!info || !s_.tools.enabled || !s_.color.configured() || !colorsAllowed()) return false;
    auto i32 = [&](int side, uint64_t at) { return readAs<int32_t>(mem, *info + kInfoStride * static_cast<uint64_t>(side) + at).value_or(-1); };
    // 作る順: 1P の体、ペルソナ、（コロマル）、2P の体、ペルソナ、（コロマル）
    int side = 0, slot = index;
    const int first = i32(0, kInfoChara) == kCharaKoromaru ? 3 : 2;
    if (slot >= first) { side = 1; slot -= first; }
    const int ch = i32(side, kInfoChara), color = i32(side, slot == 1 ? kInfoPersona : kInfoColor);
    if (index < 0 || ch < 0 || ch >= kCharaCount || color < 0 || slot > (ch == kCharaKoromaru ? 2 : 1)) return false;

    ColorSeen t;
    t.chara = ch;
    t.slot = slot;
    t.fileKey = ColorBook::key(ch, color, slot == 1);
    t.key = slot < 2 ? t.fileKey : t.fileKey + "." + std::to_string(slot);
    t.orig = std::to_string(side + 1) + "P " + t.key;
    const ShareLook* peer = peerLook(ColorPlace{0, t.key, t.fileKey, ch, slot, color, t.orig}, side);
    const auto* theirs = peer && peer->pal[static_cast<size_t>(slot)] ? &*peer->pal[static_cast<size_t>(slot)] : nullptr;
    const auto* file = peer ? nullptr : fileColors(t.fileKey, ch, slot);
    static const ColorEdit none;
    const ColorEdit& e = s_.color.use && slot < 2 && !peer ? book_.get(editKey(t)) : none;
    if (!theirs && !file && e.empty()) return false;

    // 届いた表には、メガネとシャドウタイプの色がもう重なっている。元の色と比べて、重なっている所を見分ける
    PaletteColors orig = c, sheet;
    auto gap = [&](const PaletteColors& p) { int n = 0; for (size_t k = 1; k < p.size(); ++k) n += p[k] != c[k]; return n; };
    if (const auto it = colorOrig_.find(t.orig); it != colorOrig_.end() && it->second.known && gap(it->second.orig) <= kOverlaid) orig = it->second.orig;
    else if (slot < 2 && paletteSource_ && paletteSource_(ch, color, slot == 1, sheet) && gap(sheet) <= kOverlaid) orig = sheet;

    PaletteColors want = theirs ? *theirs : file ? *file : orig;
    if (theirs) for (size_t k = 0; k < want.size(); ++k) want[k] = (want[k] & 0x00FFFFFF) | (orig[k] & 0xFF000000);
    want = e.apply(want);
    const PaletteColors before = c;
    for (size_t k = 1; k < c.size(); ++k)  // 0 番は透明。重なっている色は、名指しで変えていないかぎりそのまま（体の色と同じ決まり）
        if (c[k] == orig[k] || e.touches(static_cast<int>(k))) c[k] = want[k];
    return c != before;
}

std::string Controller::cutinNote(const IMemory& mem) const {
    std::string s;
    const auto info = resolve(s_.scene.info, mem);
    for (int side = 0; info && side < 2; ++side) {
        auto i32 = [&](uint64_t at) { return std::to_string(readAs<int32_t>(mem, *info + kInfoStride * static_cast<uint64_t>(side) + at).value_or(-1)); };
        s += i32(kInfoChara) + "." + i32(kInfoColor) + "/" + i32(kInfoPersona) + " ";
    }
    return s + (colorsAllowed() ? "1" : "0");
}

Controller::ColorSeen Controller::pickSeen(bool persona) const {
    ColorSeen t;
    t.chara = pickChara_;
    t.slot = persona ? 1 : 0;
    if (!persona || charaHasPersona(pickChara_)) t.key = t.fileKey = ColorBook::key(pickChara_, pickColor_, persona);
    return t;
}

Controller::ColorSeen Controller::targetSeen() const { return picking() ? pickSeen(pickPersona_) : colorSeen_[colorTarget_]; }

// カラーの画面を開くとき: 対戦中のキャラがいなければ、キャラを選ぶところから始める
void Controller::openColors(const IMemory& mem) {
    const bool here = colorsAllowed() && (colorPlace(mem, 0) || colorPlace(mem, 2));
    if (here == !picking()) return;
    colorTarget_ = here ? 0 : kPickTarget;
    colorPartAt_ = colorOneAt_ = 0;
}

const PaletteColors* Controller::colorNow() const {
    const ColorSeen t = targetSeen();
    if (picking()) {
        if (const auto* f = fileColors(t.fileKey, t.chara, t.slot)) return f;
        return paletteSource_ && paletteSource_(pickChara_, pickColor_, pickPersona_, pickBase_) ? &pickBase_ : nullptr;
    }
    const auto it = t.key.empty() ? colorOrig_.end() : colorOrig_.find(t.orig);
    if (it == colorOrig_.end() || !it->second.known) return nullptr;
    const auto* f = fileColors(t.fileKey, t.chara, t.slot);
    return f ? f : &it->second.orig;
}

ColorPart Controller::colorPart() const {
    const auto* p = colorNow();
    if (!p || colorPartAt_ <= 0) return {};
    const auto parts = colorParts(*p);
    if (colorPartAt_ > static_cast<int>(parts.size())) return {};
    const ColorPart part = parts[static_cast<size_t>(colorPartAt_ - 1)];
    return colorOneAt_ > 0 && colorOneAt_ <= part.count ? ColorPart{part.first + colorOneAt_ - 1, 1} : part;
}

void Controller::setPaletteDir(std::filesystem::path dir, std::vector<std::string>* problems) {
    palettes_.setDir(std::move(dir));
    palettes_.makeFolders();
    palettes_.refresh(problems);
}

void Controller::tintPreview(int chara, int color, bool persona, PaletteColors& p) const {
    if (!s_.color.use) return;
    const std::string key = ColorBook::key(chara, color, persona);
    const auto* f = fileColors(key, chara, persona ? 1 : 0);
    p = book_.get(f ? key + "@file" : key).apply(f ? *f : p);
}

// 今見えている色を、1 つのファイルにする。戻り値は知らせる文
std::string Controller::saveColorFile(const IMemory& mem) {
    const int side = colorTarget_ / 2;
    PaletteFile f;
    std::string title;
    auto name = [&](int no) { return std::string(paletteFolder(f.chara)) + (no < 10 ? "_c0" : "_c") + std::to_string(no); };
    if (picking()) {
        f.chara = pickChara_;
        title = name(pickColor_ + 1);
        if (const auto* from = palettes_.find(book_.file(ColorBook::key(pickChara_, pickColor_, false))); from && s_.color.use && from->file.chara == pickChara_) f.pal = from->file.pal;  // エフェクトの色も残す
        for (int slot = 0; slot < 2; ++slot) {
            PaletteColors p;
            if ((slot && !charaHasPersona(pickChara_)) || !paletteSource_ || !paletteSource_(pickChara_, pickColor_, slot == 1, p)) continue;
            tintPreview(pickChara_, pickColor_, slot == 1, p);
            f.pal[static_cast<size_t>(slot)] = p;
        }
    }
    for (int slot = 0; !picking() && slot < kPaletteSlots; ++slot) {
        const int target = slot < 2 ? side * 2 + slot : 4 + side * 6 + slot - 2;
        const auto place = colorPlace(mem, target);
        PaletteColors p;
        if (!place || !mem.read(place->pal + kPalBase, p.data(), sizeof p)) continue;  // 元の色の表には、調整した後の色が入っている
        f.pal[static_cast<size_t>(slot)] = p;
        if (slot != 0) continue;
        f.chara = place->chara;
        title = name(std::stoi(place->key.substr(place->key.find('.') + 1)) + 1);
    }
    const auto id = f.pal[0] ? palettes_.save(std::move(f), title) : std::nullopt;
    return id ? trf("{0} に保存しました", "p4u2im_palettes/" + *id) : tr("ファイルに保存できませんでした");
}

std::vector<Controller::ToolRow> Controller::colorRows() const {
    std::vector<ToolRow> out;
    auto field = [&](Tool id, const char* label, std::string value, bool enabled, std::string sub = "") -> UiRow& {
        UiRow r;
        r.kind = UiRow::Kind::Field;
        r.label = label;
        r.value = std::move(value);
        r.sub = std::move(sub);
        r.enabled = enabled;
        out.push_back({id, r});
        return out.back().row;
    };
    auto section = [&](const char* s) { UiRow r; r.kind = UiRow::Kind::Section; r.label = s; out.push_back({Tool::None, r}); };
    const auto* pal = colorNow();
    const ColorSeen seen = targetSeen();
    const bool ok = pal != nullptr || (picking() && !seen.key.empty());  // 元の色が読めなくても、ファイルの割り当てはできる
    const std::string& key = seen.key;
    const ColorEdit& e = book_.get(editKey(seen));
    const ColorPart part = colorPart();
    const ColorTune t = e.shown(part);
    section(tr("直すところ"));
    if (picking()) {
        field(Tool::ColorTarget, tr("対象"), tr("キャラを選ぶ"), true);
        field(Tool::ColorChara, tr("キャラ"), charaName(pickChara_), true);
        field(Tool::ColorNo, tr("カラー"), std::to_string(pickColor_ + 1), true);
        field(Tool::ColorBody, tr("体・ペルソナ"), pickPersona_ ? tr("ペルソナ") : tr("体"), charaHasPersona(pickChara_));
    } else {
        std::string who;
        if (ok) who = trf("{0}  カラー {1}", charaName(std::stoi(key)), std::stoi(key.substr(key.find('.') + 1)) + 1);
        field(Tool::ColorTarget, tr("対象"), tr(kTargets[colorTarget_]), true, ok ? who : tr("色の表がありません"));
    }
    {
        const auto files = palettes_.forChara(ok ? seen.chara : -1);
        const std::string& id = book_.file(seen.fileKey);
        const auto* now = palettes_.find(id);
        size_t at = 0;
        while (at < files.size() && files[at] != now) ++at;
        std::string sub = files.empty() ? std::string(tr("フォルダにありません")) : std::to_string(now ? at + 1 : 0) + "/" + std::to_string(files.size());
        if (now && !now->file.creator.empty()) sub = now->file.creator + "  " + sub;
        UiRow& r = field(Tool::ColorFile, tr("パレット"), now ? now->title : id.empty() ? tr("ゲームの色") : trf("{0}（見つかりません）", id), ok && (!files.empty() || !id.empty()), sub);
        if (!id.empty()) r.tone = now ? UiRow::Tone::Accent : UiRow::Tone::Warn;
    }
    const auto parts = pal ? colorParts(*pal) : std::vector<ColorPart>{};
    const int n = static_cast<int>(parts.size());
    UiRow& pr = field(Tool::ColorPartRow, tr("部分"), part.count ? std::to_string(colorPartAt_) + " / " + std::to_string(n) : tr("全体"), pal != nullptr, part.count ? "" : trf("全部で {0} か所", n));
    if (pal && part.count) {
        const auto shown = s_.color.use ? e.apply(*pal) : *pal;
        const ColorPart all = parts[static_cast<size_t>(colorPartAt_ - 1)];
        for (int i = 0; i < all.count; ++i) pr.swatches.push_back(shown[static_cast<size_t>(all.first + i)] | 0xFF000000u);
        UiRow& one = field(Tool::ColorOne, tr("1 色だけ"), colorOneAt_ ? std::to_string(colorOneAt_) + " / " + std::to_string(all.count) : tr("部分の全部"), true);
        if (colorOneAt_) one.swatches.push_back(shown[static_cast<size_t>(part.first)] | 0xFF000000u);
    }
    section(tr("色"));
    auto num = [&](int v) { return (v > 0 ? "+" : "") + std::to_string(v); };
    field(Tool::ColorHue, tr("色合い"), num(t.hue), ok).percent = (t.hue + 180) * 100 / 360;
    field(Tool::ColorSat, tr("あざやかさ"), num(t.sat), ok).percent = (t.sat + 100) / 2;
    field(Tool::ColorVal, tr("明るさ"), num(t.val), ok).percent = (t.val + 100) / 2;
    section(tr("そのほか"));
    field(Tool::ColorPartReset, tr("戻す"), part.count ? tr("この部分だけ元の色に戻す") : tr("全体の調整をやめる"), ok && !e.get(part).zero());
    field(Tool::ColorReset, tr("全部戻す"), tr("この対象の調整を全部消す"), ok && !e.empty());
    field(Tool::ColorSave, tr("書き出す"), tr("今の色をファイルに保存"), pal != nullptr);
    UiRow& u = field(Tool::ColorUse, tr("自作カラー"), s_.color.use ? tr("使う") : tr("使わない"), true);
    u.tone = s_.color.use ? UiRow::Tone::Good : UiRow::Tone::Dim;
    UiRow& on = field(Tool::ColorOnline, tr("オンライン"), s_.color.online ? tr("対戦中も付ける") : tr("付けない"), true);
    on.tone = s_.color.online ? UiRow::Tone::Good : UiRow::Tone::Dim;
    UiRow note;
    note.kind = UiRow::Kind::Text;
    note.tone = UiRow::Tone::Dim;
    note.label = tr("同じキャラの同じカラーを使うと、自動でつきます。変わるのは自分の画面だけです");
    out.push_back({Tool::None, note});
    note.label = tr("カットインの色は、次に試合を読み込んだときに変わります");
    out.push_back({Tool::None, note});
    return out;
}

void Controller::colorAct(Tool id, int dir, const IMemory& mem) {
    const bool press = dir == 0;
    const ColorSeen seen = targetSeen();
    const std::string key = seen.key.empty() ? "" : editKey(seen);
    auto changed = [&] { colorsChanged_ = true; ++colorStamp_; };
    const auto* pal = colorNow();
    if (id == Tool::ColorTarget) {
        if (colorsAllowed()) {
            const int at = ((picking() ? 4 : colorTarget_) + (dir < 0 ? 4 : 1)) % 5;
            colorTarget_ = at == 4 ? kPickTarget : at;
        } else {
            colorTarget_ = kPickTarget;  // 対戦画面でなければ、1P・2P の色の表は無い
        }
        colorPartAt_ = colorOneAt_ = 0;
        return;
    }
    if (id == Tool::ColorChara || id == Tool::ColorNo || id == Tool::ColorBody) {
        const int step = press ? 1 : dir, colors = s_.scene.colorMax;
        if (id == Tool::ColorChara) pickChara_ = ((pickChara_ + step) % kCharaCount + kCharaCount) % kCharaCount;
        else if (id == Tool::ColorNo) pickColor_ = ((pickColor_ + step) % colors + colors) % colors;
        else pickPersona_ = !pickPersona_;
        if (!charaHasPersona(pickChara_)) pickPersona_ = false;
        colorPartAt_ = colorOneAt_ = 0;
        return;
    }
    if (id == Tool::ColorUse) {
        s_.color.use = !s_.color.use;
        colorPartAt_ = colorOneAt_ = 0;
        ++colorStamp_;
        pendingToolIni_.push_back({"color", "use", s_.color.use ? "true" : "false"});
        return;
    }
    if (id == Tool::ColorOnline) {
        // 切るときに対戦中なら、付けた色はその試合が終わるまで残る（ゲームが次に色を読み直すときに戻る）
        s_.color.online = !s_.color.online;
        pendingToolIni_.push_back({"color", "online", s_.color.online ? "true" : "false"});
        return;
    }
    if (key.empty() || (!pal && !picking())) return;
    if (id == Tool::ColorFile) {
        const auto files = palettes_.forChara(seen.chara);
        const std::string old = book_.file(seen.fileKey);
        const int n = static_cast<int>(files.size()) + 1;  // 0 = ゲームの色
        int at = 0;
        for (int i = 1; i < n; ++i) if (files[static_cast<size_t>(i - 1)]->id == old) at = i;
        at = ((at + (press ? 1 : dir)) % n + n) % n;
        const auto* f = at ? files[static_cast<size_t>(at - 1)] : nullptr;
        book_.setFile(seen.fileKey, f ? f->id : "");
        if (seen.slot == 0) {  // キャラを変えるときは、ペルソナもそろえる
            const ColorSeen p = picking() ? pickSeen(true) : colorSeen_[colorTarget_ + 1];
            if (!p.key.empty() && ((f && f->file.pal[1]) || book_.file(p.fileKey) == old)) book_.setFile(p.fileKey, f && f->file.pal[1] ? f->id : "");
        }
        if (f && !s_.color.use) {  // 選んだのに色が変わらない、ということがないように
            s_.color.use = true;
            pendingToolIni_.push_back({"color", "use", "true"});
        }
        colorPartAt_ = colorOneAt_ = 0;
        toolMsg_.clear();
        changed();
        return;
    }
    if (id == Tool::ColorSave) {
        if (press && pal) toolMessage(saveColorFile(mem));
        return;
    }
    if (!pal && (id == Tool::ColorOne || id == Tool::ColorPartRow)) return;
    if (id == Tool::ColorOne) {
        const auto parts = colorParts(*pal);
        if (colorPartAt_ < 1 || colorPartAt_ > static_cast<int>(parts.size())) return;
        const int n = parts[static_cast<size_t>(colorPartAt_ - 1)].count + 1;
        colorOneAt_ = ((colorOneAt_ + (press ? 1 : dir)) % n + n) % n;
        colorFlash_ = kFlash;
        return;
    }
    if (id == Tool::ColorPartRow) {
        colorOneAt_ = 0;
        const int n = static_cast<int>(colorParts(*pal).size()) + 1;
        colorPartAt_ = ((colorPartAt_ + (press ? 1 : dir)) % n + n) % n;
        colorFlash_ = colorPartAt_ ? kFlash : 0;
        return;
    }
    const ColorPart part = colorPart();
    ColorTune t = book_.get(key).shown(part);
    const int step = dir * (dir == 1 || dir == -1 ? 5 : 3);  // LB・RB は 30 ずつ
    if (id == Tool::ColorHue && !press) { t.hue += step; if (t.hue > 180) t.hue -= 360; if (t.hue <= -180) t.hue += 360; }
    else if (id == Tool::ColorSat && !press) t.sat = std::clamp(t.sat + step, -100, 100);
    else if (id == Tool::ColorVal && !press) t.val = std::clamp(t.val + step, -100, 100);
    else if (id == Tool::ColorPartReset && press) t = {};
    else if (id == Tool::ColorReset && press) { book_.edit(key) = {}; changed(); return; }
    else return;
    book_.edit(key).set(part, t);
    colorFlash_ = 0;
    changed();
}

}  // namespace p4im
