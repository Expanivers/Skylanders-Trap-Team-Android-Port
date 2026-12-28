// See quick_start.h (docs/GAME.md, 6).
// Language: tfbGameMain shows its choice of languages (stream bootstrap_lang) when the application's root language, +C, is
// still -1. Right before it asks, it calls startFrames (02006BA8) through the application's vtable: the language from the
// settings is written there, and the game goes straight on. The legal pictures of that stream are left out with it.
#include "quick_start.h"

#include <atomic>
#include <chrono>
#include <cstdlib>

#include "../input.h"
#include "../overlay/hostui.h"
#include "../runtime.h"
#include "dialog_skip.h"
#include "script.h"

extern "C" void f_02006BA8(Cpu* __restrict c);  // tfbGame::tfbCafeApplication::startFrames

namespace {
int env() { const char* e = getenv("WWHD_QUICK_START"); return e ? atoi(e) : -1; }
std::atomic<bool> g_on{env() != 0};
std::atomic<int> g_films{0};  // 0 not yet, 1 the films of the start, 2 over
int64_t now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
// A script of key presses goes with the game's own start, language screen included, unless it asks for this one.
bool scripted() { static const bool b = getenv("WWHD_PRESS") && env() != 1; return b; }

void start_frames(Cpu* __restrict c) {
    static constexpr uint8_t kId[16] = {6, 6, 8, 9, 14, 21, 6, 6, 5, 6, 5, 6, 4, 7, 17, 23};  // console code -> the game's id
    const uint32_t app = c->r[3];
    if (!scripted() && app && ld32(app + 0xC) == 0xFFFFFFFFu) {
        const int code = quick_start::language();
        st32(app + 0xC, kId[code]);
        LOG("[start] language %d (game id %u) from the settings, no language screen", code, kId[code]);
    }
    f_02006BA8(c);
}
}  // namespace

namespace quick_start {
bool enabled() { return g_on.load(std::memory_order_relaxed); }
void set_enabled(bool on) { g_on = on; }
int language() {
    static const int code = [] {  // for this run: a change applies from the next start
        std::string v;
        const int l = getenv("WWHD_LANGUAGE") ? atoi(getenv("WWHD_LANGUAGE")) : hostui::get("language", v) && !v.empty() ? atoi(v.c_str()) : 3;
        return l >= 0 && l < 16 ? l : 1;
    }();
    return code;
}
void thread_started(const std::string&) {}
void stop() { g_films = 2; }
bool films_may_play() { return g_films.load(std::memory_order_relaxed) < 2 && !scripted(); }
void skip_film() { dialog_skip::skip(); }

uint32_t buttons(bool user_input) {
    if (dialog_skip::press()) return input::kX;
    if (g_films.load(std::memory_order_relaxed) != 1 || scripted() || !enabled()) return 0;
    if (user_input) return 0;
    return dialog_skip::active() && now_ms() % 500 < 120 ? input::kX : 0;
}
}  // namespace quick_start

void quick_start_frame() {
    // the films of the start: from the first one until the title screen's logo waits for a button
    static int64_t quiet = 0;
    const bool film = script::number("UI Systems.movie playing") > 0;
    if (g_films == 0 && film) g_films = 1;
    if (g_films != 1) return;
    if (film) quiet = 0;
    else if (!quiet) quiet = now_ms();
    if (script::players() || script::count(script::path("menu control data.current menus")) || (quiet && now_ms() - quiet > 5000)) g_films = 2;
}

void quick_start_init() { dispatch::set(0x02006BA8, start_frames); }
