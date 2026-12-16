// Adapted from Tekken-Tag-2-Recompiled (MIT, commit 842fd65, see runtime/LICENSE).
// Controllers: the Wii U GamePad (vpad) is the one input device; its state
// comes from the host (set_gamepad_state, fed by host/input.cpp). No Wii
// Remotes or Pro Controllers are connected (padscore: KPAD/WPAD).

#include "cafe/export.h"
#include "cafe/input.h"
#include "cafe/runtime.h"
#include "host/picker.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace cafe::os {
namespace {

std::mutex g_input_mutex;
GamepadState g_gamepad{};
uint32_t g_previous_hold = 0;

// SSAPORT_INPUT_SCRIPT="15:plus,20.5:a,22:down" presses each button for a
// fifth of a second at the given second after start-up, for unattended runs.
// "60:stickup:3" pushes the left stick that way, here for three seconds
// (stickup, stickdown, stickleft, stickright).
// SSAPORT_INPUT_FILE=<path> takes the same list while the game runs: the file
// is read and deleted when it appears, with times counted from that moment.
struct ScriptedPress {
    double at;
    uint32_t button;
    double length = 0.2;
    float x = 0, y = 0;
};

std::vector<ScriptedPress> parse_script(const std::string& text) {
    std::vector<ScriptedPress> presses;
    static const std::pair<const char*, uint32_t> kNames[] = {
        {"a", vpad::kA},       {"b", vpad::kB},         {"x", vpad::kX},       {"y", vpad::kY},
        {"left", vpad::kLeft}, {"right", vpad::kRight}, {"up", vpad::kUp},     {"down", vpad::kDown},
        {"zl", vpad::kZL},     {"zr", vpad::kZR},       {"l", vpad::kL},       {"r", vpad::kR},
        {"plus", vpad::kPlus}, {"minus", vpad::kMinus}, {"home", vpad::kHome},
        {"lstick", vpad::kStickL}, {"rstick", vpad::kStickR},
    };
    size_t pos = 0;
    while (pos < text.size()) {
        const size_t comma = text.find(',', pos);
        const size_t end = comma == std::string::npos ? text.size() : comma;
        const std::string item = text.substr(pos, end - pos);
        const size_t colon = item.find(':');
        if (colon != std::string::npos) {
            std::string name = item.substr(colon + 1);
            double length = 0.2;
            if (const size_t second = name.find(':'); second != std::string::npos) {
                length = std::atof(name.substr(second + 1).c_str());
                name.resize(second);
            }
            const double at = std::atof(item.substr(0, colon).c_str());
            for (const auto& [known, bit] : kNames) {
                if (name == known) presses.push_back({at, bit, length});
            }
            if (name == "stickup") presses.push_back({at, 0, length, 0, 1});
            if (name == "stickdown") presses.push_back({at, 0, length, 0, -1});
            if (name == "stickleft") presses.push_back({at, 0, length, -1, 0});
            if (name == "stickright") presses.push_back({at, 0, length, 1, 0});
        }
        pos = end + 1;
    }
    return presses;
}

std::vector<ScriptedPress> load_script() {
    const char* script = std::getenv("SSAPORT_INPUT_SCRIPT");
    return script ? parse_script(script) : std::vector<ScriptedPress>{};
}

// Looks for SSAPORT_INPUT_FILE a few times a second and adds what it asks for.
void read_input_file(std::vector<ScriptedPress>& script, double now) {
    static const char* path = std::getenv("SSAPORT_INPUT_FILE");
    static double next = 0;
    if (path == nullptr || now < next) return;
    next = now + 0.2;
    std::ifstream file(path);
    if (!file) return;
    std::string text;
    std::getline(file, text);
    file.close();
    std::remove(path);
    for (ScriptedPress press : parse_script(text)) {
        press.at += now;
        script.push_back(press);
    }
}

// What the script holds down now, added to the player's own input.
void add_scripted_input(uint32_t& buttons, float& stick_x, float& stick_y) {
    static std::vector<ScriptedPress> script = load_script();
    static const auto start = std::chrono::steady_clock::now();
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    read_input_file(script, t);
    for (const ScriptedPress& press : script) {
        if (t < press.at || t >= press.at + press.length) continue;
        buttons |= press.button;
        if (press.x != 0) stick_x = press.x;
        if (press.y != 0) stick_y = press.y;
    }
}

// ------------------------------------------------------------------- vpad
constexpr int32_t kVpadOk = 0;
constexpr int32_t kVpadNoController = -2;

struct Vec2 { be<float> x, y; };
struct Vec3 { be<float> x, y, z; };
struct TouchData { be<uint16_t> x, y, touched, validity; };
struct VPADStatus {
    be<uint32_t> hold, trigger, release;
    Vec2 left_stick, right_stick;
    Vec3 acceleration;
    be<float> acc_magnitude, acc_variation;
    Vec2 acc_xy;
    Vec3 gyro, angle;
    int8_t error;
    uint8_t pad1;
    TouchData touch, touch_processed1, touch_processed2;
    uint8_t pad2[2];
    Vec3 direction[3];
    uint8_t headphone;
    uint8_t pad3[3];
    Vec3 magnet;
    uint8_t volume, battery, mic, volume_ex;
    uint8_t pad4[8];
};
static_assert(sizeof(VPADStatus) == 0xAC);

void VPADInit() {}

int32_t VPADRead(int32_t channel, VPADStatus* status, uint32_t count, be<int32_t>* error) {
    if (channel != 0 || count == 0 || status == nullptr) {
        if (error) *error = kVpadNoController;
        return 0;
    }
    std::lock_guard lock(g_input_mutex);
    std::memset(status, 0, sizeof(VPADStatus));
    uint32_t hold = g_gamepad.buttons;
    float left_x = g_gamepad.left_x, left_y = g_gamepad.left_y;
    add_scripted_input(hold, left_x, left_y);
    float right_x = g_gamepad.right_x, right_y = g_gamepad.right_y;
    if (picker::take_input(hold, left_x, left_y)) { // the Skylander picker has the controls
        hold = 0;
        left_x = left_y = right_x = right_y = 0;
    }
    status->hold = hold;
    status->trigger = hold & ~g_previous_hold;
    status->release = g_previous_hold & ~hold;
    g_previous_hold = hold;
    status->left_stick = {left_x, left_y};
    status->right_stick = {right_x, right_y};
    // A GamePad lying flat and still: gravity on -Z (in g), identity frame.
    status->acceleration = {0.0f, 0.0f, -1.0f};
    status->acc_magnitude = 1.0f;
    status->direction[0] = {1.0f, 0.0f, 0.0f};
    status->direction[1] = {0.0f, 1.0f, 0.0f};
    status->direction[2] = {0.0f, 0.0f, 1.0f};
    status->battery = 0xC0;
    status->volume = 0xFF;
    status->volume_ex = 0xFF;
    if (error) *error = kVpadOk;
    return 1;
}

void VPADSetBtnRepeat(int32_t, float, float) {}
void VPADSetAccParam(int32_t, float, float) {}
int32_t VPADControlMotor(int32_t, uint32_t, uint32_t) { return 0; }
void VPADStopMotor(int32_t) {}

// Touch is not provided; calibrated output equals the raw point.
void VPADGetTPCalibratedPoint(int32_t, TouchData* out, const TouchData* in) {
    if (out && in) *out = *in;
}

// --------------------------------------------------------------- padscore
constexpr int32_t kWpadNoController = -1;

uint32_t g_connect_callbacks[7]{};

void WPADRegisterAllocator(uint32_t, uint32_t) {}
void KPADInit() {}
void KPADShutdown() {}
uint32_t KPADSetConnectCallback(uint32_t channel, uint32_t callback) {
    if (channel >= 7) return 0;
    const uint32_t previous = g_connect_callbacks[channel];
    g_connect_callbacks[channel] = callback;
    return previous;
}
uint32_t KPADRead(int32_t, uint32_t, uint32_t) { return 0; } // no samples
int32_t KPADReadEx(int32_t, uint32_t, uint32_t, be<int32_t>* error) {
    if (error) *error = kWpadNoController;
    return 0;
}
int32_t WPADProbe(int32_t, be<uint32_t>* type) {
    if (type) *type = 0xFDu; // no device
    return kWpadNoController;
}
void WPADRead(int32_t, uint8_t* status) {
    if (status) std::memset(status, 0, 0x2A);
}
int32_t WPADSetDataFormat(int32_t, uint32_t) { return kWpadNoController; }
void WPADControlMotor(int32_t, uint32_t) {}
int32_t WPADEnableURCC(int32_t) { return 0; }
void WPADDisconnect(int32_t) {}
void KPADEnableDPD(int32_t) {}
void KPADDisableDPD(int32_t) {}

} // namespace

void set_gamepad_state(const GamepadState& state) {
    std::lock_guard lock(g_input_mutex);
    g_gamepad = state;
}

CAFE_EXPORT(vpad, VPADInit, VPADInit);
CAFE_EXPORT(vpad, VPADRead, VPADRead);
CAFE_EXPORT(vpad, VPADSetBtnRepeat, VPADSetBtnRepeat);
CAFE_EXPORT(vpad, VPADSetAccParam, VPADSetAccParam);
CAFE_EXPORT(vpad, VPADControlMotor, VPADControlMotor);
CAFE_EXPORT(vpad, VPADStopMotor, VPADStopMotor);
CAFE_EXPORT(vpad, VPADGetTPCalibratedPoint, VPADGetTPCalibratedPoint);

CAFE_EXPORT(padscore, WPADRegisterAllocator, WPADRegisterAllocator);
CAFE_EXPORT(padscore, KPADInit, KPADInit);
CAFE_EXPORT(padscore, KPADShutdown, KPADShutdown);
CAFE_EXPORT(padscore, KPADSetConnectCallback, KPADSetConnectCallback);
CAFE_EXPORT(padscore, KPADRead, KPADRead);
CAFE_EXPORT(padscore, KPADReadEx, KPADReadEx);
CAFE_EXPORT(padscore, WPADProbe, WPADProbe);
CAFE_EXPORT(padscore, WPADRead, WPADRead);
CAFE_EXPORT(padscore, WPADSetDataFormat, WPADSetDataFormat);
CAFE_EXPORT(padscore, WPADControlMotor, WPADControlMotor);
CAFE_EXPORT(padscore, WPADEnableURCC, WPADEnableURCC);
CAFE_EXPORT(padscore, WPADDisconnect, WPADDisconnect);
CAFE_EXPORT(padscore, KPADEnableDPD, KPADEnableDPD);
CAFE_EXPORT(padscore, KPADDisableDPD, KPADDisableDPD);

} // namespace cafe::os
