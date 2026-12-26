// パレットのファイル（p4u2im_palettes\キャラ名\*.p4pl）。1 ファイルが 1 キャラ分の色で、キャラのカラーに割り当てて使う。
//
// ファイルの形（リトルエンディアン、全部で 8344 バイト。256 色の表が 8 枚並ぶのは、ゲームの色の表と同じ）
//   0x00  "P4U2PL" 0 0    0x08  u32 20    0x0C  u32 8321
//   0x10  i16 キャラ番号   0x12  u16 入っている表（ビット 0 = キャラ、1 = ペルソナ、2〜7 = エフェクト）
//   0x14  名前 32 バイト、作者 32 バイト、説明 64 バイト（UTF-8、余りは 0）、予備 1 バイト
//   0x95  表 8 枚 x 256 色 x BGRA    最後に 0 が 3 バイト
// ゲームから取り出した .hpl（0x20 バイト + 256 色）も読める。「好きな名前_00.hpl」がキャラ、_01 がペルソナ、_02〜_07 がエフェクト。
#pragma once
#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "color_edit.hpp"

namespace p4im {

constexpr int kPaletteSlots = 8;  // 0 = キャラ、1 = ペルソナ、2〜7 = エフェクト

struct PaletteFile {
    int chara = -1;
    std::string name, creator, note;
    std::array<std::optional<PaletteColors>, kPaletteSlots> pal;
};

std::string serializePalette(const PaletteFile& f);
std::optional<PaletteFile> parsePalette(const std::string& bytes, std::string* err);
std::optional<PaletteColors> parseHpl(const std::string& bytes);

const char* paletteFolder(int chara);  // キャラごとのフォルダの名前（英数字）

class PaletteLibrary {
public:
    struct Item { std::string id, title; PaletteFile file; };  // id = フォルダからの道すじ（設定に書く）、title = ファイルの名前
    void setDir(std::filesystem::path dir) { dir_ = std::move(dir); }
    bool makeFolders() const;                                  // 入れる場所を作る
    void refresh(std::vector<std::string>* problems = nullptr);
    const Item* find(const std::string& id) const;
    std::vector<const Item*> forChara(int chara) const;        // 名前の順
    std::optional<std::string> save(PaletteFile f, const std::string& title);  // 保存できたら id

private:
    std::filesystem::path dir_;
    std::map<std::string, Item> items_;
};

}  // namespace p4im
