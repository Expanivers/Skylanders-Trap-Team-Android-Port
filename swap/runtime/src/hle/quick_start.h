// Quick start (quick_start.cpp): takes the language from the settings instead of the game's language screen, and skips the logo films
// with the game's own X button, so that the title screen is there about 25 s earlier.
#pragma once
#include <cstdint>
#include <string>

namespace quick_start {
bool enabled();  // default on; WWHD_QUICK_START=0/1; off by itself while WWHD_PRESS plays a script
void set_enabled(bool on);  // the films only
int language();              // console language code of this run (12..15: Danish, Finnish, Norwegian, Swedish)
void thread_started(const std::string& name);  // threads.cpp; not needed in this game
void stop();            // no more X: somebody uses the menus now
bool films_may_play();  // the logo films of the start may still be running
void skip_film();  // presses the game's X for the film that plays
uint32_t buttons(bool user_input);             // any thread: what to hold now; the first input of the user ends it
}  // namespace quick_start

void quick_start_frame();  // swap_levels.cpp: main guest thread, once per frame
