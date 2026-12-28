// Options of this port that the settings menu offers (swap_options.cpp). Any thread.
#pragma once
#include <cstdint>

#include "overlay/lang.h"  // the language of the menus

namespace swap60 {       // the game at 60 pictures a second: it measures its time steps, so its speed stays the same
bool available();
bool on();
void set(bool on);
const char* note();
}
namespace render {
bool even_pacing();      // present_pacer.h
void set_even_pacing(bool on);
}
namespace gfx {
bool picture_stretched();  // the TV picture fills the display instead of keeping 16:9
void set_picture_stretched(bool on);
}
