#include "lang.h"

#include <atomic>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_map>

#include "hostui.h"

namespace lang {
namespace {
std::atomic<int> g_id{kGerman};
// console: the Wii U's (and the setting "language"'s) number of the language
struct Language { const char *code, *name; int console; };
constexpr Language kLanguages[kCount] = {{"de", "Deutsch", 3}, {"en", "English", 1}, {"fr", "Fran\xC3\xA7""ais", 2}, {"it", "Italiano", 4}, {"es", "Espa\xC3\xB1ol", 5},
                                         {"nl", "Nederlands", 10}, {"da", "Dansk", 12}, {"fi", "Suomi", 13}, {"no", "Norsk", 14}, {"sv", "Svenska", 15}};
constexpr const char* kTexts[][kCount - 1] = {
#include "texts.inc"
};
Id of_code(const std::string& code) {
    for (int i = 0; i < kCount; i++) if (code == kLanguages[i].code) return (Id)i;
    return kEnglish;
}
}  // namespace

Id get() { return (Id)g_id.load(std::memory_order_relaxed); }
void set(Id id) { g_id.store(id >= 0 && id < kCount ? id : kEnglish, std::memory_order_relaxed); }
void save(Id id) {
    set(id);
    hostui::set("menuLanguage", kLanguages[get()].code);
}
void load() {
    std::string v;
    if (const char* e = getenv("WWHD_MENU_LANGUAGE"); e && *e) set(of_code(e));  // tests
    else if (hostui::get("menuLanguage", v) && !v.empty()) set(of_code(v));
    else {
        const int console = hostui::get("language", v) && !v.empty() ? atoi(v.c_str()) : 3;  // never chosen: German
        set(kEnglish);
        for (int i = 0; i < kCount; i++) if (kLanguages[i].console == console) set((Id)i);
    }
}
const char* name(Id id) { return kLanguages[id].name; }

const char* translated(const char* en) {
    static const auto* texts = [] {
        auto* m = new std::unordered_map<std::string_view, const char* const*>;
        for (const auto& t : kTexts) m->emplace(t[0], t);
        return m;
    }();
    const auto it = texts->find(en);
    return it == texts->end() ? en : it->second[get() - kEnglish];
}
}  // namespace lang
