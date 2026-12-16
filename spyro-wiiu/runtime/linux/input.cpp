// Keyboard and controllers on Linux (SDL3): the same layout as host/input.cpp.

#include <SDL3/SDL.h>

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

// The buttons are described for players in steam-deck/README.md.
constexpr Key kKeys[] = {
    {SDL_SCANCODE_SPACE, vpad::kA},    {SDL_SCANCODE_RETURN, vpad::kA},  {SDL_SCANCODE_LSHIFT, vpad::kB},  {SDL_SCANCODE_BACKSPACE, vpad::kB},
    {SDL_SCANCODE_E, vpad::kX},         {SDL_SCANCODE_Q, vpad::kY},        {SDL_SCANCODE_1, vpad::kL},         {SDL_SCANCODE_3, vpad::kR},
    {SDL_SCANCODE_Z, vpad::kZL},        {SDL_SCANCODE_C, vpad::kZR},       {SDL_SCANCODE_TAB, vpad::kPlus},  {SDL_SCANCODE_M, vpad::kMinus},
    {SDL_SCANCODE_UP, vpad::kUp},      {SDL_SCANCODE_DOWN, vpad::kDown}, {SDL_SCANCODE_LEFT, vpad::kLeft}, {SDL_SCANCODE_RIGHT, vpad::kRight},
    {SDL_SCANCODE_V, vpad::kStickL},    {SDL_SCANCODE_B, vpad::kStickR},
};

bool down(int key) { return SDL_GetKeyboardState(nullptr)[key]; }

float axis(int negative, int positive) {
    return (down(positive) ? 1.0f : 0.0f) - (down(negative) ? 1.0f : 0.0f);
}

void read_keyboard(GamepadState& state) {
    for (const Key& key : kKeys) {
        if (down(key.key)) state.buttons |= key.button;
    }
    state.left_x = axis(SDL_SCANCODE_A, SDL_SCANCODE_D);
    state.left_y = axis(SDL_SCANCODE_S, SDL_SCANCODE_W);
    state.right_x = axis(SDL_SCANCODE_J, SDL_SCANCODE_L);
    state.right_y = axis(SDL_SCANCODE_K, SDL_SCANCODE_I);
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
    // Controllers keep working when another window is in front. Without this SDL
    // would drop their input, as our window is not one of its own.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    // Talk to PlayStation controllers directly (USB and Bluetooth).
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1");
    // Leave Ctrl+C in the console alone.
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
        log("note: no controllers: %s", SDL_GetError());
        return false;
    }
    // The state is read directly, so no events need to queue up.
    SDL_SetGamepadEventsEnabled(false);
    SDL_SetJoystickEventsEnabled(false);
    return true;
}

// Every connected controller, opened as it appears.
const std::vector<SDL_Gamepad*>& controllers() {
    static std::vector<SDL_Gamepad*> open;
    SDL_UpdateGamepads();
    std::erase_if(open, [](SDL_Gamepad* pad) {
        if (SDL_GamepadConnected(pad)) return false;
        log("controller disconnected: %s", SDL_GetGamepadName(pad));
        SDL_CloseGamepad(pad);
        return true;
    });
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    for (int i = 0; i < count; ++i) {
        const bool known = std::any_of(open.begin(), open.end(),
                                       [&](SDL_Gamepad* pad) { return SDL_GetGamepadID(pad) == ids[i]; });
        if (known) continue;
        if (SDL_Gamepad* pad = SDL_OpenGamepad(ids[i])) {
            log("controller connected: %s", SDL_GetGamepadName(pad));
            open.push_back(pad);
        }
    }
    SDL_free(ids);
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
        SDL_GamepadButton from;
        uint32_t to;
    } kButtons[] = {
        {SDL_GAMEPAD_BUTTON_SOUTH, vpad::kA},
        {SDL_GAMEPAD_BUTTON_EAST, vpad::kB},
        {SDL_GAMEPAD_BUTTON_WEST, vpad::kX},
        {SDL_GAMEPAD_BUTTON_NORTH, vpad::kY},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, vpad::kL},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, vpad::kR},
        {SDL_GAMEPAD_BUTTON_START, vpad::kPlus},
        {SDL_GAMEPAD_BUTTON_BACK, vpad::kMinus},
        {SDL_GAMEPAD_BUTTON_DPAD_UP, vpad::kUp},
        {SDL_GAMEPAD_BUTTON_DPAD_DOWN, vpad::kDown},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, vpad::kLeft},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, vpad::kRight},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK, vpad::kStickL},
        {SDL_GAMEPAD_BUTTON_RIGHT_STICK, vpad::kStickR},
        // The PS button and the touchpad: the Skylander picker's (the game never sees them).
        {SDL_GAMEPAD_BUTTON_GUIDE, vpad::kHome},
        {SDL_GAMEPAD_BUTTON_TOUCHPAD, vpad::kHome},
    };
    // The values XInput recommends, which SDL's axes share the range of.
    constexpr int kLeftDeadZone = 7849, kRightDeadZone = 8689, kTriggerThreshold = 3855;
    for (SDL_Gamepad* pad : pads) {
        for (const auto& button : kButtons) {
            if (SDL_GetGamepadButton(pad, button.from)) state.buttons |= button.to;
        }
        const auto axis = [&](SDL_GamepadAxis which) {
            return SDL_GetGamepadAxis(pad, which);
        };
        if (axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > kTriggerThreshold) state.buttons |= vpad::kZL;
        if (axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > kTriggerThreshold) state.buttons |= vpad::kZR;
        add_stick(axis(SDL_GAMEPAD_AXIS_LEFTX), axis(SDL_GAMEPAD_AXIS_LEFTY), kLeftDeadZone,
                  state.left_x, state.left_y);
        add_stick(axis(SDL_GAMEPAD_AXIS_RIGHTX), axis(SDL_GAMEPAD_AXIS_RIGHTY),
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
