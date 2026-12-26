#include "recording.hpp"
#include "i18n.hpp"

#include <chrono>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>

namespace p4im {

namespace fs = std::filesystem;

static uint16_t clean(uint16_t v) {
    uint16_t d = v & 0x0F;
    if (d < 1 || d > 9) d = 5;
    return static_cast<uint16_t>(d | (v & 0xF0));
}

std::vector<InputRun> toRuns(const InputFrames& f) {
    std::vector<InputRun> out;
    for (uint16_t v : f) {
        v = clean(v);
        if (!out.empty() && out.back().value == v) ++out.back().length;
        else out.push_back({v, 1});
    }
    return out;
}

InputFrames fromRuns(const std::vector<InputRun>& runs, size_t maxFrames) {
    InputFrames out;
    for (auto& r : runs)
        for (int i = 0; i < r.length && out.size() < maxFrames; ++i) out.push_back(r.value);
    return out;
}

InputFrames mirrorFrames(const InputFrames& f) {
    static const uint16_t m[10] = {5, 3, 2, 1, 6, 5, 4, 9, 8, 7};
    InputFrames out;
    out.reserve(f.size());
    for (uint16_t v : f) { v = clean(v); out.push_back(static_cast<uint16_t>((v & 0xF0) | m[v & 0x0F])); }
    return out;
}

static std::string buttons(uint16_t v) {
    std::string s;
    for (int i = 0; i < 4; ++i) if (v & (0x10 << i)) s += static_cast<char>('A' + i);
    return s;
}

std::string inputText(uint16_t v) { v = clean(v); return static_cast<char>('0' + (v & 0x0F)) + buttons(v); }

std::string inputLabel(uint16_t v) {
    static const char* const a[10] = {"", "↙", "↓", "↘", "←", "", "→", "↖", "↑", "↗"};
    v = clean(v);
    std::string s = a[v & 0x0F], b = buttons(v);
    if (s.empty() && b.empty()) return tr("なし");
    if (!s.empty() && !b.empty()) s += " + ";
    return s + b;
}

std::string serializeRecording(const InputFrames& f) {
    std::string s = tr("; P4U2 Improvement Mod の録画。1 行に「入力 フレーム数」（方向はテンキー、画面の向き。5 = 何も入れない）\r\n[p4u2rec 1]\r\n");
    for (auto& r : toRuns(f)) s += inputText(r.value) + " " + std::to_string(r.length) + "\r\n";
    return s;
}

std::optional<InputFrames> parseRecording(const std::string& text, size_t maxFrames, std::string* err) {
    std::istringstream in(text);
    std::string line;
    bool head = false;
    InputFrames out;
    auto fail = [&](const std::string& m) { if (err) *err = m; return std::nullopt; };
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.compare(0, 3, "\xEF\xBB\xBF") == 0) t = trim(t.substr(3));  // メモ帳が付ける BOM
        if (t.empty() || t[0] == ';') continue;
        if (t == "[p4u2rec 1]") { head = true; continue; }
        if (!head) return fail(tr("録画のファイルではありません"));
        const auto sp = t.find_first_of(" \t");
        const std::string in1 = t.substr(0, sp);
        const auto n = sp == std::string::npos ? std::optional<int64_t>(1) : parseInt(trim(t.substr(sp)));
        uint16_t v = 0;
        bool ok = !in1.empty() && in1[0] >= '1' && in1[0] <= '9' && n && *n >= 1 && *n <= 100000;
        if (ok) v = static_cast<uint16_t>(in1[0] - '0');
        for (size_t i = 1; ok && i < in1.size(); ++i) {
            const char ch = static_cast<char>(in1[i] & ~0x20);
            if (ch < 'A' || ch > 'D') ok = false;
            else v |= static_cast<uint16_t>(0x10 << (ch - 'A'));
        }
        if (!ok) return fail(trf("読めない行があります（{0}）", t));
        for (int64_t i = 0; i < *n && out.size() < maxFrames; ++i) out.push_back(v);
    }
    if (!head) return fail(tr("録画のファイルではありません"));
    if (out.empty()) return fail(tr("中身が空です"));
    return out;
}

static std::optional<uint64_t> slotAddr(const IMemory& mem, const DummyConfig& c, int slot) {
    if (slot < 1 || slot > 5 || !c.recordData.valid) return std::nullopt;
    auto a = resolve(c.recordData, mem);
    if (!a) return std::nullopt;
    return *a + static_cast<uint64_t>(c.recordStride) * static_cast<uint64_t>(slot - 1);
}

std::optional<InputFrames> readRecordSlot(const IMemory& mem, const DummyConfig& c, int slot) {
    auto a = slotAddr(mem, c, slot);
    if (!a) return std::nullopt;
    auto n = readAs<int32_t>(mem, *a + 16);
    if (!n || *n < 0 || *n > c.recordFrames) return std::nullopt;
    InputFrames f(static_cast<size_t>(*n));
    if (*n > 0 && !mem.readBulk(*a + 20, f.data(), f.size() * 2)) return std::nullopt;
    return f;
}

bool writeRecordSlot(const IMemory& mem, IMemoryWriter& w, const DummyConfig& c, int slot, const InputFrames& f) {
    auto a = slotAddr(mem, c, slot);
    if (!a || f.empty() || f.size() > static_cast<size_t>(c.recordFrames)) return false;
    std::vector<uint8_t> buf(4 + 2 * f.size());
    const int32_t n = static_cast<int32_t>(f.size());
    std::memcpy(buf.data(), &n, 4);
    std::memcpy(buf.data() + 4, f.data(), 2 * f.size());
    return w.writeBulk(*a + 16, buf.data(), buf.size());  // 先頭 16 バイトは元のまま
}

// ---------------------------------------------------------------- ファイル

fs::path RecordLibrary::file(const std::string& name) const { return dir_ / fs::u8path(name + ".txt"); }

void RecordLibrary::refresh() {
    names_.clear();
    std::error_code ec;
    if (dir_.empty()) return;
    for (fs::directory_iterator it(dir_, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_regular_file(e2) && it->path().extension() == ".txt") names_.push_back(it->path().stem().u8string());
    }
    std::sort(names_.begin(), names_.end(), std::greater<std::string>());
}

std::optional<std::string> RecordLibrary::save(const InputFrames& f, const std::string& label) {
    if (dir_.empty() || f.empty()) return std::nullopt;
    std::error_code ec;
    fs::create_directories(dir_, ec);
    const std::time_t t = std::time(nullptr);
    char when[32];
    std::strftime(when, sizeof when, "%Y%m%d_%H%M%S", std::localtime(&t));
    const std::string base = std::string(when) + "_" + label + "_" + std::to_string(f.size()) + "F";
    std::string name = base;
    for (int i = 2; fs::exists(file(name), ec) && i < 100; ++i) name = base + "_" + std::to_string(i);
    std::ofstream o(file(name), std::ios::binary | std::ios::trunc);
    o << serializeRecording(f);
    o.close();
    if (!o) return std::nullopt;
    refresh();
    return name;
}

std::optional<InputFrames> RecordLibrary::load(const std::string& name, size_t maxFrames, std::string* err) const {
    std::ifstream f(file(name), std::ios::binary);
    if (!f) { if (err) *err = tr("ファイルが開けません"); return std::nullopt; }
    std::ostringstream ss;
    ss << f.rdbuf();
    return parseRecording(ss.str(), maxFrames, err);
}

// ---------------------------------------------------------------- 編集

uint16_t gameBitsToInput(uint32_t g) {
    static constexpr uint16_t kB[10] = {0x10, 0x20, 0x40, 0x80, 0x50, 0xA0, 0x30, 0xC0, 0x70, 0xD0};
    const int x = ((g >> 1) & 1) - ((g >> 3) & 1), y = (g & 1) - ((g >> 2) & 1);
    uint16_t v = static_cast<uint16_t>(5 + x + 3 * y);
    for (int i = 0; i < 10; ++i) if (g & (0x1000u << i)) v |= kB[i];
    return v;
}

void RecordEditor::start(const InputFrames& f, int slot, int maxFrames) {
    runs_ = toRuns(f);
    if (runs_.empty()) runs_.push_back({5, 1});
    slot_ = slot;
    maxFrames_ = maxFrames;
    row_ = 0;
    open_ = true;
    capturing_ = changed_ = false;
}

int RecordEditor::total() const {
    int n = 0;
    for (auto& r : runs_) n += r.length;
    return n;
}

void RecordEditor::setInput(uint16_t v) {
    auto& r = runs_[static_cast<size_t>(row_)];
    if (r.value != v) { r.value = v; changed_ = true; }
    capturing_ = false;
}

bool RecordEditor::onKey(MenuKey k) {
    if (!open_) return false;
    const int n = static_cast<int>(runs_.size());
    if (capturing_) {  // キーボードでの入力（方向は数字、ボタンは A〜D、Enter で決定）
        if (k == MenuKey::Enter) setInput(draft_);
        else if (k == MenuKey::K0 || k == MenuKey::Backspace) capturing_ = false;
        else if (k >= MenuKey::K1 && k <= MenuKey::K9) draft_ = static_cast<uint16_t>((draft_ & 0xF0) | (static_cast<int>(k) - static_cast<int>(MenuKey::K0)));
        else if (k >= MenuKey::BtnA && k <= MenuKey::BtnD) draft_ ^= static_cast<uint16_t>(0x10 << (static_cast<int>(k) - static_cast<int>(MenuKey::BtnA)));
        return false;
    }
    auto& r = runs_[static_cast<size_t>(row_)];
    auto resize = [&](int d) {
        const int len = std::clamp(r.length + d, 1, std::max(1, maxFrames_ - (total() - r.length)));
        if (len != r.length) { r.length = len; changed_ = true; }
    };
    switch (k) {
        case MenuKey::K8: case MenuKey::Up: row_ = (row_ + n - 1) % n; break;
        case MenuKey::K2: case MenuKey::Down: row_ = (row_ + 1) % n; break;
        case MenuKey::K4: case MenuKey::Left: resize(-1); break;
        case MenuKey::K6: case MenuKey::Right: resize(+1); break;
        case MenuKey::K5: case MenuKey::Enter:
            capturing_ = true;
            padPrev_ = ~0u;
            held_ = 0;
            draft_ = r.value;
            break;
        case MenuKey::K7:  // 下に 1 行足す
            if (total() < maxFrames_) {
                runs_.insert(runs_.begin() + row_ + 1, InputRun{5, 1});
                ++row_;
                changed_ = true;
            }
            break;
        case MenuKey::K9:  // 行を消す
            if (n > 1) {
                runs_.erase(runs_.begin() + row_);
                row_ = std::min(row_, n - 2);
                changed_ = true;
            }
            break;
        case MenuKey::K0: case MenuKey::Backspace: open_ = false; return changed_;
        default: break;
    }
    return false;
}

void RecordEditor::capture(uint32_t g) {
    constexpr uint32_t kUse = 0x3FF00F;
    if (!capturing_) return;
    g &= kUse;
    const uint32_t prev = padPrev_;
    padPrev_ = g;
    if (prev == ~0u) return;
    if (g & ~prev) {               // 何か押し足した: 今の入力を採る
        held_ |= g;
        draft_ = gameBitsToInput(g);
    }
    if (g == 0 && held_) setInput(draft_);  // 全部離した
}

UiWindow RecordEditor::window() const {
    UiWindow w;
    w.title = tr("録画の編集");
    w.caption = trf("メモリー{0}　全 {1}F / {2} 行", slot_, total(), runs_.size());
    constexpr int kShow = 15;
    const int n = static_cast<int>(runs_.size());
    const int top = std::clamp(row_ - kShow / 2, 0, std::max(0, n - kShow));
    int at = 1;
    for (int i = 0; i < n; ++i) {
        const auto& r = runs_[static_cast<size_t>(i)];
        if (i >= top && i < top + kShow) {
            UiRow f;
            f.kind = UiRow::Kind::Field;
            f.selected = i == row_;
            f.label = r.length > 1 ? trf("{0}～{1}F", at, at + r.length - 1) : std::to_string(at) + "F";
            const bool typing = f.selected && capturing_;
            f.value = inputLabel(typing ? draft_ : r.value);
            f.sub = typing ? tr("入力中") : trf("{0}F 間", r.length);
            if (typing) f.tone = UiRow::Tone::Accent;
            w.rows.push_back(f);
        }
        at += r.length;
    }
    if (capturing_)
        w.hints = {{tr("レバー + ボタン"), tr("同時に入れて離す")}, {tr("テンキー + A B C D"), tr("キーボード")}, {"Enter", tr("決定")}, {"Backspace", tr("やめる")}};
    else
        w.hints = {{"↑↓", tr("選ぶ")}, {"←→", tr("長さ")}, {"A / Enter", tr("入力を変える")}, {"C / 7", tr("下に足す")}, {"D / 9", tr("消す")},
                   {"B / Backspace", tr("書き込んで戻る")}, {"SELECT", tr("変えずに戻る")}};
    return w;
}

int archiveReplays(const std::filesystem::path& saveDir, const std::filesystem::path& destDir, int settleSec) {
    namespace fs = std::filesystem;
    using Clock = fs::file_time_type::clock;
    std::error_code ec;
    std::vector<fs::path> src;
    for (fs::directory_iterator it(saveDir / "Replay", ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = it->path().filename().string();
        if (n.size() > 10 && n.compare(0, 6, "replay") == 0 && it->path().extension() == ".dat") src.push_back(it->path());
    }
    if (src.empty()) return 0;  // リプレイが無ければ、一覧だけを残しても意味がない
    src.push_back(saveDir / "replay_list.dat");
    struct Old { std::string stem; uintmax_t size; fs::file_time_type time; };
    std::vector<Old> have;
    for (fs::directory_iterator it(destDir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        const std::string n = it->path().filename().string();
        const auto size = fs::file_size(it->path(), e);
        const auto time = fs::last_write_time(it->path(), e);
        if (!e) have.push_back({n, size, time});
    }
    int copied = 0;
    const auto now = Clock::now();
    for (auto& p : src) {
        std::error_code e;
        const auto size = fs::file_size(p, e);
        const auto time = fs::last_write_time(p, e);
        if (e || size == 0 || now - time < std::chrono::seconds(settleSec)) continue;
        const std::string stem = p.stem().string() + "_";
        const bool done = std::any_of(have.begin(), have.end(), [&](const Old& o) { return o.stem.compare(0, stem.size(), stem) == 0 && o.size == size && o.time == time; });
        if (done) continue;
        fs::create_directories(destDir, e);
        const auto sys = std::chrono::system_clock::now() + std::chrono::duration_cast<std::chrono::system_clock::duration>(time - now);
        const std::time_t tt = std::chrono::system_clock::to_time_t(sys);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &tt);
#else
        localtime_r(&tt, &tm);
#endif
        char stamp[32];
        std::strftime(stamp, sizeof stamp, "%Y-%m-%d_%H%M%S", &tm);
        const fs::path to = destDir / (stem + stamp + ".dat"), tmp = destDir / (stem + stamp + ".tmp");
        if (!fs::copy_file(p, tmp, fs::copy_options::overwrite_existing, e) || e) { fs::remove(tmp, e); continue; }
        if (fs::last_write_time(p, e) != time || e) { fs::remove(tmp, e); continue; }  // 写している間に変わった
        fs::last_write_time(tmp, time, e);
        fs::rename(tmp, to, e);
        if (!e) ++copied;
    }
    return copied;
}

}  // namespace p4im
