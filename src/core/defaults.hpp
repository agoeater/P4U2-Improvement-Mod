// 設定の初めの値。ゲームの中の場所は DLL に入れてあり、p4u2im.ini には使う人が変えるものだけを書く
#pragma once
#include <string>
#include <vector>

#include "config.hpp"

namespace p4im {

Ini defaultIni();           // 全部の初めの値。これに、使う人の p4u2im.ini のうち userSettings() が通したものだけを重ねる（Ini::overlay）
// 使う人の p4u2im.ini のうち、変えてよい設定だけを返す。ゲームの中の場所（アドレス）や、オンラインかどうかの見分け方は、
// 書いてあっても使わない（ini だけで、別の場所に書き込ませたり、オンラインで判定を出させたりできないように）。
// ignored = 使わなかった項目（"[mode] address" など）。空の値と、初めの値と同じものは入れない
Ini userSettings(const Ini& own, std::vector<std::string>* ignored = nullptr);
std::string iniTemplate();  // 説明つきの p4u2im.ini。今の言語で書く

}  // namespace p4im
