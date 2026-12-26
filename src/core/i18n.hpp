// 画面に出す文字の言語。ソースには日本語で書き、その日本語をそのまま「訳を引くキー」として使う。
//   tr("閉じる")                          … 決まった文
//   trf("昇格まで あと {0} 連勝", n)      … 値を入れる文（{0} {1} … の場所は言語ごとに変わってよい）
//   trc("曲", "シャドウ")                 … 同じ日本語でも場面で訳が違うもの。表では "シャドウ@曲" と書く
//   N_("起き上がり")                      … 表に置いておき、出すときに tr() へ渡すものの印
// 訳は i18n_table.cpp。訳の抜けや {0} の数の間違いはテストで見つける。
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#define N_(s) s

namespace p4im {

enum class Lang { Ja, En, Zh, Ko, Pt, Es };
constexpr int kLangs = 6;

void setLang(Lang l);
Lang lang();
const char* langCode(Lang l);   // 設定ファイルに書く名前（ja en zh ko pt es）
const char* langName(Lang l);   // その言語での名前（日本語 English …）
std::optional<Lang> langFromCode(std::string_view code);
Lang langFromLocale(std::string_view locale);  // "pt-BR" など Windows の表示言語から。対応していなければ英語

const char* tr(const char* ja);                    // 訳が無ければ英語、それも無ければ日本語のまま
const char* trIn(Lang l, const char* ja);
const char* trc(const char* context, const char* ja);

inline std::string trArg(const char* s) { return s; }
inline std::string trArg(const std::string& s) { return s; }
inline std::string trArg(char c) { return std::string(1, c); }
template <typename T>
std::string trArg(T v) { return std::to_string(v); }

std::string fillArgs(std::string_view text, const std::vector<std::string>& args);
template <typename... A>
std::string trf(const char* ja, const A&... args) { return fillArgs(tr(ja), {trArg(args)...}); }

// 訳の表（ja, en, zh, ko, pt, es の順）
struct TrRow { const char* text[kLangs]; };
extern const TrRow kTrTable[];
extern const size_t kTrCount;

}  // namespace p4im
