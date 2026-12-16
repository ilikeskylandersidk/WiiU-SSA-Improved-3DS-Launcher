#pragma once

// Pictures the runtime puts over the game's: the Portal of Power menu and the
// frame rate. (Windows uses windows over the game's window; a Steam Deck's
// Gaming Mode shows one window only, so the renderer copies them in.)

#include <cstdint>
#include <functional>
#include <vector>

namespace cafe::host::overlay {

struct Picture {
    int x = 0, y = 0, width = 0, height = 0; // in the window's pixels
    int radius = 0;                          // of its corners, which are left out
    std::vector<uint8_t> rgba;
};

enum Layer { kMenu, kFrameRate, kLayers };

void show(Layer layer, Picture picture);
void hide(Layer layer);

// For the renderer: calls back with each picture shown, in order. `version`
// changes whenever any of them does.
uint64_t version();
void each(const std::function<void(const Picture&)>& use);

} // namespace cafe::host::overlay
