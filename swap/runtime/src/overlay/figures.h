// The figure menu and its pictures (figure_menu.h, portraits.cpp).
#pragma once
#include <cstdint>

#include "imgui.h"

namespace overlay {
void open_figures();   // the full-screen figure menu; any thread
void open_settings();  // the settings window; any thread
}  // namespace overlay

namespace portraits {
// The game's own toy collection picture of a figure (portal.h ids; halves: either half's id). Render thread,
// inside the overlay's frame. A variant without its own picture shows the plain figure's. False if there is none.
bool get(uint16_t id, uint16_t variant, ImTextureRef& tex, ImVec2& uv0, ImVec2& uv1);
inline bool get(uint16_t id, ImTextureRef& tex, ImVec2& uv0, ImVec2& uv1) { return get(id, 0xFFFF, tex, uv0, uv1); }
}  // namespace portraits
