// Cheats for traps and villains (villain_cheat.cpp).
#pragma once
#include <string>

struct Cpu;
namespace ss { struct Writer; struct Reader; }

namespace villain_cheat {
// All of these from any thread. All are off at first.
bool time_enabled();             // the villain out of the trap can be played without a limit; WWHD_CHEAT_VILLAIN_TIME=1
void set_time_enabled(bool on);
bool trap_enabled();             // at a capture a trap of the right element steps in; WWHD_CHEAT_VILLAIN_TRAP=1
void set_trap_enabled(bool on);  // off during a capture: the player's own trap comes back when it is over
bool quest_enabled();            // near a figure whose quest asks for a certain villain, his trap steps in; WWHD_CHEAT_VILLAIN_QUEST=1
void set_quest_enabled(bool on); // off during a quest: the player's own trap comes back when it is over
bool swap_back();                // ZL is held for the player: his Skylander comes back
std::string message();           // for the player, for some seconds: who has stepped in, or why not

// save states: which trap is to come back. A state without this part: ss_reset
void ss_save(ss::Writer& w);
void ss_load(ss::Reader& r);
void ss_reset();
}  // namespace villain_cheat

void villain_cheat_init();         // main.cpp, once, after dispatch::init and before the game starts
void villain_cheat_frame(Cpu* c);  // swap_levels.cpp: main guest thread, once per frame
