// The language of this port's own menus and messages. Any thread. Texts are chosen each time they are drawn:
// never keep the result of tr() for longer than that.
#pragma once
#ifdef __ANDROID__
void swap_open_transfer();  // swap_options.cpp
#endif

namespace lang {
// The languages of the game. German and English texts are where they are used, the others in translations/ (texts.inc).
enum Id { kGerman, kEnglish, kFrench, kItalian, kSpanish, kDutch, kDanish, kFinnish, kNorwegian, kSwedish, kCount };
struct Text { const char *de, *en; };  // for tables

Id get();
void set(Id id);
void save(Id id);  // set, and remember as the setting "menuLanguage"
void load();       // at the start: the saved choice; without one the language the game runs in
const char* name(Id id);  // in that language itself

const char* translated(const char* en);  // the English text itself where there is no translation
inline const char* tr(const char* de, const char* en) { return get() == kGerman ? de : get() == kEnglish ? en : translated(en); }
inline const char* tr(const Text& t) { return tr(t.de, t.en); }
}  // namespace lang
