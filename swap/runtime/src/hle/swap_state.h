// Save states (swap_state.cpp): the whole running game in one of 4 slots, or by itself every few minutes in a fifth.
// A state also fits a later start of the app: its level is loaded first, then the state takes its place.
// If the game's threads do not match the state's, loading is refused and nothing changes.
#pragma once
#include <string>

struct Cpu;

namespace swap_state {
constexpr int kSlots = 4;  // slots are 1..kSlots
constexpr int kAuto = 5;   // the one the automatic saves use
struct Info {
    bool used = false;
    std::string when, level;
    double mb = 0;
    long long time = 0;  // when, in seconds
    bool usable = false;  // false: made in an earlier run of the app, cannot be loaded any more
};
// any thread; the work is done between two frames of the game
Info info(int slot);
void save(int slot);
void load(int slot);
bool film();            // a film plays
bool in_main_menu();    // the title screen and its menus are loaded
int resume_slot();      // in the main menu: the newest state, 0: none
uint32_t buttons();     // held by the loading itself, to get past a level's films
bool busy();            // a request is waiting or being worked on (also while the file is written)
std::string message();  // the last result, for some seconds
int auto_minutes();      // of play between two automatic saves; 0: none
void set_auto_minutes(int minutes);
bool supported();       // off: WWHD_NO_STATES=1
}  // namespace swap_state

void swap_state_init();  // main.cpp, after the other hooks of the per-frame function are set
