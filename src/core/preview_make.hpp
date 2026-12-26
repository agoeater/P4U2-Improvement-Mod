// メニューに出す絵（p4u2im_preview.dat）を、使う人のゲームのファイルから作る。
// できたファイルはゲームの絵を含むので、配らないこと（tools/make_preview.py と同じものができる）。
//
// ファイルの形（すべてリトルエンディアン）
//   "P4PV" u32 版=1  u32 キャラ数  u32 ステージ数
//   キャラごと: 絵 3 枚（素顔・メガネ・ペルソナ。u16 幅 u16 高さ + 幅x高さ バイトの色番号。0 = 透明、幅 0 = なし）
//              u8 個数 + メガネの色番号、u8 個数 + シャドウタイプで替わる色番号
//              色 32 組 x 256 x BGRA（体）、同（ペルソナ）
//   ステージごと: u16 番号 u16 幅 u16 高さ + 幅x高さ x BGRA
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace p4im {

constexpr const char* kPreviewDots = "data/etc/chsldotv.pac";            // キャラ選択のドット絵と色
constexpr const char* kPreviewStages = "data/etc/charselectm_jpn.pac";   // ステージの絵

// dots・stages = 上の 2 つのファイルの中身。形が想定と違えば nullopt
std::optional<std::string> makePreview(std::string_view dots, std::string_view stages);

}  // namespace p4im
