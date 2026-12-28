// Skipping of conversations, cutscenes and films, always through the game's own skip (docs/GAME.md, 6).
//
// The scripts take X ("action 4") for all of them, each under its own conditions:
//   speech window (Dialogue_UI.ai): its text is "skippable" and it is not closing yet (state below 10)
//   old cutscenes (CutsceneSystem.ai, "cs state data"): "skip state" is 0; -1 forbids it
//   new cutscenes ("current cs"): the definition is "skippable"
//   films (Movies.ai): "movie playing", if the film allows it
// So X is pressed for the player, and only while one of these is there and no menu is open: X does nothing else then.
// Yes/no questions, shops and menus are answered with A and stay.
//
// WWHD_AUTO_SKIP=1       skip everything by itself
// WWHD_TEST_SKIP=<frame> calls skip() at that game frame, or at the first later one with something to skip
#include "dialog_skip.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <string>

#include "../runtime.h"
#include "script.h"

namespace {
bool env_on(const char* name) {
    const char* e = getenv(name);
    return e && *e && *e != '0';
}
std::atomic<bool> g_auto{env_on("WWHD_AUTO_SKIP")}, g_active{false}, g_request{false};
std::atomic<int64_t> g_asked{0};
int64_t now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

const char* skippable() {  // what is there, or null
    if (script::count(script::path("menu control data.current menus")) > 0) return nullptr;
    if (script::number("UI Systems.movie playing") > 0) return "film";
    if (const script::Obj ui = script::follow(script::path("UI Systems.current dialogue ui")))
        if (script::number(script::field(ui, "state")) < 10 && script::number(script::path(ui, "text data.skippable")) != 0) return "conversation";
    if (script::number("cs control data.current cs.cutscene definition.skippable") > 0) return "cutscene";
    if (script::number(script::global("Cutscene State")) > 0 && script::number("cs control data.cs state data.skip state", -1) == 0) return "scene";
    return nullptr;
}
}  // namespace

namespace dialog_skip {
bool active() { return g_active.load(std::memory_order_relaxed); }
bool pending() { return g_request.load(std::memory_order_relaxed); }
void skip() {
    if (!active()) return;
    g_asked = now_ms();
    g_request = true;
}
bool auto_skip() { return g_auto.load(std::memory_order_relaxed); }
void set_auto_skip(bool on) {
    if (g_auto.exchange(on) != on) LOG("[skip] by itself: %s", on ? "on" : "off");
}
bool press() {
    if (!active() || (!pending() && !auto_skip())) return false;
    return now_ms() % 500 < 120;
}
}  // namespace dialog_skip

void dialog_skip_init() {
    if (g_auto) LOG("[skip] by itself: on");
}

void dialog_skip_frame(Cpu*) {
    static const char* last = nullptr;
    const char* what = skippable();
    if (what != last) {
        if (what) LOG("[skip] a %s that can be skipped", what);
        else LOG("[skip] nothing to skip any more%s", g_request ? ": skipped" : "");
        if (last) g_request = false;  // each thing is asked for on its own
        last = what;
    }
    g_active = what != nullptr;
    if (g_request && now_ms() - g_asked > 6000) g_request = false;  // the game does not want to
    static unsigned long long frame = 0, at = getenv("WWHD_TEST_SKIP") ? strtoull(getenv("WWHD_TEST_SKIP"), nullptr, 10) : 0;
    if (at && ++frame >= at && what) {
        LOG("[skip] test: skip() at frame %llu", frame);
        dialog_skip::skip();
        at = 0;
    }
}
