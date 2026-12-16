#pragma once

// The game window: a plain Win32 window on the process's main thread, which
// owns the message loop. The renderer presents into it from the GPU thread
// through a Vulkan surface. The interface follows Tekken-Tag-2-Recompiled's
// host/window.h (MIT, see LICENSE), which uses SDL.

#include <vulkan/vulkan.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace cafe::host {

// Opens the window; false if that fails (the runtime then draws nothing).
// Main thread only.
bool open_window(const wchar_t* title);
// Puts the window on the screen (it is made hidden): at the first picture.
void show_window();
bool window_open();

// Runs the message loop until `finished` returns true or the window closes.
// Returns false if the user closed the window.
bool run_event_loop(const std::function<bool()>& finished);

// The screens, in the order SSAPORT_MONITOR numbers them (from 1), for the
// Settings screen: "2560x1440 (main)".
std::vector<std::string> monitor_names();
// Each picture put on the screen, for the frame rate display (any thread).
void count_picture();

// For the renderer (any thread).
std::vector<const char*> vulkan_instance_extensions();
VkSurfaceKHR create_vulkan_surface(VkInstance instance);
void drawable_size(uint32_t& width, uint32_t& height);
// The desktop resolution of the primary display, in pixels.
void display_size(uint32_t& width, uint32_t& height);
// The primary display's refresh rate, in Hz.
float display_refresh_rate();
// The refresh rate of the display the window is on, in Hz.
float window_refresh_rate();

} // namespace cafe::host
