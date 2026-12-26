// 使う人が p4u2im_music フォルダに入れた曲。曲の番号は kMusicFile から後ろを、起動している間ずっと同じ曲に使う。
// 取り込んだ曲は自分のところだけで鳴らす（対戦相手には、ファイルも曲名も送らない）。
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace p4im {

constexpr int kMusicFile = 0x10000;
inline bool isMusicFile(int id) { return id >= kMusicFile; }

class MusicFiles {
public:
    void setDir(std::filesystem::path dir) { dir_ = std::move(dir); }
    void refresh();                                  // フォルダを見直す
    const std::vector<int>& ids() const { return ids_; }   // 今ある曲（名前の順）
    bool has(int id) const;
    int find(const std::string& name) const;         // 名前（フォルダからの道すじ）→ 番号。今なければ -1
    std::string name(int id) const;
    std::string title(int id) const;                 // 画面に出す名前（拡張子なし）
    std::filesystem::path path(int id) const;

private:
    std::filesystem::path dir_;
    std::vector<std::string> names_;                 // 番号 - kMusicFile の順。消えた曲も番号は空けておく
    std::vector<int> ids_;
};

const std::vector<std::string>& musicTypes();        // 読める拡張子（".mp3" など）
// 選ばれた曲を dir に写し、dir からの道すじを返す（だめなら空）。同じ中身がもうあれば写さず、名前だけ同じなら「名前 (2)」にする
std::string importMusic(const std::filesystem::path& src, const std::filesystem::path& dir);

// 設定ファイルに書けない文字（; # % " など）を %XX にする・戻す
std::string escapeName(const std::string& s);
std::string unescapeName(const std::string& s);

}  // namespace p4im
