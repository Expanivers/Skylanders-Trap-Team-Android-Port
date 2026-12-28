// Cheat: elemental gates open for any Skylander (docs/GAME.md, 6).
//
// Every gate runs Elemental_Gate_Base_2014.ai. Once a second the script looks for a player's figure that has the gate's
// element and is a Trap Master, and writes the distance to it into its own variable "ELEMENTAL RANGE" (1000: none). At 20
// or less it opens by itself: effects, the entry in the save game, everything. With the cheat the distance of any figure
// is written there.
#include "gate_cheat.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "../runtime.h"
#include "script.h"

namespace {
bool env_on(const char* name) {
    const char* e = getenv(name);
    return e && *e && *e != '0';
}
std::atomic<bool> g_on{env_on("WWHD_CHEAT_GATES")};
constexpr float kReach = 20;  // the script's own distance, in feet

void open_gates() {
    static script::Obj told = 0;
    for (const script::Obj gate : script::actors("Elemental_Gate_Base_2014.ai")) {
        if (script::state(gate) > script::kActive) continue;
        const script::Obj range = script::local(gate, "ELEMENTAL RANGE");
        float g[3], p[3];
        if (!range || !script::position(gate, g)) continue;
        for (int i = 0; i < script::players(); i++) {
            if (!script::position(script::player_actor(i), p)) continue;
            const float d = std::sqrt((g[0] - p[0]) * (g[0] - p[0]) + (g[1] - p[1]) * (g[1] - p[1]) + (g[2] - p[2]) * (g[2] - p[2])) / script::kFoot;
            if (d > kReach || script::number(range) <= d) continue;
            if (told != gate) LOG("[gate] '%s', element %d: distance %.1f told to its script (it had %g)", script::name(gate).c_str(), script::id(gate), d, script::number(range));
            told = gate;
            script::set_number(range, d);
        }
    }
}

void test_aids() {
    static unsigned long long frame = 0;
    frame++;
    static const char* warp = getenv("WWHD_TEST_WARP");
    static const int every = getenv("WWHD_TEST_POS") ? atoi(getenv("WWHD_TEST_POS")) : 0;
    const script::Obj a = warp || every ? script::player_actor(0) : 0;
    float p[3];
    if (!script::position(a, p)) return;
    unsigned long long at = 0;
    float to[3];
    if (warp && sscanf(warp, "%llu:%f,%f,%f", &at, &to[0], &to[1], &to[2]) == 4 && frame >= at) {
        script::set_position(a, to);
        LOG("[gate] test: player moved to %.1f %.1f %.1f", to[0], to[1], to[2]);
        while (*warp && *warp != '%') warp++;
        if (*warp) warp++;
        else warp = nullptr;
    }
    if (every && frame % every == 0) LOG("[gate] test: frame %llu '%s' at %.1f %.1f %.1f", frame, script::name(a).c_str(), p[0], p[1], p[2]);
}
}  // namespace

namespace gate_cheat {
bool enabled() { return g_on.load(std::memory_order_relaxed); }
void set_enabled(bool on) {
    if (g_on.exchange(on) != on) LOG("[gate] cheat %s", on ? "on" : "off");
}
}  // namespace gate_cheat

void gate_cheat_init() {
    if (g_on) LOG("[gate] cheat on");
}
void gate_cheat_frame(Cpu*) {
    if (g_on.load(std::memory_order_relaxed)) open_gates();
    test_aids();
}
