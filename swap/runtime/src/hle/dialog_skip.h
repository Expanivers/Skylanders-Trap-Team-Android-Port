// Skipping of conversations with characters, of cutscenes and of films (dialog_skip.cpp).
#pragma once

struct Cpu;

namespace dialog_skip {
// All of these may be called from any thread.
bool pending(); // skip() was called and it is about to happen
bool active();  // a conversation, cutscene or film that can be skipped is on screen
void skip();    // ends it as a whole, with the game's own skip (it waits until the game allows it, which takes up to a second)
bool auto_skip();  // default off; WWHD_AUTO_SKIP=1 turns it on
void set_auto_skip(bool on);
bool press();   // hold the game's X now (quick_start::buttons)
}  // namespace dialog_skip

void dialog_skip_init();         // main.cpp, once, after dispatch::init
void dialog_skip_frame(Cpu* c);  // main guest thread, once per frame
