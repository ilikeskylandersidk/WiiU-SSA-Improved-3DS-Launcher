#pragma once

// The in-game Skylander picker: opens by itself when the game asks for a
// Skylander and none is on the portal, or with the PS button, the touchpad,
// Select + Start or both sticks clicked (L3+R3). It lists the Spyro's Adventure characters with
// their versions, and the magic items. Pictures are the ones the Skylanders
// launcher's games leave in Documents\Skylanders\Pictures.

#include <cstdint>

struct HWND__;

namespace cafe::picker {

// Main thread, once per turn of the window's event loop.
void tick(HWND__* game_window);
// What the GamePad holds, from the game's input read (any thread). True while
// the picker has the controls, so that the game must see nothing pressed.
bool take_input(uint32_t hold, float stick_x, float stick_y);

#ifndef _WIN32
// A click or touch, and the wheel, in the game window's pixels. Main thread.
void mouse_down(float x, float y);
void mouse_wheel(float up);
#endif

} // namespace cafe::picker
