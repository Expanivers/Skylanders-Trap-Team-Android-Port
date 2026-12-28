// The editor of the figure on the portal, for Trap Team: it changes the figure's own data (tag.h) while the figure is
// off the portal for a moment (portal::edit_figure). The game reads them when it comes back.
//
// Where the meaning of the fields comes from: SaveGame_Portal.ai and the variables pp_* of global.bld, UI_UpgradeMenu.ai and
// PowersMenu.ai in misc/UpgradeUI.bld (docs/PORTAL.md). Names and descriptions of the abilities are only in the
// game's memory while the figure is loaded: figure_edit_frame() copies them.
//
// Health is not on the tag: the game remembers it for each figure in 'portal tag interface.tag stored data' (data, data max)
// and takes it from there when the figure comes back. After a new level the figure comes back with full health, exhausted
// or not; after any other change it keeps what it had, in proportion if its maximum has changed.
//
// WWHD_TEST_EDIT=<TV frame>:<command>,<command>...[%<frame>:...]: money=N level=N hat=N trinket=N own=BIT disown=BIT
//   (index of State::abilities) path=PART/N unlock, log. The state is logged after each group.
#include "figure_edit.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <mutex>
#include <unordered_map>

#include "../overlay/lang.h"
#include "../runtime.h"
#include "portal.h"
#include "script.h"

namespace render { uint64_t frame_count(); }
extern "C" {
extern const unsigned short swap_hat_ids[];  // gen/hats.c: the hats whose files are in the content
extern const unsigned swap_hat_count;
}

namespace figure_edit {
namespace {
using lang::tr;

// 'minion object controls'.'level xp table'
constexpr uint32_t kLevels[] = {0,     1000,  2200,  3800,  6000,  9000,   13000,  18200,  24800,  33000,
                                42700, 53900, 66600, 80800, 96500, 113700, 132400, 152600, 174300, 197500};
// 'minion object controls'.'upgrade costs': four abilities, three of a path, soul gem, wow pow
constexpr int kCosts[] = {500, 700, 900, 1200, 1700, 2200, 3000, 4000, 5000};
constexpr uint16_t kPathChosen = 1, kSecondPath = 2, kWowPow = 1 << 10;

struct Named { std::string name, description; };
struct Texts {  // what the game has about a loaded figure
    std::string path_name[2], path_text[2];
    std::vector<Named> abilities;  // in the order of 'upgrade descriptions'
};
std::mutex g_m;
std::unordered_map<uint16_t, Texts> g_texts;  // by the id on the tag
std::vector<Hat> g_hats, g_trinkets;
bool g_on = false;

bool half(uint16_t id) { return (id >= 1000 && id < 1016) || (id >= 2000 && id < 2016); }
int level_of(uint32_t xp) { return (int)(std::upper_bound(std::begin(kLevels), std::end(kLevels), xp) - std::begin(kLevels)); }

// The game's texts have one letter for each button picture.
std::string readable(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        switch (s[i]) {
            case ']': out += tr("[Angriff 1]", "[Attack 1]"); break;
            case '{': out += tr("[Angriff 2]", "[Attack 2]"); break;
            case '}': out += tr("[Angriff 3]", "[Attack 3]"); break;
            case '[': out += tr("[Springen]", "[Jump]"); break;
            case '@': if (i + 1 < s.size() && s[i + 1] == ' ') i++; break;  // a number that only the level knows
            default: out += s[i];
        }
    }
    return out;
}

// one ability: its bit in FigureInfo::upgrades and where it is in the game's list
struct Slot { int path, bit, text, cost; };
std::vector<Slot> slots(bool is_half, bool wow_pow, int path) {
    std::vector<Slot> v;
    const int base = is_half ? 3 : 4, more = is_half ? 2 : 3, first = is_half ? 1 : 2;  // first: after the attacks it always has
    for (int i = 0; i < base; i++) v.push_back({0, 2 + i, first + i, kCosts[i]});
    // both paths share their bits: which one is meant says kSecondPath
    if (path) for (int i = 0; i < more; i++) v.push_back({path, 2 + base + i, first + base + (path - 1) * more + i, kCosts[base + i]});
    v.push_back({3, 2 + base + more, first + base + 2 * more, kCosts[base + more]});
    if (wow_pow && !is_half) v.push_back({4, 10, first + base + 2 * more + 1, kCosts[8]});
    return v;
}
bool wow_pow(const portal::Figure& f) { return (f.variant & 0x800) != 0; }

// The figures that are edited together: a whole one, or the two halves of a SWAP Force figure, top first.
std::vector<const portal::Figure*> figures() {
    const portal::Figure *whole = nullptr, *top = nullptr, *bottom = nullptr;
    for (const portal::Placed& p : portal::placed()) {
        if (portal::is_accessory(p.id)) continue;
        const portal::Figure* f = portal::find(p.id, p.variant);
        if (!f) continue;
        if (f->kind == portal::kTop) { if (!top) top = f; }
        else if (f->kind == portal::kBottom) { if (!bottom) bottom = f; }
        else if (!whole) whole = f;
    }
    std::vector<const portal::Figure*> v;
    if (whole) v.push_back(whole);
    else for (const portal::Figure* f : {top, bottom}) if (f) v.push_back(f);
    return v;
}
// ---- health after a change
struct Health {
    std::vector<uint16_t> ids;  // of the figure, or its two halves; empty: nothing to do
    bool full = false;          // the level was changed
    double part = 0, most = 0;  // health / maximum and the maximum before; 0: not known
    bool left = false;          // it is off the portal
    std::chrono::steady_clock::time_point until;
} g_health;  // g_m
void keep_health(const std::vector<const portal::Figure*>& v, bool full) {
    std::lock_guard<std::mutex> lk(g_m);
    std::vector<uint16_t> ids;
    for (const portal::Figure* f : v) ids.push_back(f->id);
    if (g_health.ids != ids) g_health = {};  // several changes in a row: health as it was before the first
    g_health.ids = std::move(ids);
    g_health.full |= full;
    g_health.until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
}
// main guest thread: the health of the player's creature that belongs to one of the figures, or 0
script::Obj creature_of(const std::vector<uint16_t>& ids) {
    for (int i = 0; i < script::players(); i++) {
        const script::Obj p = script::player(i), tags = script::path(p, "portal object data.obj def.tag.tags");
        for (int t = 0; t < script::count(tags); t++) {
            const auto id = (uint16_t)script::number(script::path(script::item(tags, t), "header.toy id.item code"), 0xFFFF);
            if (std::find(ids.begin(), ids.end(), id) != ids.end()) return script::path(p, "minion data.creature info");
        }
    }
    return 0;
}
void work_on_health() {
    std::lock_guard<std::mutex> lk(g_m);
    Health& h = g_health;
    if (h.ids.empty() || !script::ready()) return;
    if (std::chrono::steady_clock::now() > h.until) { h = {}; return; }
    const script::Obj info = creature_of(h.ids), hp = script::field(info, "hp"), most = script::path(info, "character parameters.hp max");
    const bool here = script::follow(script::field(info, "creature")) && script::number(most) > 0;
    if (!h.left) {
        if (here && !h.most) { h.most = script::number(most); h.part = script::number(hp) / h.most; }
        bool lies = false;
        for (const portal::Placed& p : portal::placed()) lies |= std::find(h.ids.begin(), h.ids.end(), p.id) != h.ids.end();
        h.left = !here && (h.most || !lies || portal::writing());
        return;
    }
    if (!here) {
        if (!h.full) return;
        // after it has left: until then the game writes the old health there once more. More than any figure can have: the
        // new maximum is not known yet, and the game itself cuts it down to that when the figure comes (PortalObject_Minion.ai
        // 1307). "data max" is the old level's: with it the display came up with too little and stayed so until the next hit
        const script::Obj records = script::path("portal tag interface.tag stored data");
        for (int i = 0; i < script::count(records); i++) {
            const script::Obj r = script::item(records, i);
            const auto id = (uint16_t)script::number(script::field(r, "prodid"));
            const double full = script::number(script::field(r, "data max"));
            if (std::find(h.ids.begin(), h.ids.end(), id) != h.ids.end() && full > 0) script::set_number(script::field(r, "data"), 1000000);
        }
        return;
    }
    const double now = script::number(most), was = script::number(hp);
    if (h.full) script::set_number(hp, now);
    else if (h.most > 0 && h.part > 0 && now != h.most) script::set_number(hp, std::clamp(std::round(h.part * now), 1.0, now));
    LOG("[edit] back with health %g of %g (came with %g; before %g of %g)%s", script::number(hp), now, was, std::round(h.part * h.most), h.most, h.full ? ", new level" : "");
    h = {};
}

void edit_first(std::function<void(tag::FigureInfo&)> change) {
    const auto v = figures();
    if (v.empty()) return;
    tag::FigureInfo before, after;
    const bool known = portal::figure_info(*v[0], before);
    after = before;
    change(after);
    keep_health(v, known && level_of(before.experience) != level_of(after.experience));
    portal::edit_figure(*v[0], std::move(change));
}
const portal::Figure* part_figure(uint32_t key) {
    for (const portal::Figure* f : figures()) if (portal::key(*f) == key) return f;
    return nullptr;
}

// ---- main guest thread
void read_texts() {
    const script::Obj all = script::path("portal object loader.all portal objects");
    std::unordered_map<uint16_t, Texts> found;
    for (int i = 0; i < script::count(all); i++) {
        const script::Obj object = script::item(all, i), tags = script::path(object, "tag.tags"), data = script::field(object, "data");
        for (int t = 0; t < script::count(tags); t++) {
            const auto id = (uint16_t)script::number(script::path(script::item(tags, t), "header.toy id.item code"), 0xFFFF);
            const bool bottom = id >= 1000 && id < 1016;
            for (int k = 0; k < script::count(data); k++) {
                const script::Obj def = script::item(data, k), list = script::field(def, "upgrade descriptions");
                if (!script::count(list) || (script::field(def, "bottom actor") != 0) != bottom) continue;
                Texts x;
                for (int p = 0; p < 2; p++) {
                    x.path_name[p] = script::text(script::item(script::field(def, "upgrade path names"), p));
                    x.path_text[p] = script::text(script::item(script::field(def, "upgrade path descs"), p));
                }
                for (int a = 0; a < script::count(list); a++)
                    x.abilities.push_back({script::text(script::field(script::item(list, a), "name")), script::text(script::field(script::item(list, a), "description"))});
                found[id] = std::move(x);
                break;
            }
        }
    }
    std::lock_guard<std::mutex> lk(g_m);
    for (auto& [id, x] : found) g_texts[id] = std::move(x);
}

void read_outfits() {
    const script::Obj names = script::global("HatsUI_Names"), buffs = script::path("level progression data.hat buff descriptions");
    const script::Obj trinkets = script::global("BaublesUI_Names");
    if (!script::count(names) || !script::count(buffs)) return;
    std::vector<Hat> hats, others;
    for (unsigned i = 0; i < swap_hat_count; i++) {
        const int id = swap_hat_ids[i], number = id <= 96 ? id - 1 : id;  // of the file and in the game's lists
        Hat h{id, script::text(script::item(names, number)), ""};
        if (h.name.empty()) continue;
        const auto bits = (uint32_t)(int64_t)script::number(script::item(buffs, number));  // System - Get/Set Hat Buff Vals
        const char* what[4] = {tr("Krit. Treffer", "Crit. Hit"), tr("R\xC3\xBCstung", "Armor"), tr("Tempo", "Speed"), tr("Elementarkraft", "Elemental Power")};
        for (int b = 0; b < 4; b++)
            if (const int v = bits >> (8 * b) & 0xFF) h.bonus += (h.bonus.empty() ? "+" : ", +") + std::to_string(v) + " " + what[b];
        hats.push_back(std::move(h));
    }
    for (int i = 0; i < script::count(trinkets); i++)
        if (std::string n = script::text(script::item(trinkets, i)); !n.empty()) others.push_back({i + 1, n, ""});
    std::lock_guard<std::mutex> lk(g_m);
    g_hats = std::move(hats);
    g_trinkets = std::move(others);
}

// ---- WWHD_TEST_EDIT
void log_state() {
    const State s = state();
    LOG("[edit] %s: valid %d money %d level %d xp %u hat %d trinket %d hats %zu trinkets %zu", s.name.c_str(), s.valid, s.money, s.level, s.xp, s.hat, s.trinket,
        hats().size(), trinkets().size());
    for (const Part& p : s.parts) LOG("[edit]   part %s path %d (%s / %s) texts %d", p.name.c_str(), p.path, p.path_name[0].c_str(), p.path_name[1].c_str(), p.named);
    for (size_t i = 0; i < s.abilities.size(); i++) {
        const Ability& a = s.abilities[i];
        LOG("[edit]   %zu: part %d path %d bit %d %s %d '%s' '%s'", i, a.part, a.path, a.bit, a.owned ? "OWNED" : "-", a.price, a.name.c_str(), a.description.c_str());
    }
}
void test() {
    static const char* e = getenv("WWHD_TEST_EDIT");
    static uint64_t at = e ? strtoull(e, (char**)&e, 10) : 0;
    if (!e || *e != ':' || render::frame_count() < at) return;
    for (char stop = ','; stop == ',';) {
        std::string m;
        for (e++; *e && *e != ',' && *e != '%'; e++) m += *e;
        stop = *e;
        const size_t eq = m.find('='), slash = m.find('/');
        const std::string name = m.substr(0, eq);
        const int a = eq == std::string::npos ? 0 : atoi(m.c_str() + eq + 1), b = slash == std::string::npos ? 0 : atoi(m.c_str() + slash + 1);
        LOG("[edit] test at frame %llu: %s", (unsigned long long)at, m.c_str());
        const State s = state();
        if (name == "money") set_money(a);
        else if (name == "level") set_level(a);
        else if (name == "hat") set_hat(a);
        else if (name == "trinket") set_trinket(a);
        else if (name == "unlock") unlock_all();
        else if (name == "path" && a < (int)s.parts.size()) choose_path(s.parts[(size_t)a], b);
        else if ((name == "own" || name == "disown") && a < (int)s.abilities.size()) set_ability(s, a, name == "own");
    }
    log_state();
    if (*e == '%') at = strtoull(e + 1, (char**)&e, 10);
    else e = nullptr;
}
}  // namespace

State state() {
    State s;
    const auto v = figures();
    std::lock_guard<std::mutex> lk(g_m);
    for (size_t p = 0; p < v.size(); p++) {
        const portal::Figure& f = *v[p];
        tag::FigureInfo info;
        if (!portal::figure_info(f, info)) { s = {}; s.damaged = true; return s; }
        if (!p) {
            s.name = f.name;
            s.money = info.money;
            s.xp = info.experience;
            s.level = level_of(info.experience);
            s.hat = info.hat;
            s.trinket = info.trinket;
        } else if (s.name != f.name) {
            s.name += std::string(" / ") + f.name;
        }
        Part part;
        part.name = f.name;
        part.key = portal::key(f);
        part.path = info.upgrades & kPathChosen ? (info.upgrades & kSecondPath ? 2 : 1) : 0;
        const auto t = g_texts.find(f.id);
        const Texts* x = t == g_texts.end() ? nullptr : &t->second;
        part.named = x != nullptr;
        for (int i = 0; x && i < 2; i++) { part.path_name[i] = x->path_name[i]; part.path_text[i] = readable(x->path_text[i]); }
        for (const Slot& a : slots(half(f.id), wow_pow(f), part.path)) {
            Ability b;
            if (x && a.text < (int)x->abilities.size()) { b.name = x->abilities[(size_t)a.text].name; b.description = readable(x->abilities[(size_t)a.text].description); }
            b.price = a.cost;
            b.owned = info.upgrades >> a.bit & 1;
            b.path = a.path;
            b.bit = a.bit;
            b.part = (int)p;
            s.abilities.push_back(std::move(b));
        }
        s.parts.push_back(std::move(part));
    }
    s.valid = !v.empty();
    return s;
}
void request(bool on) { std::lock_guard<std::mutex> lk(g_m); g_on = on; }
std::vector<Hat> hats() { std::lock_guard<std::mutex> lk(g_m); return g_hats; }
std::vector<Hat> trinkets() { std::lock_guard<std::mutex> lk(g_m); return g_trinkets; }

void set_money(int money) { edit_first([=](tag::FigureInfo& i) { i.money = (uint16_t)std::clamp(money, 0, kMaxMoney); }); }
void set_level(int level) { edit_first([=](tag::FigureInfo& i) { i.experience = kLevels[std::clamp(level, 1, kMaxLevel) - 1]; }); }
void set_hat(int id) { edit_first([=](tag::FigureInfo& i) { i.hat = (uint8_t)id; }); }
void set_trinket(int id) { edit_first([=](tag::FigureInfo& i) { i.trinket = (uint8_t)id; }); }
void set_ability(const State& s, int index, bool owned) {
    if (index < 0 || index >= (int)s.abilities.size()) return;
    const Ability& a = s.abilities[(size_t)index];
    const auto bit = (uint16_t)(1 << a.bit);
    if (const portal::Figure* f = part_figure(s.parts[(size_t)a.part].key)) {
        keep_health(figures(), false);
        portal::edit_figure(*f, [=](tag::FigureInfo& i) { i.upgrades = (uint16_t)(owned ? i.upgrades | bit : i.upgrades & ~bit); });
    }
}
void unlock_all() {
    keep_health(figures(), false);
    for (const portal::Figure* f : figures()) {
        uint16_t bits = kPathChosen;  // the first path if none is chosen
        for (const Slot& a : slots(half(f->id), wow_pow(*f), 1)) bits |= (uint16_t)(1 << a.bit);
        portal::edit_figure(*f, [=](tag::FigureInfo& i) { i.upgrades |= bits; });
    }
}
void choose_path(const Part& part, int path) {
    if (const portal::Figure* f = part_figure(part.key)) {
        keep_health(figures(), false);
        portal::edit_figure(*f, [=](tag::FigureInfo& i) { i.upgrades = (uint16_t)((i.upgrades & ~kSecondPath) | kPathChosen | (path == 2 ? kSecondPath : 0)); });
    }
}
}  // namespace figure_edit

void figure_edit_frame(Cpu*) {
    using clock = std::chrono::steady_clock;
    static const bool testing = getenv("WWHD_TEST_EDIT") != nullptr;
    static clock::time_point last;
    bool on;
    { std::lock_guard<std::mutex> lk(figure_edit::g_m); on = figure_edit::g_on || testing; }
    if (on && script::ready() && clock::now() - last > std::chrono::milliseconds(500)) {
        last = clock::now();
        figure_edit::read_texts();
        figure_edit::read_outfits();
    }
    if (testing) figure_edit::test();
    figure_edit::work_on_health();
}
