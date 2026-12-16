#pragma once

// Reads the PC keyboard and game controllers (through SDL) and hands the result to the
// game as the Wii U GamePad.

namespace cafe::host {

// Call often from the window's thread. `focused` is whether the game window
// is in front; otherwise everything reads as released.
void poll_input(bool focused);

} // namespace cafe::host
