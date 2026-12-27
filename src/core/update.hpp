// 新しい版があるかの確認（版の比べ方・公開ページの返事の読み方）。知らせるだけで、ファイルのダウンロードや入れ替えはしない。
// 公開ページから使うのは版の番号だけ。開くページの場所は、下に書いてあるものだけを使う。
// 通信は win/updater.cpp、画面は controller_update.cpp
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
};

constexpr const char* kUpdateApi = "https://api.github.com/repos/agoeater/P4U2-Improvement-Mod/releases?per_page=10";
constexpr const char* kUpdatePage = "https://github.com/agoeater/P4U2-Improvement-Mod/releases";

// 公開ページの返事（JSON）から、current より新しい版のうち一番新しいもの。
// 返事が読めなければ *ok = false
std::optional<UpdateInfo> pickUpdate(std::string_view json, const std::string& current, bool* ok);
std::string updatePageUrl(const std::string& version);  // 版の番号が正しい形でなければ、一覧のページ

struct UpdateConfig {
    bool check = true;   // 起動したときに確かめるか
    std::string skip;    // 「この版は聞かない」を選んだ版
};

enum class UpdateStage { Idle, Checking, Latest, Found, CheckFailed };
enum class UpdateRequest { None, Check, Page };
struct UpdateState {
    UpdateStage stage = UpdateStage::Idle;
    UpdateInfo info;
    bool asked = false;  // この起動で、もう聞いた
};

}  // namespace p4im
