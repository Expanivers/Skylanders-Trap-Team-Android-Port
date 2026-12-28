// On-screen controls for phones: sticks and buttons of the virtual GamePad, drawn by the overlay over the
// TV picture. They appear with the first touch and hide while a controller is used.
// WWHD_TOUCH_PAD=0 turns them off, =1 shows them from the start (any host).
#pragma once
#include <cstdint>

namespace input { struct PadState; }

namespace touch_pad {
enum class Finger { Down, Move, Up };
// host main thread; x, y = 0..1 in the window. True: the finger is on a control
bool finger(Finger what, uint64_t id, float x, float y);
void apply(input::PadState& s);  // any thread: adds the held controls; a used controller hides them
float opacity();                 // of the controls, 1: normal
void set_opacity(float o);
float size();
void set_size(float s);
bool visible();                  // render thread: something to draw
void draw(float w, float h);     // render thread, inside an ImGui frame
}  // namespace touch_pad
