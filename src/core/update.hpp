// 新しい版があるかの確認（版の比べ方・公開ページの返事の読み方・届いたファイルの確かめ方）。
// 通信とファイルの入れ替えは win/updater.cpp、画面は controller_update.cpp
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace p4im {

struct ModVersion {
    int major = 0, minor = 0;
    bool final = true;  // "18-test2" のような試しの版は false（同じ番号の正式な版より古い）
};
std::optional<ModVersion> parseVersion(std::string_view s);  // "v18"・"18.1"・"18-test2"
bool newerThan(const ModVersion& a, const ModVersion& b);

struct UpdateInfo {
    std::string version;  // "19"（v は付けない）
    std::string url;      // d3d9.dll の場所。自動で入れ替えられない版なら空
    std::string sha256;   // 16 進 64 文字（小文字）
    int64_t size = 0;
};

constexpr const char* kUpdateApi = "https://api.github.com/repos/agoeater/P4U2-Improvement-Mod/releases?per_page=10";
constexpr const char* kUpdateFiles = "https://github.com/agoeater/P4U2-Improvement-Mod/releases/download/";  // ここ以外からは取らない
constexpr const char* kUpdatePage = "https://github.com/agoeater/P4U2-Improvement-Mod/releases";
constexpr int64_t kUpdateMaxDll = 32 << 20;

// 公開ページの返事（JSON）から、current より新しい版のうち一番新しいもの。
// 返事が読めなければ *ok = false。files = ファイルの場所の始まり（確かめる道具だけが変える）
std::optional<UpdateInfo> pickUpdate(std::string_view json, const std::string& current, bool* ok, std::string_view files = kUpdateFiles);
std::string updatePageUrl(const std::string& version);  // 版の番号が正しい形でなければ、一覧のページ

std::string sha256Hex(std::string_view bytes);
// この mod の 64 ビットの DLL なら、その版（"19"）。違えば空
std::string modDllVersion(std::string_view dll);

struct UpdateConfig {
    bool check = true;   // 起動したときに確かめるか
    std::string skip;    // 「この版は聞かない」を選んだ版
};

enum class UpdateStage { Idle, Checking, Latest, Found, Loading, Done, CheckFailed, InstallFailed };
enum class UpdateRequest { None, Check, Install, Page };
struct UpdateState {
    UpdateStage stage = UpdateStage::Idle;
    UpdateInfo info;
    int percent = 0;
    bool asked = false;  // この起動で、もう聞いた
};

}  // namespace p4im
