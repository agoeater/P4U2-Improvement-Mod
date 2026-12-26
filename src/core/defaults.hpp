// 設定の初めの値。ゲームの中の場所は DLL に入れてあり、p4u2im.ini には使う人が変えるものだけを書く
#pragma once
#include <string>

#include "config.hpp"

namespace p4im {

Ini defaultIni();           // 全部の初めの値。これに使う人の p4u2im.ini を重ねる（Ini::overlay）
std::string iniTemplate();  // 説明つきの p4u2im.ini。今の言語で書く

}  // namespace p4im
