// Editor for the progress of the loaded save slot (progress_cheat.cpp), and "everything to 100 %".
// Everything here may be called from any thread; the work happens in progress_cheat_frame().
//
// Before the first change of a session, and always before complete_all, the folder "user" of the save directory is
// copied to <save dir>/backup-before-100/<date-time>. Without that copy nothing is changed.
#pragma once
#include <string>
#include <vector>

#include "../overlay/lang.h"

struct Cpu;

namespace progress_cheat {
struct Status {
    bool valid = false;  // a slot is loaded and a figure is in the game
    int levels_done = 0, levels = 0;
    int stars = 0;       // portal master stars, of 180
    int percent = 0;     // as the game shows it for the slot
    int rank = 0;        // of 40
};
struct Item {
    int id = 0;        // for set(); stays the same while the slot is loaded
    std::string name;  // in the game's language, UTF-8 ...
    lang::Text label{nullptr, nullptr};  // ... or, if set, this port's own text, for tr()
    int value = 0, max = 1;
    std::string note;
    const lang::Text* choices = nullptr;  // max + 1 names for the values
    int step = 1, leap = 5;
};
struct Group {
    std::string id;
    std::string parent;  // the group it is listed in; "": the first page
    std::string name;    // as in Item
    lang::Text label{nullptr, nullptr};
    std::vector<Item> items;
    bool locked = false;  // only for information: follows from the other groups
    bool folder = false;  // has groups instead of items
    bool all = true;      // set_group makes sense
};

Status status();              // the latest snapshot; needs request(true) or a change
std::vector<Group> groups();  // the same; empty while there is none
void request(bool on);        // the editor is open; call it again at least once a second while it is

// Queued; the slot is saved afterwards. Nothing happens (but a message) where Status::valid is false.
void set(const std::string& group, int id, int value);
void set_group(const std::string& group, bool complete);  // false: back to nothing
void complete_all();

std::string message();  // result of the last change ("" before the first)
}  // namespace progress_cheat

// swap_levels.cpp, any thread
bool swap_slot_loaded();  // a save slot has been chosen and a level is running
void swap_go_to_town();   // to the academy

void progress_cheat_init();         // main.cpp, once, after dispatch::init
void progress_cheat_frame(Cpu* c);  // main guest thread, once per frame
