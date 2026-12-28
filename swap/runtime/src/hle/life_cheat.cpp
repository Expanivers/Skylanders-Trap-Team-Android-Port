// Cheats: no damage for the figures that are being played, and exhausted figures back on their feet (docs/GAME.md, 4).
//
// Damage: every hit ends in Combat.ai, "hp = hp - damage", which leaves out a creature whose "invulnerable" is above 0.
// The game uses that itself in cutscenes and while figures change, and takes it back afterwards; so it is set again in
// every frame. It belongs to whoever is played now: the Skylander, or the villain out of a trap.
//
// A villain does not lose health but playing time when he is hit (PortalObject_SoulCage.ai, 5 s for 100 points): a loss
// that is more than the time that went by is given back.
//
// Exhausted: for every figure used since the level began the game keeps a record in "portal tag interface.tag stored
// data": "data" is its health, 0 when it was knocked out. It also stands in the set "defeated".
//
// Test aids: WWHD_CHEAT_LIFE=1; WWHD_LIFE_TEST=<game frame>:<what>[,...] with what: on, off, revive, show, hp<n>
#include "life_cheat.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../runtime.h"
#include "portal.h"
#include "script.h"

namespace {
bool env_on(const char* name) {
    const char* e = getenv(name);
    return e && *e && *e != '0';
}
std::atomic<bool> g_on{env_on("WWHD_CHEAT_LIFE")};
std::atomic<bool> g_ask{false};
std::atomic<int> g_revived{-2};
bool g_was_on = false;

constexpr uint32_t kRemoveAll = 0x022025AC;  // Core::igObjectList::removeAll(this)

script::Obj creature(int player) { return script::follow(script::path(script::player(player), "minion data.creature info")); }

void invincible_frame() {
    const bool on = g_on.load(std::memory_order_relaxed);
    if (!on && !g_was_on) return;
    // switching off in a cutscene: the game takes the value back itself at the end of it
    if (!on && script::cutscene()) { g_was_on = false; return; }
    for (int i = 0; i < script::players(); i++)
        if (const script::Obj v = script::field(creature(i), "invulnerable"))
            if (!on || script::number(v) < 1) script::set_number(v, on ? 1 : 0);
    g_was_on = on;
    static double last = -1;
    const script::Obj control = script::path("trap object controls.timer control"), time = script::field(control, "timer value");
    const bool villain = on && time && script::number(script::field(control, "timer depleting")) > 0;
    const double left = villain ? script::number(time) : -1;
    if (villain && last >= 0 && left < last - 0.25) script::set_number(time, last - 0.03);
    last = villain ? script::number(time) : -1;
}

// The game looks at a figure again only when it comes to the portal anew. One that lies there exhausted is taken off
// first: while it leaves, the game writes its health into the record once more, unless it stands in "defeated". Only then
// are the records filled up, and it is put back.
std::vector<const portal::Figure*> g_back;
int g_waiting = 0;  // frames since the figures were taken off; 0: nothing to do

// f(record, id, most) for every exhausted figure; how many there are
template <class F> int exhausted(F f) {
    const script::Obj records = script::path("portal tag interface.tag stored data");
    int n = 0;
    for (int i = 0; i < script::count(records); i++) {
        const script::Obj r = script::item(records, i);
        const uint16_t id = (uint16_t)script::number(script::field(r, "prodid"));
        const double most = script::number(script::field(r, "data max"));
        if (portal::is_accessory(id) || most <= 0 || script::number(script::field(r, "data"), 1) > 0) continue;
        f(r, id, most);
        n++;
    }
    return n;
}

int revive() {
    if (!script::count(script::path("portal tag interface.tag stored data")) || g_waiting) return g_waiting ? (int)g_revived : -1;
    std::vector<uint16_t> ids;
    const int n = exhausted([&](script::Obj, uint16_t id, double) { ids.push_back(id); });
    g_back.clear();
    for (const portal::Placed& p : portal::placed()) {
        bool lies = false;
        for (uint16_t id : ids) lies |= id == p.id;
        const portal::Figure* f = lies ? portal::find(p.id, p.variant) : nullptr;
        if (!f) continue;
        g_back.push_back(f);
        portal::remove(p.slot);
    }
    if (n) g_waiting = 1;
    LOG("[life] %d figures are exhausted, %d of them on the portal", n, (int)g_back.size());
    return n;
}

void finish_revive(Cpu* c) {
    if (!g_waiting) return;
    const script::Obj defeated = script::follow(script::path("portal tag interface.defeated"));
    g_waiting++;
    // the game takes a figure out of "defeated" when it has left the portal
    if (!g_back.empty() && (g_waiting < 45 || (script::count(defeated) && g_waiting < 200))) return;
    const int n = exhausted([](script::Obj r, uint16_t, double most) { script::set_number(script::field(r, "data"), most); });
    if (script::count(defeated)) guest_call(c, kRemoveAll, {ld32(defeated + 0x18)});
    LOG("[life] %d figures are fit again after %d frames", n, g_waiting);
    if (!g_back.empty()) portal::place(g_back, false);
    g_back.clear();
    g_waiting = 0;
}

void test() {
    struct Step { unsigned long long at; char what[16]; };
    static std::vector<Step> steps = [] {
        std::vector<Step> v;
        Step s{};
        int n;
        for (const char* e = getenv("WWHD_LIFE_TEST"); e && sscanf(e, "%llu:%15[a-z0-9]%n", &s.at, s.what, &n) == 2;) {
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
    int points = 0;
    if (!strcmp(s.what, "on")) g_on = true;
    else if (!strcmp(s.what, "off")) g_on = false;
    else if (!strcmp(s.what, "revive")) g_ask = true;
    else if (sscanf(s.what, "hp%d", &points) == 1) script::set_number(script::field(creature(0), "hp"), points);
    const script::Obj info = creature(0), records = script::path("portal tag interface.tag stored data");
    LOG("[life] test %s: '%s' health %g of %g, invulnerable %g, defeated %d", s.what, script::name(script::player_actor(0)).c_str(),
        script::number(script::field(info, "hp"), -1), script::number(script::path(info, "character parameters.hp max"), -1),
        script::number(script::field(info, "invulnerable"), -1), script::count(script::path("portal tag interface.defeated")));
    for (int i = 0; i < script::count(records); i++) {
        const script::Obj r = script::item(records, i);
        LOG("[life]   id %g: %g of %g", script::number(script::field(r, "prodid")), script::number(script::field(r, "data")), script::number(script::field(r, "data max")));
    }
}
}  // namespace

namespace life_cheat {
bool invincible() { return g_on; }
void set_invincible(bool v) {
    if (g_on.exchange(v) != v) LOG("[life] invincible %s", v ? "on" : "off");
}
void revive_all() { g_ask = true; }
int revived() { return g_revived; }
}  // namespace life_cheat

void life_cheat_init() {
    if (g_on) LOG("[life] invincible on");
}

void life_cheat_frame(Cpu* c) {
    invincible_frame();
    if (g_ask.exchange(false)) g_revived = revive();
    finish_revive(c);
    test();
}
