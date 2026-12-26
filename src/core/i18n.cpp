#include "i18n.hpp"

#include <atomic>
#include <cstring>
#include <unordered_map>

namespace p4im {

namespace {
std::atomic<int> g_lang{0};
constexpr const char* kCode[kLangs] = {"ja", "en", "zh", "ko", "pt", "es"};
constexpr const char* kName[kLangs] = {N_("日本語"), "English", N_("简体中文"), "한국어", "Português", "Español"};

const TrRow* find(std::string_view key) {
    static const auto* map = [] {
        auto* m = new std::unordered_map<std::string_view, const TrRow*>;  // 終了時に壊さない（ほかのスレッドが使っているかもしれない）
        for (size_t i = 0; i < kTrCount; ++i) m->emplace(kTrTable[i].text[0], &kTrTable[i]);
        return m;
    }();
    auto it = map->find(key);
    return it == map->end() ? nullptr : it->second;
}

const char* pick(const TrRow& r, Lang l, const char* ja) {
    const char* s = r.text[static_cast<int>(l)];
    if (s && *s) return s;
    return r.text[1] && *r.text[1] ? r.text[1] : ja;
}
}  // namespace

void setLang(Lang l) { g_lang = static_cast<int>(l); }
Lang lang() { return static_cast<Lang>(g_lang.load(std::memory_order_relaxed)); }
const char* langCode(Lang l) { return kCode[static_cast<int>(l)]; }
const char* langName(Lang l) { return kName[static_cast<int>(l)]; }

std::optional<Lang> langFromCode(std::string_view code) {
    for (int i = 0; i < kLangs; ++i) if (code == kCode[i]) return static_cast<Lang>(i);
    return std::nullopt;
}

Lang langFromLocale(std::string_view locale) { return langFromCode(locale.substr(0, 2)).value_or(Lang::En); }

const char* trIn(Lang l, const char* ja) {
    if (l == Lang::Ja) return ja;
    const TrRow* r = find(ja);
    return r ? pick(*r, l, ja) : ja;
}
const char* tr(const char* ja) { return trIn(lang(), ja); }

const char* trc(const char* context, const char* ja) {
    if (lang() == Lang::Ja) return ja;
    const TrRow* r = find(std::string(ja) + "@" + context);
    return r ? pick(*r, lang(), ja) : tr(ja);
}

std::string fillArgs(std::string_view text, const std::vector<std::string>& args) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '{' && i + 2 < text.size() && text[i + 2] == '}' && text[i + 1] >= '0' && text[i + 1] <= '9') {
            const size_t k = static_cast<size_t>(text[i + 1] - '0');
            if (k < args.size()) out += args[k];
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

}  // namespace p4im
