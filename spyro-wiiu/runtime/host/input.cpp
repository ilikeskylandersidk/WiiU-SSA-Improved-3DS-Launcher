#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#define SDL_MAIN_HANDLED
#include <SDL.h>

#include "host/input.h"

#include "cafe/input.h"
#include "cafe/runtime.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace cafe::host {
namespace {

using os::GamepadState;
namespace vpad = os::vpad;

struct Key {
    int key;
    uint32_t button;
};

// The layout is described for players in README.md.
constexpr Key kKeys[] = {
    {VK_SPACE, vpad::kA},    {VK_RETURN, vpad::kA},  {VK_LSHIFT, vpad::kB},  {VK_BACK, vpad::kB},
    {'E', vpad::kX},         {'Q', vpad::kY},        {'1', vpad::kL},         {'3', vpad::kR},
    {'Z', vpad::kZL},        {'C', vpad::kZR},       {VK_TAB, vpad::kPlus},  {'M', vpad::kMinus},
    {VK_UP, vpad::kUp},      {VK_DOWN, vpad::kDown}, {VK_LEFT, vpad::kLeft}, {VK_RIGHT, vpad::kRight},
    {'V', vpad::kStickL},    {'B', vpad::kStickR},
};

bool down(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

float axis(int negative, int positive) {
    return (down(positive) ? 1.0f : 0.0f) - (down(negative) ? 1.0f : 0.0f);
}

void read_keyboard(GamepadState& state) {
    for (const Key& key : kKeys) {
        if (down(key.key)) state.buttons |= key.button;
    }
    state.left_x = axis('A', 'D');
    state.left_y = axis('S', 'W');
    state.right_x = axis('J', 'L');
    state.right_y = axis('K', 'I');
}

// A stick with its centre dead zone removed, as -1..1.
void add_stick(Sint16 raw_x, Sint16 raw_y, int dead_zone, float& x, float& y) {
    const auto scale = [&](int value) {
        const int size = value < 0 ? -value : value;
        if (size <= dead_zone) return 0.0f;
        const float out = std::min(1.0f, float(size - dead_zone) / float(32767 - dead_zone));
        return value < 0 ? -out : out;
    };
    if (const float value = scale(raw_x); value != 0.0f) x = value;
    // SDL counts down as positive, the GamePad counts up as positive.
    if (const float value = -scale(raw_y); value != 0.0f) y = value;
}

bool start_sdl() {
    SDL_SetMainReady();
    // Controllers keep working when another window is in front. Without this SDL
    // would drop their input, as our window is not one of its own.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    // Talk to PlayStation controllers directly (USB and Bluetooth).
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1");
    // Leave Ctrl+C in the console alone.
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (SDL_Init(SDL_INIT_GAMECONTROLLER) != 0) {
        log("note: no controllers: %s", SDL_GetError());
        return false;
    }
    // The state is read directly, so no events need to queue up.
    SDL_GameControllerEventState(SDL_IGNORE);
    SDL_JoystickEventState(SDL_IGNORE);
    return true;
}

// Every connected controller, opened as it appears.
const std::vector<SDL_GameController*>& controllers() {
    static std::vector<SDL_GameController*> open;
    SDL_GameControllerUpdate();
    std::erase_if(open, [](SDL_GameController* pad) {
        if (SDL_GameControllerGetAttached(pad)) return false;
        log("controller disconnected: %s", SDL_GameControllerName(pad));
        SDL_GameControllerClose(pad);
        return true;
    });
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (!SDL_IsGameController(i)) continue;
        const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(i);
        const bool known = std::any_of(open.begin(), open.end(), [&](SDL_GameController* pad) {
            return SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == id;
        });
        if (known) continue;
        if (SDL_GameController* pad = SDL_GameControllerOpen(i)) {
            log("controller connected: %s", SDL_GameControllerName(pad));
            open.push_back(pad);
        }
    }
    return open;
}

// Read whether or not the game window is in front.
void read_gamepads(GamepadState& state) {
    static const bool started = start_sdl();
    if (!started) return;
    const auto& pads = controllers();
    // SDL names buttons by position on an Xbox pad. On a DualSense: Cross is A,
    // Circle is B, Square is X, Triangle is Y, Create is minus, Options is plus.
    static constexpr struct {
        SDL_GameControllerButton from;
        uint32_t to;
    } kButtons[] = {
        {SDL_CONTROLLER_BUTTON_A, vpad::kA},
        {SDL_CONTROLLER_BUTTON_B, vpad::kB},
        {SDL_CONTROLLER_BUTTON_X, vpad::kX},
        {SDL_CONTROLLER_BUTTON_Y, vpad::kY},
        {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, vpad::kL},
        {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, vpad::kR},
        {SDL_CONTROLLER_BUTTON_START, vpad::kPlus},
        {SDL_CONTROLLER_BUTTON_BACK, vpad::kMinus},
        {SDL_CONTROLLER_BUTTON_DPAD_UP, vpad::kUp},
        {SDL_CONTROLLER_BUTTON_DPAD_DOWN, vpad::kDown},
        {SDL_CONTROLLER_BUTTON_DPAD_LEFT, vpad::kLeft},
        {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, vpad::kRight},
        {SDL_CONTROLLER_BUTTON_LEFTSTICK, vpad::kStickL},
        {SDL_CONTROLLER_BUTTON_RIGHTSTICK, vpad::kStickR},
        // The PS button and the touchpad: the Skylander picker's (the game never sees them).
        {SDL_CONTROLLER_BUTTON_GUIDE, vpad::kHome},
        {SDL_CONTROLLER_BUTTON_TOUCHPAD, vpad::kHome},
    };
    // The values XInput recommends, which SDL's axes share the range of.
    constexpr int kLeftDeadZone = 7849, kRightDeadZone = 8689, kTriggerThreshold = 3855;
    for (SDL_GameController* pad : pads) {
        for (const auto& button : kButtons) {
            if (SDL_GameControllerGetButton(pad, button.from)) state.buttons |= button.to;
        }
        const auto axis = [&](SDL_GameControllerAxis which) {
            return SDL_GameControllerGetAxis(pad, which);
        };
        if (axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > kTriggerThreshold) state.buttons |= vpad::kZL;
        if (axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > kTriggerThreshold) state.buttons |= vpad::kZR;
        add_stick(axis(SDL_CONTROLLER_AXIS_LEFTX), axis(SDL_CONTROLLER_AXIS_LEFTY), kLeftDeadZone,
                  state.left_x, state.left_y);
        add_stick(axis(SDL_CONTROLLER_AXIS_RIGHTX), axis(SDL_CONTROLLER_AXIS_RIGHTY),
                  kRightDeadZone, state.right_x, state.right_y);
    }
}

} // namespace

void poll_input(bool focused) {
    GamepadState state{};
    // The keyboard only counts in front, so typing elsewhere moves nothing.
    // SSAPORT_KEYBOARD=0 (settings.toml): controllers only.
    static const bool keyboard = [] {
        const char* v = std::getenv("SSAPORT_KEYBOARD");
        return !v || *v != '0';
    }();
    if (focused && keyboard) {
        read_keyboard(state);
    }
    read_gamepads(state);
    os::set_gamepad_state(state);
}

} // namespace cafe::host
