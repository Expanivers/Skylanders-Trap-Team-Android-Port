// Cheats for traps and villains (names and scripts: docs/GAME.md, 5).
//
// Time: while a villain is played, "timer control.timer value" goes down by one a second, and by more when he is hit;
// at 0 he must go back into the trap. The cheat fills it up in every frame, so the game goes on by its own rules (the bar
// stays full, he is ready again at once after a swap). Nothing stays behind when it is switched off.
//
// The right trap: a defeated villain can be captured if the first element of the trap on the portal is his own
// (CaptureSequence.ai, state 6, the only place that asks). When the game waits there with another trap or none, a trap of
// his element is put on the emulated portal. The player's own trap comes back when the capture is over and the game has
// written the trap; if there was none before, the new one stays. The game only sees traps being changed.
//
// No villain gets lost: a trap keeps those it held before among its others, but it can only play one. So the choice is:
// one that has this very villain already, else an empty one the player has used, else one that was never used,
// and only if all are full the one with the fewest (the log says so).
//
// The villain for a quest: every villain has one, at a figure in some level that asks for him; he evolves by it. All these
// figures ask alike ('Villain - Quest - Check State'): is he in the trap on the portal? Then the script itself puts him into the
// game ('Villain - Force Player to be Ally') and holds him there. So it is enough that his trap is on the portal when the
// player answers the prompt: near such a figure it is put there. Which trap: one he is in; else one that he was in before;
// else, if the save says that he was caught, one of his element as above. A villain that had to make room goes back into
// his trap afterwards (the other one stays among its others, evolved or not).
//
// <save dir>/portal/villain_original.txt: first line the tag image's name of the trap that is to come back ("-": none), then a
// line "<number>|<tag image>" for every trap whose villain is to go back in. It exists only while there is something to
// put back; if it is still there at the start, the game ended in between: active.txt gets the trap back, the traps their villains.
//
// Test aid: WWHD_VILLAIN_TEST=<game frame>:<what>[,...] with what: time0, time1, trap0, trap1, quest0, quest1, show
#include "villain_cheat.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "../overlay/lang.h"
#include "../runtime.h"
#include "../savestate.h"
#include "portal.h"
#include "script.h"

namespace {
bool env_on(const char* name) {
    const char* e = getenv(name);
    return e && *e && *e != '0';
}
std::atomic<bool> g_time{env_on("WWHD_CHEAT_VILLAIN_TIME")}, g_trap{env_on("WWHD_CHEAT_VILLAIN_TRAP")}, g_quest{env_on("WWHD_CHEAT_VILLAIN_QUEST")};

double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ---- time ----
void refill() {
    const script::Obj controls = script::global("trap object controls"), value = script::path(controls, "timer control.timer value");
    const double most = script::number(script::path(controls, "cur villain def.timer - base amount"));
    if (value && most > 0 && script::number(value) < most) script::set_number(value, most);
}

// ---- the capture ----
constexpr int kWaitsForTrap = 6;
struct Capture {
    bool on = false;
    int state = 0, element = -1;
    int villain = 0;  // 1..46
    std::string name;
};
Capture capture() {
    Capture v;
    if (!script::follow(script::path("trapping data.defeat data.defeated actor"))) return v;
    v.on = true;
    const script::Obj s = script::path("capture sequence controls.capture sequence data");
    v.state = (int)script::number(script::field(s, "state"));
    const script::Obj m = script::follow(script::path(s, "capturable data.monster definition"));
    v.element = (int)script::number(script::field(m, "element"), -1);
    v.villain = (int)script::number(script::field(m, "storage id"));
    v.name = script::text(script::field(m, "name"));
    return v;
}
// the element of the trap as the game sees it; -1: none there, or not read yet
int trap_element() {
    return (int)script::number(script::item(script::path("trap object controls.trap toy data.elements"), 0), -1);
}

enum Why { kCapture, kQuest };
struct Substitute {
    bool on = false;
    uint32_t original = 0, standing = 0;  // portal::key; original 0: there was none
    Why why = kCapture;
    int villain = 0;  // the quest's, 1..46
    bool played = false;  // a villain was being played when the first trap stepped in
} g_sub;
struct Inside { uint32_t trap; uint16_t villain; };  // who is to go back into a trap
std::vector<Inside> g_inside;
// A trap that comes onto the portal sends its villain into the game at once. When the player's own trap comes back and he
// was playing his Skylander before, ZL is pressed for him as soon as the villain is there.
double g_home = 0;    // until when to look for that; 0: no
bool g_left = false;  // the villain who stood in is gone: whoever comes now is the one
std::atomic<bool> g_press{false};
double g_waiting = 0;  // since when the game waits with the wrong trap; 0: it does not
double g_over = 0;     // since when the capture is over
bool g_done = false;   // nothing more to do in this capture

std::string file(const char* name) { return config::save_dir + "/portal/" + name; }
constexpr const char* kBackup = "villain_original.txt";
constexpr const char* kNone = "-";
std::string sky(const portal::Figure& f) { return std::filesystem::path(portal::file_of(f)).filename().string(); }
const portal::Figure* figure(uint32_t key) { return key ? portal::find((uint16_t)(key >> 16), (uint16_t)key) : nullptr; }
std::string title(uint32_t key) {
    const portal::Figure* f = figure(key);
    return f ? f->name : "no trap";
}
void remove_backup() {
    std::error_code ec;
    std::filesystem::remove(file(kBackup), ec);
}
// as g_sub and g_inside are; original only counts while g_sub.on
bool write_backup() {
    if (!g_sub.on && g_inside.empty()) { remove_backup(); return true; }
    const portal::Figure* f = figure(g_sub.original);
    FILE* h = fopen(file(kBackup).c_str(), "wb");
    if (!h) return false;
    bool good = fprintf(h, "%s\n", g_sub.on && f ? sky(*f).c_str() : kNone) > 0;
    for (const Inside& i : g_inside)
        if (const portal::Figure* t = figure(i.trap)) good &= fprintf(h, "%d|%s\n", i.villain, sky(*t).c_str()) > 0;
    return fclose(h) == 0 && good;
}
uint32_t standing_trap() {
    for (const portal::Placed& p : portal::placed())
        if (tag::is_trap(p.id)) return portal::key(p.id, p.variant);
    return 0;
}

// ---- a line on the screen for some seconds
std::mutex g_m;
std::string g_message;
double g_message_time = 0;
void tell(const std::string& text) {
    std::lock_guard<std::mutex> lk(g_m);
    g_message = text;
    g_message_time = now();
}

// a bit of the save slot (docs/GAME.md, 7)
bool saved(const char* what, int index) {
    const script::Obj p = script::field(script::global("console save params"), what);
    if (!p || index < 0 || index >= script::number(script::field(p, "fields total"))) return false;
    const int bit = (int)script::number(script::field(p, "bit index")) + index;
    const script::Obj o = script::item(script::path("console save params.save val set"), bit / 32);
    return script::is_number(o) && (ld32(o + 0x20) >> (bit % 32) & 1);
}

const portal::Figure* choose(int element, uint16_t villain) {
    const portal::Figure* best = nullptr;
    int best_rank = 99;
    std::string held;
    for (const portal::Figure& f : portal::catalog()) {
        if (f.kind != portal::kTrap || f.id != 210 + element) continue;
        tag::TrapInfo info;
        std::error_code ec;
        const bool used = std::filesystem::exists(portal::file_of(f), ec), good = portal::trap_info(f, info);
        if (used && !good) continue;  // a damaged file is not touched
        int others = 0;
        for (size_t i = 1; i < info.villains.size(); i++) others += info.villains[i].id != 0;
        const uint16_t inside = info.villains[0].id;
        const int rank = inside == villain && villain ? 0 : !inside ? (used ? 1 : 2) : 3 + others;
        if (rank >= best_rank) continue;
        best = &f;
        best_rank = rank;
        const portal::VillainName* v = inside ? portal::villain(inside) : nullptr;
        held = v ? v->name : "";
    }
    if (best && best_rank >= 3)
        LOG("[villain] every trap of this element is taken: '%s' is used, %s moves behind the new villain in it", best->name, held.c_str());
    return best;
}

bool played() { return script::number("trap object controls.timer control.timer depleting") > 0; }

void forget(const char* why) {
    LOG("[villain] %s", why);
    g_sub = {};
    write_backup();
}
void restore(const char* why) {
    const portal::Figure* f = figure(g_sub.original);
    if (!f) return forget((std::string(why) + ": there was no trap before, '" + title(g_sub.standing) + "' stays").c_str());
    if (g_sub.original != g_sub.standing) {
        LOG("[villain] %s: '%s' comes back", why, f->name);
        portal::place({f}, false);
    }
    if (!g_sub.played) {  // also if only the villain inside changes back (put_inside_back)
        g_home = now() + 30;
        g_left = false;
    }
    g_sub = {};
    write_backup();
}
// f comes onto the portal; villain: whom it must have inside (0: as it is). False: nothing was changed
bool step_in(const portal::Figure* f, uint16_t villain, Why why) {
    const Substitute old = g_sub;
    const std::vector<Inside> old_inside = g_inside;
    const uint32_t standing = standing_trap(), key = portal::key(*f);
    if (!g_sub.on) {
        g_sub.original = standing;
        g_sub.played = played();
    }
    g_sub.on = true;
    g_sub.standing = key;
    g_sub.why = why;
    g_sub.villain = why == kQuest ? villain - 1000 : 0;
    tag::TrapInfo info;
    const bool swap = villain && (!portal::trap_info(*f, info) || info.villains[0].id != villain);
    if (swap && info.villains[0].id) {
        bool known = false;
        for (const Inside& i : g_inside) known |= i.trap == key;  // the first one is the player's own
        if (!known) g_inside.push_back({key, info.villains[0].id});
    }
    if (!write_backup() || (swap && !portal::set_villain(*f, villain))) {
        g_sub = old;
        g_inside = old_inside;
        write_backup();
        return false;
    }
    if (key != standing) portal::place({f}, false);
    return true;
}
// the villains that had to make room; a trap that stands in for another one waits until it is off the portal
void put_inside_back() {
    if (g_inside.empty() || g_sub.on || portal::writing()) return;
    const Inside i = g_inside.front();
    const portal::Figure* f = figure(i.trap);
    tag::TrapInfo info;
    if (f && portal::trap_info(*f, info) && info.villains[0].id != i.villain) {
        const portal::VillainName* v = portal::villain(i.villain);
        const bool good = portal::set_villain(*f, i.villain);
        LOG("[villain] %s is in '%s' again: %d", v ? v->name : "?", f->name, good);
        if (!good) return;
    }
    g_inside.erase(g_inside.begin());
    write_backup();
}

// Nothing of the capture or the quest goes on any more, the game shows no trap and has written the tag.
bool calm() {
    return !script::follow(script::path("trapping data.villain just captured data")) && !script::cutscene() &&
           !script::count(script::path("trap object controls.trap tag data.save requests")) && !portal::writing();
}

void step_capture(const Capture& c) {
    const double t = now();
    if (!g_trap.load(std::memory_order_relaxed) || g_done || !c.on || c.state != kWaitsForTrap || c.element < 0 || c.element > 10 || trap_element() == c.element) {
        g_waiting = 0;
        return;
    }
    if (!g_waiting) g_waiting = t;
    if (t < g_waiting + 1.5) return;  // the player's own may be on its way
    g_waiting = 0;
    g_done = true;  // one try
    const uint32_t before = standing_trap();
    const portal::Figure* f = choose(c.element, (uint16_t)(c.villain ? 1000 + c.villain : 0));
    if (!f || portal::key(*f) == before) LOG("[villain] nothing changed: no trap for element %d", c.element);
    else if (!step_in(f, 0, kCapture)) LOG("[villain] nothing changed: cannot write %s", file(kBackup).c_str());
    else {
        g_over = 0;
        LOG("[villain] '%s' steps in for %s (%s)", f->name, c.name.c_str(), title(before).c_str());
    }
}

// ---- the quests: the scripts with 'Villain - Force Player to be Ally', whom they ask for, and how near the player must be
struct Giver { const char* script; uint8_t villain, range; const char* speaker = nullptr; };  // speaker: a local variable, else the actor itself
constexpr Giver kGivers[] = {
    {"Quest_Bird_Cage_Mabu.ai", 12, 28}, {"Quest_Plant_Chompie_new.ai", 32, 32}, {"Quest_Baratone_Brawler.ai", 11, 28}, {"MortarMech_Quest_Giver.ai", 41, 28},
    {"Quest_GoldenQueen.ai", 7, 28}, {"302_Magnetic_Chompy_Quest.ai", 38, 35}, {"Tessa.ai", 39, 28}, {"303_Quest_Willikin.ai", 33, 25},
    {"DOTA_IGCController.ai", 15, 25}, {"Quest_Refridgerator_guy.ai", 4, 32}, {"Quest_Pirate_Trus.ai", 31, 28}, {"Quest_Chongo.ai", 42, 28},
    {"305_Quest_Pirate_Table.ai", 34, 45}, {"305_Quest_Insomniac.ai", 8, 32}, {"305_Quest_Music.ai", 13, 28}, {"Quest_Junior_Chef.ai", 23, 28},
    {"Quest_Chompie_Mage.ai", 1, 28}, {"Quest_Wilikin_Dioramas.ai", 2, 28}, {"Temp_Event.ai", 2, 35}, {"Quest_Biggest_Fans.ai", 14, 28},
    {"Quest_Case.ai", 5, 32}, {"Level_309_Quest_Throne.ai", 40, 27}, {"Level_309_Quest_pizzaNPC.ai", 22, 27}, {"310_npc_challenge_quest_01.ai", 16, 36},
    {"310_capture_quest_giver_01.ai", 18, 26}, {"311s_Quest_Challenge_NPC.ai", 46, 28}, {"Quest_Ice_Cream.ai", 24, 28}, {"311s_Quest_Challenge_NPC_2.ai", 27, 20},
    {"312_Quest_TessaWhiskers2.ai", 44, 60, "Tessa"}, {"312_Quest_NPC.ai", 36, 25}, {"Quest_Mags_Baloon.ai", 9, 25}, {"314_Quest_NatureHeavy.ai", 35, 35},
    {"316_Quest_Cave_In.ai", 30, 32}, {"316_NPC_Molekin_SV_House.ai", 20, 32}, {"316_NPC_Quest_Radio.ai", 19, 25}, {"318_QuestNPC_2.ai", 17, 40},
    {"318_WillikinBarrier.ai", 21, 24}, {"318_QuestNPC.ai", 21, 32}, {"Quest_DigUpSomething.ai", 37, 32}, {"Quest_CL_FindCali.ai", 43, 28},
    {"320_Quest_Challenge_NPC.ai", 6, 16}, {"325_QUEST_lobber.ai", 25, 30}, {"325_QUEST_tank.ai", 28, 28}, {"Quest_Trouble_Green_Fuzzies.ai", 3, 28},
    {"Kaos_XP_Brute.ai", 45, 19}, {"327_QuestGiver1.ai", 26, 19}, {"NPC_Hatterson.ai", 29, 28}, {"NPC_Blobbers.ai", 10, 35},
};

// how far a player is from the figure, in feet as in the scripts; a large number: there is none
float distance(const Giver& g) {
    float best = 1e9f;
    for (script::Obj a : script::actors(g.script)) {
        if (g.speaker) a = script::follow(script::local(a, g.speaker));
        float at[3], p[3];
        if (!a || script::state(a) > script::kActive || !script::position(a, at)) continue;
        for (int i = 0; i < script::players(); i++) {
            if (!script::position(script::player_actor(i), p)) continue;
            const float x = at[0] - p[0], y = at[1] - p[1], z = at[2] - p[2];
            best = std::min(best, std::sqrt(x * x + y * y + z * z) / script::kFoot);
        }
    }
    return best;
}
script::Obj monster(int villain) {
    const script::Obj all = script::path("monster data.monster definitions");
    for (int i = 0; i < script::count(all); i++) {
        const script::Obj m = script::follow(script::item(all, i));
        if ((int)script::number(script::field(m, "storage id")) == villain) return m;
    }
    return 0;
}
bool quest_done(int villain) {
    const script::Obj q = script::follow(script::field(monster(villain), "quest"));
    return q && saved("collection - criminals - quests completed", (int)script::number(script::field(q, "index"), -1));
}
bool held() { return script::number("portal player interface.operation params.lock ally tagged in or out") > 0; }  // the quest goes on

// the trap that has him inside, or else among its others
const portal::Figure* trap_of(uint16_t villain) {
    const portal::Figure *among = nullptr;
    const uint32_t standing = standing_trap();
    const portal::Figure* inside = nullptr;
    for (const portal::Figure& f : portal::catalog()) {
        tag::TrapInfo info;
        if (f.kind != portal::kTrap || !portal::trap_info(f, info)) continue;
        for (size_t i = 0; i < info.villains.size(); i++) {
            if (info.villains[i].id != villain) continue;
            const portal::Figure*& found = i ? among : inside;
            if (!found || portal::key(f) == standing) found = &f;
        }
    }
    return inside ? inside : among;
}
bool full(const portal::Figure& f) {  // one more villain would push the oldest one out
    tag::TrapInfo info;
    if (!portal::trap_info(f, info)) return false;
    for (const tag::Villain& v : info.villains) if (!v.id) return false;
    return true;
}

void step_quest(const Capture& c) {
    static const Giver* here = nullptr;  // the figure the player is at; one try for each visit
    static bool tried = false;
    static double since = 0;
    const double t = now();
    if (!g_quest.load(std::memory_order_relaxed)) { here = nullptr; return; }
    if (here && distance(*here) > here->range + 30.0f) here = nullptr;
    if (!here) {
        for (const Giver& g : kGivers)
            if (distance(g) <= g.range + 8.0f) { here = &g; tried = false; since = t; break; }
        if (!here) return;
    }
    if (tried) return;
    if (c.on || script::cutscene() || held() || portal::writing() || (g_sub.on && g_sub.why == kCapture)) { since = t; return; }
    if (t < since + 0.4) return;
    tried = true;
    const uint16_t id = (uint16_t)(1000 + here->villain);
    const portal::VillainName* v = portal::villain(id);
    if (!v) return;
    if (quest_done(here->villain)) { LOG("[villain] quest of %s: done already", v->name); return; }
    const uint32_t before = standing_trap();
    const portal::Figure* f = trap_of(id);
    tag::TrapInfo info;
    if (f && portal::key(*f) == before && portal::trap_info(*f, info) && info.villains[0].id == id) {
        LOG("[villain] quest of %s: he is on the portal", v->name);
        return;
    }
    if (!f) {
        const script::Obj m = monster(here->villain);
        if (!saved("collection - criminals - trapped", (int)script::number(script::field(m, "savegame index"), -1))) {
            LOG("[villain] quest of %s: he was never caught, nothing changes", v->name);
            tell(std::string(v->name) + lang::tr(" wird hier gebraucht, ist aber noch nicht gefangen.", " is needed here, but has not been caught yet."));
            return;
        }
        f = choose((int)script::number(script::field(m, "element"), -1), id);
        if (!f || full(*f)) {
            LOG("[villain] quest of %s: no trap has room for him, nothing changes", v->name);
            tell(std::string(v->name) + lang::tr(" wird hier gebraucht, aber keine Falle hat Platz.", " is needed here, but no trap has room."));
            return;
        }
        LOG("[villain] quest of %s: caught, but in no trap; '%s' gets him", v->name, f->name);
    }
    if (!step_in(f, id, kQuest)) { LOG("[villain] quest of %s: '%s' could not be changed", v->name, f->name); return; }
    g_over = 0;
    LOG("[villain] quest of %s: '%s' steps in (%s)", v->name, f->name, title(before).c_str());
    tell(std::string(v->name) + lang::tr(" springt ein: ", " steps in: ") + f->name);
}

void step_home() {
    static double since = 0;
    const double t = now();
    const bool villain = played() && !script::cutscene() && !g_sub.on;
    if (!g_left) {
        g_left = !played();
        since = 0;
        if (t > g_home) g_home = 0;
        return;
    }
    if (!villain) {
        g_press = false;
        if (since || t > g_home) g_home = 0;  // back, or he never came
        since = 0;
        return;
    }
    if (!since) { since = t; LOG("[villain] the player's Skylander comes back"); }
    const double at = t - since;  // a press after a second, again every 1.5 s if he stays
    g_press = at > 1 && std::fmod(at - 1, 1.5) < 0.15;
    if (at > 8) { g_home = 0; g_press = false; }
}

void step() {
    const Capture c = capture();
    const double t = now();
    static int told = -1;
    if (c.on && c.state != told) LOG("[villain] capture of %s (element %d): state %d, trap on the portal has element %d", c.name.c_str(), c.element, c.state, trap_element());
    if (!c.on && told >= 0) LOG("[villain] capture over, last result %g (1 trapped, 2 vault)", script::number("trapping data.last defeat result"));
    told = c.on ? c.state : -1;
    if (!c.on) g_done = false;

    if (g_sub.on && !portal::writing() && standing_trap() != g_sub.standing) {
        forget("the trap was changed by hand, nothing comes back");
        g_done = true;
    }
    if (g_sub.on && !c.on) {
        double wait = 4;
        bool over = calm();
        const char* why = "after the capture";
        if (g_sub.why == kQuest) {
            const bool done = quest_done(g_sub.villain);
            bool near = false;
            for (const Giver& g : kGivers) near |= g.villain == g_sub.villain && distance(g) <= g.range + 60.0f;
            over &= !held() && (done || (!near && !played()));
            wait = done ? 5 : 8;
            why = done ? "after the quest" : "the player has left the quest";
        }
        if (!over) g_over = 0;
        else if (!g_over) g_over = t;
        else if (t > g_over + wait) { g_over = 0; restore(why); }
    } else {
        g_over = 0;
    }
    step_capture(c);
    static double last = 0;
    if (t > last + 0.1) { last = t; step_quest(c); }
    put_inside_back();
    if (g_home) step_home();
}

void test() {
    struct Step { unsigned long long at; char what[16]; };
    static std::vector<Step> steps = [] {
        std::vector<Step> v;
        Step s{};
        int n;
        for (const char* e = getenv("WWHD_VILLAIN_TEST"); e && sscanf(e, "%llu:%15[a-z0-9]%n", &s.at, s.what, &n) == 2;) {
            v.push_back(s);
            e += n;
            if (*e++ != ',') break;
        }
        return v;
    }();
    static unsigned long long frame = 0;
    frame++;
    if (steps.empty() || frame < steps.front().at) return;
    const Step s = steps.front();
    steps.erase(steps.begin());
    if (!strncmp(s.what, "time", 4)) villain_cheat::set_time_enabled(s.what[4] == '1');
    if (!strncmp(s.what, "trap", 4)) villain_cheat::set_trap_enabled(s.what[4] == '1');
    if (!strncmp(s.what, "quest", 5)) villain_cheat::set_quest_enabled(s.what[5] == '1');
    LOG("[villain] test %s at %llu: played '%s', trap element %d with '%s', time %.1f of %g, depleting %g", s.what, frame, script::name(script::player_actor(0)).c_str(),
        trap_element(), script::text(script::path("trap object controls.active monster def.name")).c_str(), script::number("trap object controls.timer control.timer value"),
        script::number("trap object controls.cur villain def.timer - base amount"), script::number("trap object controls.timer control.timer depleting"));
}

// the game ended while another trap stood in: the player's own goes back into the list of what stands on the portal
void restore_file() {
    FILE* h = fopen(file(kBackup).c_str(), "rb");
    if (!h) return;
    char line[256] = {};
    if (fgets(line, sizeof line, h)) line[strcspn(line, "\r\n")] = 0;
    for (char l[256]; fgets(l, sizeof l, h);) {
        l[strcspn(l, "\r\n")] = 0;
        const char* name = strchr(l, '|');
        for (const portal::Figure& f : portal::catalog())
            if (name && f.kind == portal::kTrap && sky(f) == name + 1 && portal::villain((uint16_t)atoi(l))) g_inside.push_back({portal::key(f), (uint16_t)atoi(l)});
    }
    fclose(h);
    std::error_code ec;
    if (*line && strcmp(line, kNone) && std::filesystem::exists(file(line), ec)) {
        std::vector<std::string> lines;
        if (FILE* a = fopen(file("active.txt").c_str(), "rb")) {
            char l[256];
            while (fgets(l, sizeof l, a)) {
                l[strcspn(l, "\r\n")] = 0;
                bool trap = false;
                for (const portal::Figure& f : portal::catalog()) trap |= f.kind == portal::kTrap && sky(f) == l;
                if (*l && !trap) lines.push_back(l);
            }
            fclose(a);
        }
        lines.push_back(line);
        if (FILE* a = fopen(file("active.txt").c_str(), "wb")) {
            for (const std::string& l : lines) fprintf(a, "%s\n", l.c_str());
            fclose(a);
            LOG("[villain] the game ended while another trap stood in: '%s' is back on the portal", line);
        }
    }
    write_backup();  // the villains follow when the game runs
}
}  // namespace

namespace villain_cheat {
bool time_enabled() { return g_time.load(std::memory_order_relaxed); }
void set_time_enabled(bool on) {
    if (g_time.exchange(on) != on) LOG("[villain] endless time %s", on ? "on" : "off");
}
bool trap_enabled() { return g_trap.load(std::memory_order_relaxed); }
void set_trap_enabled(bool on) {
    if (g_trap.exchange(on) != on) LOG("[villain] the right trap steps in: %s", on ? "on" : "off");
}
bool quest_enabled() { return g_quest.load(std::memory_order_relaxed); }
void set_quest_enabled(bool on) {
    if (g_quest.exchange(on) != on) LOG("[villain] the villain for a quest steps in: %s", on ? "on" : "off");
}
bool swap_back() { return g_press.load(std::memory_order_relaxed); }
std::string message() {
    std::lock_guard<std::mutex> lk(g_m);
    return g_message.empty() || now() - g_message_time > 6 ? "" : g_message;
}

// called while the guest is frozen
void ss_save(ss::Writer& w) {
    w.u8(g_sub.on);
    w.u32(g_sub.original);
    w.u32(g_sub.standing);
    w.u8((uint8_t)(g_sub.why | (g_sub.played ? 2 : 0)));
    w.u8((uint8_t)g_sub.villain);
    w.u32((uint32_t)g_inside.size());
    for (const Inside& i : g_inside) { w.u32(i.trap); w.u32(i.villain); }
}
void ss_reset() {
    script::invalidate();  // every loaded state comes through here
    g_sub = {};
    g_inside.clear();
    g_waiting = g_over = g_home = 0;
    g_press = g_done = false;
    remove_backup();
}
void ss_load(ss::Reader& r) {
    Substitute s;
    s.on = r.u8() != 0;
    s.original = r.u32();
    s.standing = r.u32();
    std::vector<Inside> inside;
    if (r.ok && !r.at_end()) {  // states of an older version end here
        const uint8_t bits = r.u8();
        s.why = bits & 1 ? kQuest : kCapture;
        s.played = bits & 2;
        s.villain = r.u8();
        for (uint32_t n = std::min<uint32_t>(r.u32(), 64); n && r.ok; n--) {
            Inside i{r.u32(), 0};
            i.villain = (uint16_t)r.u32();
            if (figure(i.trap) && portal::villain(i.villain)) inside.push_back(i);
        }
    }
    ss_reset();
    if (!r.ok) return;
    if (s.on && figure(s.standing)) g_sub = s;
    g_inside = inside;
    write_backup();
}
}  // namespace villain_cheat

void villain_cheat_init() {
    restore_file();
    if (g_time) LOG("[villain] endless time on");
    if (g_trap) LOG("[villain] the right trap steps in: on");
    if (g_quest) LOG("[villain] the villain for a quest steps in: on");
}

void villain_cheat_frame(Cpu*) {
    if (g_time.load(std::memory_order_relaxed)) refill();
    static const bool test_on = getenv("WWHD_VILLAIN_TEST") != nullptr;
    if (g_trap.load(std::memory_order_relaxed) || g_quest.load(std::memory_order_relaxed) || g_sub.on || !g_inside.empty() || g_home || test_on) step();
    test();
}
