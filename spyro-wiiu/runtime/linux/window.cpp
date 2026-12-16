// The game window on Linux (SDL3): what host/window.cpp does on Windows, without
// the menu bar. Figures come from the Portal of Power menu, or a file dropped on
// the window.

#include "host/window.h"

#include "cafe/runtime.h"
#include "host/input.h"
#include "host/picker.h"
#include "linux/overlay.h"
#include "portal/portal.h"

#include <gdiplus.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace cafe::host {
namespace {

SDL_Window* g_window = nullptr;
std::atomic<uint32_t> g_width{1280}, g_height{720};
std::atomic<float> g_window_refresh{60.0f};
std::atomic<uint32_t> g_pictures{0};

bool start_video() {
    static const bool started = [] {
        SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
        SDL_SetHint(SDL_HINT_APP_NAME, "Skylanders Spyro's Adventure");
        if (SDL_InitSubSystem(SDL_INIT_VIDEO)) return true;
        log("note: no window: %s", SDL_GetError());
        return false;
    }();
    return started;
}

float refresh_of(SDL_DisplayID display) {
    const SDL_DisplayMode* mode = display ? SDL_GetCurrentDisplayMode(display) : nullptr;
    return mode && mode->refresh_rate > 1 ? mode->refresh_rate : 0.0f;
}

void update_window() {
    int w = 0, h = 0;
    if (SDL_GetWindowSizeInPixels(g_window, &w, &h) && w > 0 && h > 0) {
        g_width = uint32_t(w);
        g_height = uint32_t(h);
    }
    if (const float hz = refresh_of(SDL_GetDisplayForWindow(g_window)); hz > 0) g_window_refresh = hz;
}

std::vector<SDL_DisplayID> displays() {
    int count = 0;
    SDL_DisplayID* list = SDL_GetDisplays(&count);
    std::vector<SDL_DisplayID> all(list, list ? list + count : list);
    SDL_free(list);
    return all;
}

void set_fullscreen(bool on) {
    SDL_SetWindowFullscreen(g_window, on);
    on ? SDL_HideCursor() : SDL_ShowCursor();
}

// SSAPORT_SHOW_FPS: a small label over the game's top left corner.
void update_fps() {
    static const bool wanted = std::getenv("SSAPORT_SHOW_FPS") != nullptr;
    static uint64_t since = SDL_GetTicks();
    if (!wanted) return;
    const uint64_t now = SDL_GetTicks();
    if (now - since < 500) return;
    const int fps = int(g_pictures.exchange(0) * 1000.0 / double(now - since) + 0.5);
    since = now;
    const float scale = std::max(1.0f, g_height / 800.0f);
    Gdiplus::Bitmap label;
    label.width = int(96 * scale);
    label.height = int(30 * scale);
    label.rgba.resize(size_t(label.width) * label.height * 4);
    Gdiplus::Graphics g(label, scale);
    g.Clear(Gdiplus::Color(20, 22, 40));
    g.text(std::to_wstring(fps) + L" FPS", {0, 0, 96, 30}, 18, Gdiplus::Color(255, 255, 255),
           Gdiplus::StringAlignmentCenter, true);
    const int gap = int(8 * scale);
    overlay::show(overlay::kFrameRate, {gap, gap, label.width, label.height, int(6 * scale), std::move(label.rgba)});
}

} // namespace

bool open_window(const wchar_t*) {
    if (!start_video()) return false;
    SDL_Rect area{0, 0, 1280, 800};
    const std::vector<SDL_DisplayID> all = displays();
    SDL_DisplayID display = SDL_GetPrimaryDisplay();
    if (const char* number = std::getenv("SSAPORT_MONITOR")) {
        const int index = std::atoi(number) - 1;
        if (index >= 0 && index < int(all.size())) display = all[size_t(index)];
    }
    SDL_GetDisplayBounds(display, &area);
    // The largest multiple of 640x360 that leaves room on the desktop.
    const int fit = std::max(1, std::min((area.w - 64) / 640, (area.h - 128) / 360));
    int w = 640 * fit, h = 360 * fit, wanted_w = 0, wanted_h = 0;
    if (const char* size = std::getenv("SSAPORT_WINDOW_SIZE");
        size && std::sscanf(size, "%dx%d", &wanted_w, &wanted_h) == 2 && wanted_w >= 640 && wanted_h >= 360) {
        w = wanted_w;
        h = wanted_h;
    }
    const bool windowed = std::getenv("SSAPORT_WINDOWED") != nullptr;
    if (!windowed && area.w > 0 && area.h > 0) {
        // The whole screen from the start, also where nothing grants full screen later.
        w = area.w;
        h = area.h;
    }
    const SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Skylanders Spyro's Adventure");
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(display));
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, w);
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, h);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_VULKAN_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, true);
    SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, !windowed);
    g_window = SDL_CreateWindowWithProperties(p);
    SDL_DestroyProperties(p);
    if (!g_window) {
        log("note: no window: cannot create it (%s)", SDL_GetError());
        return false;
    }
    if (!windowed) SDL_HideCursor();
    SDL_DisableScreenSaver();
    SDL_SyncWindow(g_window);
    update_window();
    log("window opened: %ux%u (%s)", g_width.load(), g_height.load(), SDL_GetCurrentVideoDriver());
    return true;
}

// It is on the screen from the start: full screen, and black.
void show_window() {}
bool window_open() { return g_window != nullptr; }

std::vector<std::string> monitor_names() {
    std::vector<std::string> names;
    if (!start_video()) return names;
    const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
    for (const SDL_DisplayID display : displays()) {
        SDL_Rect area{};
        SDL_GetDisplayBounds(display, &area);
        names.push_back(std::to_string(area.w) + "x" + std::to_string(area.h) + (display == primary ? " (main)" : ""));
    }
    return names;
}

void count_picture() { ++g_pictures; }

bool run_event_loop(const std::function<bool()>& finished) {
    while (!finished()) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED: return false;
            case SDL_EVENT_KEY_DOWN:
                if (!event.key.repeat && (event.key.key == SDLK_F11 ||
                                          (event.key.key == SDLK_RETURN && (event.key.mod & SDL_KMOD_ALT)))) {
                    set_fullscreen(!(SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN));
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (event.button.button == SDL_BUTTON_LEFT) {
                    const float density = SDL_GetWindowPixelDensity(g_window);
                    picker::mouse_down(event.button.x * density, event.button.y * density);
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL: picker::mouse_wheel(event.wheel.y); break;
            case SDL_EVENT_DROP_FILE: {
                std::string error;
                if (!portal::place_file(event.drop.data, error)) log("portal: %s", error.c_str());
                break;
            }
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
            case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED: update_window(); break;
            default: break;
            }
        }
        poll_input((SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS) != 0);
        picker::tick(nullptr);
        update_fps();
        SDL_WaitEventTimeout(nullptr, 8);
    }
    return true;
}

std::vector<const char*> vulkan_instance_extensions() {
    Uint32 count = 0;
    const char* const* names = SDL_Vulkan_GetInstanceExtensions(&count);
    if (!names) fatal("SDL has no Vulkan support here: %s", SDL_GetError());
    return {names, names + count};
}

VkSurfaceKHR create_vulkan_surface(VkInstance instance) {
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (!SDL_Vulkan_CreateSurface(g_window, instance, nullptr, &surface)) {
        fatal("cannot create a Vulkan surface for the window (%s)", SDL_GetError());
    }
    return surface;
}

void drawable_size(uint32_t& width, uint32_t& height) {
    width = g_width;
    height = g_height;
}

void display_size(uint32_t& width, uint32_t& height) {
    const SDL_DisplayMode* mode = start_video() ? SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay()) : nullptr;
    width = mode ? uint32_t(mode->w) : 1280;
    height = mode ? uint32_t(mode->h) : 800;
}

float display_refresh_rate() {
    const float hz = start_video() ? refresh_of(SDL_GetPrimaryDisplay()) : 0;
    return hz > 0 ? hz : 60.0f;
}

float window_refresh_rate() { return g_window_refresh; }

// ------------------------------------------------------------ Overlay
namespace overlay {
namespace {
std::mutex g_mutex;
Picture g_layers[kLayers];
std::atomic<uint64_t> g_version{0};
} // namespace

void show(Layer layer, Picture picture) {
    std::lock_guard lock(g_mutex);
    g_layers[layer] = std::move(picture);
    ++g_version;
}

void hide(Layer layer) { show(layer, {}); }
uint64_t version() { return g_version; }

void each(const std::function<void(const Picture&)>& use) {
    std::lock_guard lock(g_mutex);
    for (const Picture& picture : g_layers) {
        if (!picture.rgba.empty()) use(picture);
    }
}

} // namespace overlay
} // namespace cafe::host
