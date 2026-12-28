// Cheats: the players' figures take no damage; figures that were knocked out in this level can be used again.
#pragma once

struct Cpu;

namespace life_cheat {
bool invincible();            // any thread
void set_invincible(bool v);  // any thread
void revive_all();            // any thread: done at the game's next frame
int revived();                // the last result: how many were exhausted; -1: not possible now, -2: none asked for yet
}  // namespace life_cheat

void life_cheat_init();          // main.cpp
void life_cheat_frame(Cpu* c);  // swap_levels.cpp: main guest thread, once per frame
