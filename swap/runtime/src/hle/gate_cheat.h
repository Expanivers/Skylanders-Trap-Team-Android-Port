// Cheat: elemental gates of all kinds open for any Skylander (gate_cheat.cpp).
#pragma once

struct Cpu;

namespace gate_cheat {
bool enabled();  // default off; WWHD_CHEAT_GATES=1 turns it on
void set_enabled(bool on);  // any thread, at any time; takes effect at the next check of a gate
}  // namespace gate_cheat

void gate_cheat_init();  // main.cpp, once, after dispatch::init

// Test aids, main guest thread, once per frame (does nothing unless one of these is set):
// WWHD_TEST_WARP=<frame>:<x>,<y>,<z>[%...]  moves player 1 there at that frame (or once the character exists)
// WWHD_TEST_POS=<n>                         logs player 1's position every n frames
void gate_cheat_frame(Cpu* c);
