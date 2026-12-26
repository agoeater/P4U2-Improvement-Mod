#include "music_files.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include "config.hpp"

namespace p4im {

namespace fs = std::filesystem;

namespace {
constexpr size_t kMaxFiles = 2000;
constexpr const char* kTypes[] = {".mp3", ".m4a", ".aac", ".wav", ".wma", ".flac"};  // Windows が標準で読めるもの
}  // namespace

void MusicFiles::refresh() {
    ids_.clear();
    if (dir_.empty()) return;
    std::error_code ec;
    std::vector<std::string> now;
    for (fs::recursive_directory_iterator it(dir_, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end && now.size() < kMaxFiles; it.increment(ec)) {
        try {
            std::error_code e2;
            if (it.depth() > 3) { it.disable_recursion_pending(); continue; }
            const std::string ext = lower(it->path().extension().u8string());
            if (std::find(std::begin(kTypes), std::end(kTypes), ext) == std::end(kTypes) || !it->is_regular_file(e2)) continue;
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
