#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <commdlg.h>
#include <shellapi.h>

#define VK_USE_PLATFORM_WIN32_KHR
#include "host/window.h"

#include "cafe/runtime.h"
#include "host/input.h"
#include "host/picker.h"
#include "portal/portal.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace cafe::host {
namespace {

HWND g_window = nullptr;
std::atomic<uint32_t> g_width{1280}, g_height{720};
std::atomic<float> g_window_refresh{60.0f};

// The current refresh rate of one monitor (null: the primary), 0 if unknown.
float refresh_of(const wchar_t* device) {
    DEVMODEW mode{};
    mode.dmSize = sizeof mode;
    if (!EnumDisplaySettingsW(device, ENUM_CURRENT_SETTINGS, &mode) || mode.dmDisplayFrequency <= 1) {
        return 0.0f;
    }
    return static_cast<float>(mode.dmDisplayFrequency);
}

// The window's monitor: it moves with the window (and its mode may change).
void update_window_refresh() {
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;
    if (!GetMonitorInfoW(MonitorFromWindow(g_window, MONITOR_DEFAULTTOPRIMARY), &info)) return;
    if (const float hz = refresh_of(info.szDevice); hz > 0.0f) g_window_refresh = hz;
}

// ------------------------------------------------------------ Monitors
BOOL CALLBACK add_monitor(HMONITOR monitor, HDC, LPRECT, LPARAM list) {
    reinterpret_cast<std::vector<HMONITOR>*>(list)->push_back(monitor);
    return TRUE;
}

std::vector<HMONITOR> monitors() {
    std::vector<HMONITOR> all;
    EnumDisplayMonitors(nullptr, nullptr, add_monitor, reinterpret_cast<LPARAM>(&all));
    return all;
}

// ------------------------------------------------------------ Frame rate
// SSAPORT_SHOW_FPS: a small label over the game's top left corner.
std::atomic<uint32_t> g_pictures{0};
HWND g_fps = nullptr;

void update_fps() {
    static const bool wanted = std::getenv("SSAPORT_SHOW_FPS") != nullptr;
    static ULONGLONG since = GetTickCount64();
    static wchar_t text[32] = L"";
    if (!wanted || !IsWindowVisible(g_window)) return;
    const ULONGLONG now = GetTickCount64();
    if (now - since < 500) return;
    swprintf_s(text, L"%.0f FPS", g_pictures.exchange(0) * 1000.0 / double(now - since));
    since = now;
    if (!g_fps) {
        g_fps = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT, L"STATIC",
                                nullptr, WS_POPUP | SS_CENTER | SS_CENTERIMAGE, 0, 0, 96, 30, g_window,
                                nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!g_fps) return;
        SetLayeredWindowAttributes(g_fps, 0, 215, LWA_ALPHA);
        SendMessageW(g_fps, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(SYSTEM_FIXED_FONT)), FALSE);
    }
    POINT corner{0, 0};
    ClientToScreen(g_window, &corner);
    SetWindowTextW(g_fps, text);
    SetWindowPos(g_fps, nullptr, corner.x + 8, corner.y + 8, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

// ------------------------------------------------------------ Portal menu
constexpr UINT kMenuOpen = 1, kMenuRemoveAll = 2, kMenuCharacter = 100;
HMENU g_characters = nullptr;

HMENU create_menu() {
    const HMENU bar = CreateMenu(), portal_menu = CreatePopupMenu();
    g_characters = CreatePopupMenu();
    for (int id = 0; id < portal::kCharacterCount; ++id) {
        wchar_t name[64];
        MultiByteToWideChar(CP_UTF8, 0, portal::kCharacters[id], -1, name, 64);
        // Two columns, so the list fits on a small screen.
        const UINT column = id == (portal::kCharacterCount + 1) / 2 ? MF_MENUBARBREAK : 0;
        AppendMenuW(g_characters, MF_STRING | column, kMenuCharacter + id, name);
    }
    AppendMenuW(portal_menu, MF_POPUP, reinterpret_cast<UINT_PTR>(g_characters),
                L"Skylanders (click to place or remove)");
    AppendMenuW(portal_menu, MF_STRING, kMenuOpen, L"Load a figure file...");
    AppendMenuW(portal_menu, MF_STRING, kMenuRemoveAll, L"Remove all figures");
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(portal_menu), L"&Portal");
    return bar;
}

void report(const std::string& error) {
    log("portal: %s", error.c_str());
    wchar_t text[1024];
    MultiByteToWideChar(CP_UTF8, 0, error.c_str(), -1, text, 1024);
    text[1023] = 0;
    MessageBoxW(g_window, text, L"Portal of Power", MB_ICONWARNING);
}

void place_file(const wchar_t* path) {
    std::string error;
    if (!portal::place_file(path, error)) report(error);
}

void choose_file() {
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = g_window;
    dialog.lpstrFilter = L"Skylander figures\0*.sky;*.bin;*.dump;*.dmp\0All files\0*.*\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog)) place_file(path);
}

void menu_command(UINT command) {
    if (command == kMenuOpen) {
        choose_file();
    } else if (command == kMenuRemoveAll) {
        portal::remove_all();
    } else if (command >= kMenuCharacter &&
               command < kMenuCharacter + portal::kCharacterCount) {
        std::string error;
        if (!portal::toggle_character(int(command - kMenuCharacter), error)) report(error);
    }
}

// ------------------------------------------------------------ Full screen
// The game starts full screen: no title bar, no menu, the whole monitor. F11
// (or Alt+Enter) switches to a window, which has the Portal menu.
HMENU g_menu = nullptr;
bool g_fullscreen = false;
WINDOWPLACEMENT g_windowed{sizeof(WINDOWPLACEMENT)};
// The window stays hidden until the game's first picture is on its way: a
// window shown earlier is white for a moment, and the launcher keeps its
// "waiting" screen up until a window appears.
std::atomic<bool> g_shown{false};
constexpr ULONGLONG kShowAnyway = 20000; // ms, should no picture ever come

void set_fullscreen(bool on) {
    if (on == g_fullscreen) return;
    g_fullscreen = on;
    if (on) {
        MONITORINFO monitor{sizeof monitor};
        GetMonitorInfoW(MonitorFromWindow(g_window, MONITOR_DEFAULTTONEAREST), &monitor);
        GetWindowPlacement(g_window, &g_windowed);
        SetMenu(g_window, nullptr);
        SetWindowLongPtrW(g_window, GWL_STYLE, WS_POPUP | (g_shown ? WS_VISIBLE : 0));
        const RECT& r = monitor.rcMonitor;
        SetWindowPos(g_window, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    } else {
        SetWindowLongPtrW(g_window, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetMenu(g_window, g_menu);
        SetWindowPlacement(g_window, &g_windowed);
        SetWindowPos(g_window, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_COMMAND:
        menu_command(LOWORD(wparam));
        return 0;
    case WM_INITMENUPOPUP:
        for (int id = 0; id < portal::kCharacterCount; ++id) {
            CheckMenuItem(g_characters, kMenuCharacter + id,
                          portal::is_on_portal(id) ? MF_CHECKED : MF_UNCHECKED);
        }
        return 0;
    case WM_DROPFILES: {
        const auto drop = reinterpret_cast<HDROP>(wparam);
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            wchar_t path[MAX_PATH];
            if (DragQueryFileW(drop, i, path, MAX_PATH)) place_file(path);
        }
        DragFinish(drop);
        return 0;
    }
    case WM_SIZE:
        if (wparam != SIZE_MINIMIZED) {
            g_width = std::max<uint32_t>(LOWORD(lparam), 1);
            g_height = std::max<uint32_t>(HIWORD(lparam), 1);
        }
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_EXITSIZEMOVE:
        update_window_refresh();
        break;
    case WM_KEYDOWN:
        if (wparam == VK_F11) set_fullscreen(!g_fullscreen);
        break;
    case WM_SYSKEYDOWN:
        if (wparam == VK_RETURN) {
            set_fullscreen(!g_fullscreen);
            return 0;
        }
        break;
    case WM_SETCURSOR:
        if (g_fullscreen && LOWORD(lparam) == HTCLIENT) {
            SetCursor(nullptr); // no mouse arrow over the game
            return TRUE;
        }
        break;
    case WM_ERASEBKGND: {
        // Vulkan draws the whole window; black until it has.
        static const HBRUSH black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        static int painted = 0;
        if (painted < 2) {
            RECT area;
            GetClientRect(window, &area);
            FillRect(reinterpret_cast<HDC>(wparam), &area, black);
            ++painted;
        }
        return 1;
    }
    case WM_CLOSE:
        PostQuitMessage(0); // the process exits with the window still in place
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

} // namespace

bool open_window(const wchar_t* title) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW window_class{};
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // the arrow
    window_class.hIcon = LoadIconW(window_class.hInstance, MAKEINTRESOURCEW(1)); // none without game/icon
    window_class.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    window_class.lpszClassName = L"SSAPort";
    if (!RegisterClassW(&window_class)) {
        log("note: no window: cannot register the window class (error %lu)", GetLastError());
        return false;
    }
    // The largest multiple of 640x360 that leaves room on the desktop.
    const int screen_w = GetSystemMetrics(SM_CXSCREEN), screen_h = GetSystemMetrics(SM_CYSCREEN);
    const int fit = std::max(1, std::min((screen_w - 64) / 640, (screen_h - 128) / 360));
    RECT frame{0, 0, 640 * fit, 360 * fit};
    AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, TRUE); // TRUE: has a menu
    // SSAPORT_WINDOW_SIZE=1920x1080: that size instead.
    int wanted_w = 0, wanted_h = 0;
    if (const char* size = std::getenv("SSAPORT_WINDOW_SIZE");
        size && sscanf_s(size, "%dx%d", &wanted_w, &wanted_h) == 2 && wanted_w >= 640 && wanted_h >= 360) {
        frame = {0, 0, wanted_w, wanted_h};
        AdjustWindowRect(&frame, WS_OVERLAPPEDWINDOW, TRUE);
    }
    // SSAPORT_MONITOR=2: on that screen (from 1); else where Windows puts it.
    int x = CW_USEDEFAULT, y = CW_USEDEFAULT;
    if (const char* number = std::getenv("SSAPORT_MONITOR")) {
        const std::vector<HMONITOR> all = monitors();
        const int index = std::atoi(number) - 1;
        MONITORINFO info{sizeof info};
        if (index >= 0 && index < int(all.size()) && GetMonitorInfoW(all[index], &info)) {
            x = info.rcWork.left + 32;
            y = info.rcWork.top + 32;
        }
    }
    g_menu = create_menu();
    g_window = CreateWindowExW(0, window_class.lpszClassName, title, WS_OVERLAPPEDWINDOW, x, y,
                               frame.right - frame.left, frame.bottom - frame.top, nullptr, g_menu,
                               window_class.hInstance, nullptr);
    if (!g_window) {
        log("note: no window: cannot create it (error %lu)", GetLastError());
        return false;
    }
    DragAcceptFiles(g_window, TRUE);
    // SSAPORT_WINDOWED=1 starts in a window (test runs).
    if (!std::getenv("SSAPORT_WINDOWED")) set_fullscreen(true);
    update_window_refresh();
    log("window opened: %ux%u", g_width.load(), g_height.load());
    return true;
}

bool window_open() { return g_window != nullptr; }

std::vector<std::string> monitor_names() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    std::vector<std::string> names;
    for (const HMONITOR monitor : monitors()) {
        MONITORINFO info{sizeof info};
        GetMonitorInfoW(monitor, &info);
        names.push_back(std::to_string(info.rcMonitor.right - info.rcMonitor.left) + "x" +
                        std::to_string(info.rcMonitor.bottom - info.rcMonitor.top) +
                        (info.dwFlags & MONITORINFOF_PRIMARY ? " (main)" : ""));
    }
    return names;
}

void count_picture() { ++g_pictures; }

void show_window() {
    if (!g_window || g_shown.exchange(true)) return;
    // From any thread: the window's own thread does the showing.
    ShowWindowAsync(g_window, SW_SHOW);
}

bool run_event_loop(const std::function<bool()>& finished) {
    const ULONGLONG started = GetTickCount64();
    bool front = false;
    while (!finished()) {
        if (!g_shown && GetTickCount64() - started > kShowAnyway) show_window();
        if (!front && g_shown && IsWindowVisible(g_window)) {
            front = true;
            SetForegroundWindow(g_window);
        }
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) return false;
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        poll_input(GetForegroundWindow() == g_window);
        picker::tick(g_window);
        update_fps();
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 8, QS_ALLINPUT);
    }
    return true;
}

std::vector<const char*> vulkan_instance_extensions() {
    return {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
}

VkSurfaceKHR create_vulkan_surface(VkInstance instance) {
    VkWin32SurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    info.hinstance = GetModuleHandleW(nullptr);
    info.hwnd = g_window;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    const VkResult result = vkCreateWin32SurfaceKHR(instance, &info, nullptr, &surface);
    if (result != VK_SUCCESS) {
        fatal("cannot create a Vulkan surface for the window (%d)", static_cast<int>(result));
    }
    return surface;
}

void drawable_size(uint32_t& width, uint32_t& height) {
    width = g_width;
    height = g_height;
}

void display_size(uint32_t& width, uint32_t& height) {
    width = static_cast<uint32_t>(GetSystemMetrics(SM_CXSCREEN));
    height = static_cast<uint32_t>(GetSystemMetrics(SM_CYSCREEN));
}

float display_refresh_rate() {
    const float hz = refresh_of(nullptr);
    return hz > 0.0f ? hz : 60.0f;
}

float window_refresh_rate() { return g_window_refresh; }

} // namespace cafe::host
