// 設定ファイル（settings.ini）の読み込みと、アドレス式の解析。
// Windows に依存しない部分なので、Linux 上の単体テストでも確かめています。
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace p4im {

std::string trim(std::string_view s);
std::string lower(std::string_view s);
std::optional<int64_t> parseInt(std::string_view s);   // 10進 / 0x16進 / 負数
std::optional<double> parseDouble(std::string_view s);
std::vector<std::string> splitList(std::string_view s, char sep = ',');

// INI。セクション名・キー名は小文字にそろえる。";" と "#" 以降はコメント。
class Ini {
public:
    static Ini parse(std::string_view text);
    const std::map<std::string, std::map<std::string, std::string>>& sections() const { return data_; }
    void set(const std::string& section, const std::string& key, const std::string& value) { data_[section][key] = value; }  // 名前は小文字で
    void overlay(const Ini& top);  // top にある値で上書きする（空の値は「書いていない」とみなす）
    bool has(const std::string& section, const std::string& key) const;
    std::string get(const std::string& section, const std::string& key,
                    const std::string& def = "") const;
    int64_t getInt(const std::string& section, const std::string& key, int64_t def) const;
    double getDouble(const std::string& section, const std::string& key, double def) const;
    bool getBool(const std::string& section, const std::string& key, bool def) const;
    std::vector<int64_t> getIntList(const std::string& section, const std::string& key) const;
    // 値を書き換えた INI テキストを返す（コメントと並びは保つ）。キーが無ければセクション末尾に足す。
    static std::string setValue(std::string_view text, const std::string& section,
                                const std::string& key, const std::string& value);

private:
    std::map<std::string, std::map<std::string, std::string>> data_;
};

// Cheat Engine と同じ書き方のアドレス式。
//   "$main+0x1A2B3C, 0x10, 0x48"  … メインの exe の先頭 + 0x1A2B3C を読み、+0x10 を読み、+0x48 が最終アドレス
//   "steam_api64.dll+0x100"        … モジュール名指定
//   "0x7FF600001000"               … 絶対アドレス（ASLR があるので普通は使わない）
struct AddrExpr {
    std::string module;            // "" = 絶対, "$main" = メイン exe, それ以外 = モジュール名（小文字）
    int64_t base = 0;
    std::vector<int64_t> offsets;  // ポインタをたどる回数ぶん
    bool valid = false;

    static AddrExpr parse(std::string_view s);
    std::string str() const;
};

// メモリの読み出し口。Windows 側は自プロセスを直接読み、テストでは偽のメモリを使う。
class IMemory {
public:
    virtual ~IMemory() = default;
    virtual bool read(uint64_t addr, void* out, size_t n) const = 0;
    virtual uint64_t moduleBase(const std::string& lowerName) const = 0;  // "$main" も受ける
    virtual int pointerSize() const = 0;                                   // 4 or 8
    // 大きな範囲をまとめて読む（既定はページごとに read する）
    virtual bool readBulk(uint64_t addr, void* out, size_t n) const;
};

std::optional<uint64_t> resolve(const AddrExpr& e, const IMemory& mem);

template <typename T>
std::optional<T> readAs(const IMemory& mem, uint64_t addr) {
    T v{};
    if (!mem.read(addr, &v, sizeof(T))) return std::nullopt;
    return v;
}

// 型名付きの値の読み出し（"i32" "u8" "f32" "ptr" など。ptr は u64 と同じ扱い）
enum class ValueType { I8, U8, I16, U16, I32, U32, I64, U64, F32, F64 };
std::optional<ValueType> parseValueType(std::string_view s);
size_t valueTypeSize(ValueType t);
std::optional<double> readValue(const IMemory& mem, uint64_t addr, ValueType t);

}  // namespace p4im
