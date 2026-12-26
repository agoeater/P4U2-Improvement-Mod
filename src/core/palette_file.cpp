#include "palette_file.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>

#include "i18n.hpp"
#include "scene_control.hpp"

namespace p4im {

namespace fs = std::filesystem;

namespace {
constexpr char kSig[8] = {'P', '4', 'U', '2', 'P', 'L', 0, 0};
constexpr size_t kHeader = 20, kName = 32, kNote = 64, kBytes = 1024, kColors = kHeader + kName * 2 + kNote + 1, kData = kColors - kHeader + kBytes * kPaletteSlots,
                 kFileSize = (kHeader + kData + 3) / 4 * 4;
constexpr size_t kHplHeader = 0x20, kMaxFiles = 2000;
constexpr const char* kFolder[] = {"Yu", "Yosuke", "Chie", "Yukiko", "Kanji", "Teddie", "Naoto", "Mitsuru", "Akihiko", "Aigis", "Elizabeth", "Labrys", "Shadow Labrys",
                                   "Yukari", "Junpei", "Minazuki (Persona)", "Sho (No Persona)", "Rise", "Ken", "Adachi", "Margaret", "Marie"};
constexpr const char* kCode[] = {"bc", "yo", "ce", "yu", "ka", "ku", "na", "mi", "ak", "ag", "el", "la", "ls", "yk", "ju", "nb", "no", "ri", "am", "ad", "nx", "mr"};
static_assert(sizeof kFolder / sizeof *kFolder == kCharaCount && sizeof kCode / sizeof *kCode == kCharaCount);

template <typename T>
T get(const std::string& b, size_t at) { T v; std::memcpy(&v, b.data() + at, sizeof v); return v; }

// 字の途中で切らない
std::string cut(const std::string& s, size_t n) {
    if (s.size() <= n) return s;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n);
}

// 人の作ったファイルの文字。制御文字と、UTF-8 として読めないものは画面に出さない
std::string text(const std::string& b, size_t at, size_t n) {
    std::string s = b.substr(at, n);
    s = s.substr(0, s.find('\0'));
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const size_t len = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
        bool ok = len > 0 && i + len <= s.size() && c >= 0x20 && c != 0x7F;
        for (size_t k = 1; ok && k < len; ++k) ok = (static_cast<unsigned char>(s[i + k]) & 0xC0) == 0x80;
        if (!ok) { s.erase(i, 1); continue; }
        i += len;
    }
    return trim(s);
}

// 「好きな名前_03」の最後の番号。無ければキャラ（0）
int hplSlot(std::string* stem) {
    const size_t n = stem->size();
    if (n < 4 || (*stem)[n - 3] != '_' || (*stem)[n - 2] != '0' || (*stem)[n - 1] < '0' || (*stem)[n - 1] > '7') return 0;
    const int slot = (*stem)[n - 1] - '0';
    stem->resize(n - 3);
    return slot;
}

int charaFromFolder(const std::string& name) {
    for (int i = 0; i < kCharaCount; ++i) if (lower(name) == lower(kFolder[i]) || lower(name) == kCode[i]) return i;
    return -1;
}
}  // namespace

const char* paletteFolder(int chara) { return chara >= 0 && chara < kCharaCount ? kFolder[chara] : "Other"; }

std::string serializePalette(const PaletteFile& f) {
    std::string b(kFileSize, '\0');
    auto put = [&](size_t at, const void* p, size_t n) { std::memcpy(b.data() + at, p, n); };
    auto str = [&](size_t at, const std::string& s, size_t n) { const std::string c = cut(s, n - 1); put(at, c.data(), c.size()); };
    const uint32_t head = kHeader, data = kData;
    const auto chara = static_cast<int16_t>(f.chara);
    uint16_t has = 0;
    put(0, kSig, sizeof kSig);
    put(8, &head, 4);
    put(12, &data, 4);
    put(16, &chara, 2);
    str(kHeader, f.name, kName);
    str(kHeader + kName, f.creator, kName);
    str(kHeader + kName * 2, f.note, kNote);
    for (size_t i = 0; i < f.pal.size(); ++i) {
        if (!f.pal[i]) continue;
        has = static_cast<uint16_t>(has | 1u << i);
        put(kColors + kBytes * i, f.pal[i]->data(), kBytes);
    }
    put(18, &has, 2);
    return b;
}

std::optional<PaletteFile> parsePalette(const std::string& b, std::string* err) {
    auto fail = [&](const char* m) { if (err) *err = m; return std::nullopt; };
    if (b.size() >= 6 && b.compare(0, 6, "IMPLCF") == 0) return fail(tr("BBCF 用のパレットなので使えません（キャラも色の並びも違います）"));
    if (b.size() != kFileSize || std::memcmp(b.data(), kSig, sizeof kSig) != 0 || get<uint32_t>(b, 8) != kHeader || get<uint32_t>(b, 12) != kData)
        return fail(tr("P4U2 のパレットのファイルではありません"));
    PaletteFile f;
    f.chara = get<int16_t>(b, 16);
    const auto has = get<uint16_t>(b, 18);
    if (f.chara < 0 || f.chara >= kCharaCount || (has & 0xFF) == 0) return fail(tr("P4U2 のパレットのファイルではありません"));
    f.name = text(b, kHeader, kName);
    f.creator = text(b, kHeader + kName, kName);
    f.note = text(b, kHeader + kName * 2, kNote);
    for (size_t i = 0; i < f.pal.size(); ++i) {
        if (!(has >> i & 1)) continue;
        std::memcpy(f.pal[i].emplace().data(), b.data() + kColors + kBytes * i, kBytes);
    }
    return f;
}

std::optional<PaletteColors> parseHpl(const std::string& b) {
    if (b.size() != kHplHeader + kBytes || b.compare(0, 4, "HPAL") != 0) return std::nullopt;
    PaletteColors p;
    std::memcpy(p.data(), b.data() + kHplHeader, kBytes);
    return p;
}

bool PaletteLibrary::makeFolders() const {
    std::error_code ec;
    for (auto* f : kFolder) if (!fs::create_directories(dir_ / f, ec) && ec) return false;
    return true;
}

void PaletteLibrary::refresh(std::vector<std::string>* problems) {
    items_.clear();
    if (dir_.empty()) return;
    auto bad = [&](const std::string& id, const char* why) { if (problems) problems->push_back(id + ": " + why); };
    std::error_code ec;
    size_t seen = 0;
    for (fs::recursive_directory_iterator it(dir_, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && seen < kMaxFiles; it.increment(ec)) {
        try {
            std::error_code e2;
            const std::string ext = lower(it->path().extension().u8string());
            if (it.depth() > 3) { it.disable_recursion_pending(); continue; }
            if ((ext != ".p4pl" && ext != ".hpl" && ext != ".cfpl") || !it->is_regular_file(e2)) continue;
            ++seen;
            const fs::path rel = it->path().lexically_relative(dir_);
            std::string id = rel.generic_u8string(), why;
            if (it->file_size(e2) > 0x10000 || e2) { bad(id, tr("P4U2 のパレットのファイルではありません")); continue; }
            if (id.find_first_of(";#=\r\n") != std::string::npos) { bad(id, tr("ファイルの名前に ; # = は使えません")); continue; }
            std::ifstream f(it->path(), std::ios::binary);
            std::ostringstream ss;
            ss << f.rdbuf();
            if (ext != ".hpl") {
                auto p = parsePalette(ss.str(), &why);
                if (!p) { bad(id, why.c_str()); continue; }
                items_[id] = {id, it->path().stem().u8string(), std::move(*p)};
                continue;
            }
            const auto pal = parseHpl(ss.str());
            std::string title = it->path().stem().u8string();
            const int slot = hplSlot(&title);
            int chara = rel.has_parent_path() ? charaFromFolder(rel.begin()->u8string()) : -1;
            if (chara < 0 && title.size() >= 2) chara = charaFromFolder(title.substr(0, 2));  // ゲームの中の名前のまま（yu05_00.hpl）
            if (!pal || chara < 0) { bad(id, pal ? tr("どのキャラの色か分かりません。キャラの名前のフォルダに入れてください") : tr("P4U2 のパレットのファイルではありません")); continue; }
            id = (rel.parent_path() / fs::u8path(title + ".hpl")).generic_u8string();  // _00〜_07 は 1 つにまとめる
            Item& item = items_[id];
            item.id = id;
            item.title = title;
            item.file.chara = chara;
            item.file.pal[static_cast<size_t>(slot)] = *pal;
        } catch (const std::exception&) {  // 名前が文字として読めないファイル
        }
    }
}

const PaletteLibrary::Item* PaletteLibrary::find(const std::string& id) const {
    auto it = id.empty() ? items_.end() : items_.find(id);
    return it != items_.end() ? &it->second : nullptr;
}

std::vector<const PaletteLibrary::Item*> PaletteLibrary::forChara(int chara) const {
    std::vector<const Item*> v;
    for (auto& [id, i] : items_) if (i.file.chara == chara) v.push_back(&i);
    return v;
}

std::optional<std::string> PaletteLibrary::save(PaletteFile f, const std::string& title) {
    if (dir_.empty()) return std::nullopt;
    std::error_code ec;
    const fs::path folder = dir_ / paletteFolder(f.chara);
    fs::create_directories(folder, ec);
    std::string name = title;
    for (int i = 2; fs::exists(folder / fs::u8path(name + ".p4pl"), ec) && i < 1000; ++i) name = title + "_" + std::to_string(i);
    f.name = name;
    const fs::path to = folder / fs::u8path(name + ".p4pl");
    if (fs::exists(to, ec)) return std::nullopt;
    std::ofstream o(to, std::ios::binary | std::ios::trunc);
    const std::string b = serializePalette(f);
    o.write(b.data(), static_cast<std::streamsize>(b.size()));
    o.close();
    if (!o) return std::nullopt;
    const std::string id = to.lexically_relative(dir_).generic_u8string();
    items_[id] = {id, name, std::move(f)};
    return id;
}

}  // namespace p4im
