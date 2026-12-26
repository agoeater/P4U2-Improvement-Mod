#pragma once
#include <string>

namespace p4im::win {

// p4u2im.log（ゲームフォルダ）に UTF-8 で書く
class Log {
public:
    static void open(const std::wstring& path);
    static void line(const std::string& utf8);
    static void close();
};

std::wstring widen(const std::string& utf8);
std::string narrow(const std::wstring& w);

}  // namespace p4im::win
