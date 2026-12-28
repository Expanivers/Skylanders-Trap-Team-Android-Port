// Per-frame work on the game's main thread, and going to a level by name (docs/GAME.md, 1 and 3).
//
// tfbGame::tfbCafeApplication::frame (02006C28) is called through the application's vtable only. While a stream is being
// purged the game calls it a dozen times more: nothing may touch its objects then.
//
// A level is asked for as the scripts do it (Spyro_AdventureData.ai, "Level - Load - Load to Level"): the reference
// "Change Level" gets the text object with the level's name. PauseController.ai then loads the level switch, which closes
// menus and cutscenes, shows the loading picture and saves what has to be saved.
//
// Test aid: WWHD_TEST_LEVELS=<level>[%<level>...] goes from level to level once a save slot's menu or a level is there
// (WWHD_TEST_LEVELS_FROM=<game frame>, default 60 after that); WWHD_TEST_LEVEL_FRAMES=<n>: stay in each (default 600).
// Names as in the content or as in the scripts: Level_302_Chompywurm, Title, Academy.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

#include "../runtime.h"
#include "dialog_skip.h"
#include "figure_edit.h"
#include "gate_cheat.h"
#include "life_cheat.h"
#include "progress_cheat.h"
#include "quick_start.h"
#include "script.h"
#include "villain_cheat.h"

bool swap_go_to_level(Cpu* c, const std::string& map);
extern "C" void f_02006C28(Cpu* __restrict c);  // tfbGame::tfbCafeApplication::frame

namespace {
constexpr uint32_t kFrame = 0x02006C28;
constexpr const char* kAcademy = "999_Level_Village";  // the level switch finds the right stage of the academy itself

// the text objects of global.bld that name levels
const char* const kLevels[] = {
    "Level_313_Tutorial", "Level_314_Tutorial2", "Level_316_PirateFortress", "Level_300_BirdCage", "Level_306_Copter", "Level_304_WaterWave",
    "Level_311_Arkeyan_Mechanism", "Level_310_EvilTwins", "Level_318_DOTAFortress", "Level_309_Sewer", "Level_305_ToyFactory", "Level_307_Clockworks",
    "Level_326_SciFi", "Level_303_DOTA", "Level_312_AirPirates", "Level_302_ChompyWurm", "Level_319_Pyramid", "Level_301_TheMachine",
    "Level_308_NiteLite", "Level_320_Light_Exp", "Level_325_FlynnXP", "Level_327_Kaos_Exp", kAcademy, "Title_Load", "Credits_Load"};

std::atomic<bool> g_slot{false}, g_to_town{false};

std::string lower(std::string s) {
    for (char& ch : s) ch = (char)tolower((unsigned char)ch);
    if (const size_t slash = s.find_last_of('/'); slash != std::string::npos) s = s.substr(slash + 1);
    return s;
}

script::Obj level_object(const std::string& wanted) {
    const std::string w = lower(wanted);
    if (w == "academy" || w.rfind("level_hub_2014", 0) == 0) return script::global(kAcademy);
    for (const char* n : kLevels) {
        const script::Obj o = script::global(n);
        if (o && (lower(n) == w || lower(script::text(o)) == w)) return o;
    }
    return 0;
}

bool loading() { return script::number(script::global("Loading Level")) > 0 || script::follow(script::global("Change Level")); }

std::vector<std::string> g_maps;
void test_levels() {
    static bool read = false;
    static size_t next = 0;
    static int stay = 600;
    static unsigned long long frame = 0, from = 0, settled = 0;
    frame++;
    if (!read) {
        read = true;
        if (const char* n = getenv("WWHD_TEST_LEVEL_FRAMES")) stay = atoi(n);
        if (const char* f = getenv("WWHD_TEST_LEVELS_FROM")) from = strtoull(f, nullptr, 10);
        const std::string s = getenv("WWHD_TEST_LEVELS") ? getenv("WWHD_TEST_LEVELS") : "";
        for (size_t at = 0; at < s.size();) {
            const size_t e = std::min(s.find('%', at), s.size());
            if (e > at) g_maps.push_back(s.substr(at, e - at));
            at = e + 1;
        }
    }
    if (g_maps.empty() || frame < from) return;
    // a level that is only just beginning would ask for the figure on the portal for ever
    const bool there = (script::player_actor(0) && !script::cutscene()) || script::count(script::path("menu control data.current menus"));
    if (!there || loading() || script::number("UI Systems.movie playing") > 0) { settled = 0; return; }
    if (++settled < (next ? (unsigned long long)stay : 60)) return;
    if (next == g_maps.size()) {
        LOG("[levels] done at frame %llu", frame);
        g_maps.clear();
        return;
    }
    settled = 0;
    ::swap_go_to_level(script::cpu(), g_maps[next++]);
}

void frame(Cpu* c) {
    if (!script::purging()) {
        const Cpu saved = *c;
        script::begin(c);
        if (script::ready()) {
            static uint32_t title = 0;
            static bool was_loading = false;
            const uint32_t now_title = script::follow(script::path("level progression data.current level load request"));
            const bool is_loading = loading();
            if (now_title != title || is_loading != was_loading) {
                title = now_title;
                was_loading = is_loading;
                LOG("[levels] '%s' %s", script::text(title).c_str(), is_loading ? "loading" : "loaded");
            }
            g_slot = !is_loading && script::player_actor(0);
            quick_start_frame();
            figure_edit_frame(c);
            gate_cheat_frame(c);
            dialog_skip_frame(c);
            villain_cheat_frame(c);
            life_cheat_frame(c);
            progress_cheat_frame(c);
            if (g_to_town.exchange(false) && g_slot) swap_go_to_level(c, kAcademy);
            test_levels();
        }
        script::end();
        const uint32_t core = c->core;
        *c = saved;
        c->core = core;
    }
    f_02006C28(c);
}
}  // namespace

// any thread. A level or the academy is running with a figure in it, so a save slot is in use
bool swap_slot_loaded() { return g_slot.load(std::memory_order_relaxed); }

// main guest thread, inside the frame functions (also from another module's own hook of the frame function)
bool swap_go_to_level(Cpu* c, const std::string& map) {
    const bool own = !script::cpu();
    if (own) {
        if (script::purging()) return false;
        script::begin(c);
    }
    const script::Obj target = level_object(map), change = script::global("Change Level");
    bool ok = target && change && !loading();
    if (ok) {
        script::set_number("level progression data.level end seq", 0);
        script::set_number("level progression data.level end preloaded", 0);
        ok = script::set_reference(change, target);
    }
    LOG("[levels] going to %s: %s", map.c_str(), ok ? "asked for" : !target ? "unknown level" : "not possible now");
    if (own) script::end();
    return ok;
}
void swap_go_to_town() { g_to_town = true; }  // any thread: the academy, past the tutorial

void swap_levels_init() { dispatch::set(kFrame, frame); }  // main.cpp, after dispatch::init
