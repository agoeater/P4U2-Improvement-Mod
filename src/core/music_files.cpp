#include "music_files.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#include "config.hpp"

namespace p4im {

namespace fs = std::filesystem;

namespace {
constexpr size_t kMaxFiles = 2000;

bool isMusicName(const fs::path& p) {
    const std::string ext = lower(p.extension().u8string());
    const auto& t = musicTypes();
    return std::find(t.begin(), t.end(), ext) != t.end();
}

bool sameContent(const fs::path& a, const fs::path& b) {
    std::error_code ea, eb;
    const auto na = fs::file_size(a, ea), nb = fs::file_size(b, eb);
    if (ea || eb || na != nb) return false;
    std::ifstream x(a, std::ios::binary), y(b, std::ios::binary);
    std::vector<char> p(1 << 16), q(1 << 16);
    while (x && y) {
        x.read(p.data(), static_cast<std::streamsize>(p.size()));
        y.read(q.data(), static_cast<std::streamsize>(q.size()));
        if (x.gcount() != y.gcount() || std::memcmp(p.data(), q.data(), static_cast<size_t>(x.gcount()))) return false;
    }
    return x.eof() && y.eof();
}
}  // namespace

const std::vector<std::string>& musicTypes() {
    static const std::vector<std::string> t = {".mp3", ".m4a", ".aac", ".wav", ".wma", ".flac"};  // Windows が標準で読めるもの
    return t;
}

std::string importMusic(const fs::path& src, const fs::path& dir) {
    try {
        std::error_code ec;
        if (!isMusicName(src) || !fs::is_regular_file(src, ec)) return "";
        fs::create_directories(dir, ec);
        const fs::path in = fs::weakly_canonical(src).lexically_relative(fs::weakly_canonical(dir));
        if (!in.empty() && *in.begin() != "..") return in.generic_u8string();  // もう曲のフォルダの中にある
        for (int n = 1; n < 100; ++n) {
            fs::path name = src.filename();
            if (n > 1) { name = src.stem(); name += " (" + std::to_string(n) + ")"; name += src.extension(); }
            const fs::path to = dir / name;
            if (fs::exists(to, ec)) {
                if (sameContent(src, to)) return name.u8string();
                continue;
            }
            fs::path part = to;
            part += ".part";  // 写し終わるまでは、一覧に出ない名前にする
            if (!fs::copy_file(src, part, fs::copy_options::overwrite_existing, ec) || ec) { fs::remove(part, ec); return ""; }
            fs::rename(part, to, ec);
            if (ec) { fs::remove(part, ec); return ""; }
            return name.u8string();
        }
    } catch (const std::exception&) {  // 名前が文字として読めないファイルなど
    }
    return "";
}

void MusicFiles::refresh() {
    ids_.clear();
    if (dir_.empty()) return;
    std::error_code ec;
    std::vector<std::string> now;
    for (fs::recursive_directory_iterator it(dir_, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && now.size() < kMaxFiles; it.increment(ec)) {
        try {
            std::error_code e2;
            if (it.depth() > 3) { it.disable_recursion_pending(); continue; }
            if (!isMusicName(it->path()) || !it->is_regular_file(e2)) continue;
            now.push_back(it->path().lexically_relative(dir_).generic_u8string());
        } catch (const std::exception&) {  // 名前が文字として読めないファイル
        }
    }
    std::sort(now.begin(), now.end());
    for (auto& n : now) {
        auto it = std::find(names_.begin(), names_.end(), n);
        if (it == names_.end()) it = names_.insert(names_.end(), n);
        ids_.push_back(kMusicFile + static_cast<int>(it - names_.begin()));
    }
}

bool MusicFiles::has(int id) const { return std::find(ids_.begin(), ids_.end(), id) != ids_.end(); }

int MusicFiles::find(const std::string& name) const {
    for (const int id : ids_) if (names_[static_cast<size_t>(id - kMusicFile)] == name) return id;
    return -1;
}

std::string MusicFiles::name(int id) const { return has(id) ? names_[static_cast<size_t>(id - kMusicFile)] : ""; }
std::string MusicFiles::title(int id) const { return has(id) ? fs::u8path(name(id)).stem().u8string() : ""; }
fs::path MusicFiles::path(int id) const { return has(id) ? dir_ / fs::u8path(name(id)) : fs::path(); }

std::string escapeName(const std::string& s) {
    std::string r;
    for (const char c : s) {
        if (static_cast<unsigned char>(c) >= 0x20 && !std::strchr(";#%\"=", c)) { r += c; continue; }
        r += '%';
        for (const int k : {c >> 4 & 15, c & 15}) r += "0123456789ABCDEF"[k];
    }
    return r;
}

std::string unescapeName(const std::string& s) {
    std::string r;
    for (size_t i = 0; i < s.size(); ++i) {
        const auto hex = [&](size_t k) { return k < s.size() && std::isxdigit(static_cast<unsigned char>(s[k])); };
        if (s[i] == '%' && hex(i + 1) && hex(i + 2)) { r += static_cast<char>(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2; }
        else r += s[i];
    }
    return r;
}

}  // namespace p4im
