#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#ifdef _WIN32
#include <objidl.h>
#include <shlobj.h>
#include <windowsx.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

using std::max; // gdiplus.h uses the min and max that NOMINMAX takes away
using std::min;
#include <gdiplus.h>

#include "cafe/input.h"
#include "cafe/runtime.h"
#include "host/picker.h"
#include "host/window.h"
#include "portal/portal.h"
#include "portal/variants.h"
#ifndef _WIN32
#include "linux/overlay.h"
#endif

namespace cafe::picker {
namespace {

namespace vpad = os::vpad;
using portal::Variant;
using portal::kVariants;

// -------------------------------------------------- what the game is doing
// Read from the game's own memory (this build of the game only, which is the
// only one the port runs). The first word points at the text on screen that was
// made last; at the "please put a Skylander on the Portal" screen that is the
// message, which starts "Player 1:" and a new line in every language.
constexpr uint32_t kLastText = 0x101301F4;    // its characters are at +0x18, UTF-16
constexpr uint32_t kOverlayUp = 0x106F4F40;   // 1: a screen over the game
constexpr uint32_t kGameState = 0x10130AE4;   // only for the log
constexpr ULONGLONG kOpenDelay = 400;         // ms the request must last

uint32_t guest_word(uint32_t address) {
    if (!guest_memory_committed(address, 4)) return 0;
    uint32_t value;
    std::memcpy(&value, guest_pointer(address), 4);
    return __builtin_bswap32(value);
}

// Whether that text is addressed to player 1: a first line with a 1 in it that
// ends with a colon.
bool player_one_message() {
    const uint32_t widget = guest_word(kLastText);
    const uint32_t text = widget ? guest_word(widget + 0x18) : 0;
    if (!text) return false;
    bool one = false;
    char16_t last = 0;
    for (uint32_t i = 0; i < 40; ++i) {
        const uint32_t at = text + i * 2;
        if (!guest_memory_committed(at, 2)) return false;
        const uint8_t* bytes = static_cast<const uint8_t*>(guest_pointer(at));
        const char16_t c = char16_t(bytes[0] << 8 | bytes[1]);
        if (c == u'\n') return one && (last == u':' || last == u'\uFF1A');
        if (c == 0) return false;
        one = one || c == u'1';
        last = c;
    }
    return false;
}

bool game_asks() {
    return guest_word(kOverlayUp) == 1 && !portal::has_skylander() && player_one_message();
}

// ------------------------------------------------------------------ input
std::atomic<uint32_t> g_held{0}; // vpad bits, the left stick added as arrows
std::atomic<bool> g_open{false}, g_swallow{false};

// ------------------------------------------------------------------ settings
// settings.toml, through the environment (settings.cpp).
struct Options {
    bool by_itself, owned_only, home, start, sticks, quick_swap;
};

const Options& options() {
    static const Options value = [] {
        const auto on = [](const char* name) {
            const char* v = std::getenv(name);
            return !v || *v != '0';
        };
        const char* owned = std::getenv("SSAPORT_PICKER_OWNED");
        const char* chosen = std::getenv("SSAPORT_PICKER_BUTTONS");
        const std::string buttons = chosen ? chosen : "home+sticks";
        // ("home+sticks", what it starts with, is all of them.)
        const bool all = buttons == "home+sticks";
        const auto has = [&](const char* name) { return all || buttons.find(name) != std::string::npos; };
        return Options{on("SSAPORT_PICKER_AUTO"), owned && *owned == '1', has("home"), has("start"), has("sticks"),
                       on("SSAPORT_QUICK_SWAP")};
    }();
    return value;
}

// Back + Square (Back + X): the Skylander used before.
constexpr uint32_t kQuickSwap = vpad::kMinus | vpad::kX;
// What opens the menu besides the Home button: Select + Start as in the other games, or both sticks.
constexpr uint32_t kSelectStart = vpad::kMinus | vpad::kPlus, kBothSticks = vpad::kStickL | vpad::kStickR;
bool opening_buttons(uint32_t held) {
    return (options().start && (held & kSelectStart) == kSelectStart) ||
           (options().sticks && (held & kBothSticks) == kBothSticks);
}

// ------------------------------------------------------------------ state
// In the order the menu shows them.
enum Element { kMagic, kEarth, kWater, kFire, kTech, kUndead, kLife, kAir, kElementCount };
constexpr const wchar_t* kElements[] = {L"Magic", L"Earth",  L"Water", L"Fire",
                                        L"Tech",  L"Undead", L"Life",  L"Air"};
const Gdiplus::Color kElementColors[] = {
    {255, 165, 85, 215},  {255, 170, 125, 75}, {255, 45, 135, 225}, {255, 235, 90, 45},
    {255, 230, 155, 40},  {255, 120, 120, 140}, {255, 95, 185, 70}, {255, 70, 190, 215},
};
const Gdiplus::Color kItemColor{255, 215, 165, 55};
enum Tab { kRecent, kSkylanders, kSidekicks, kItems, kTabs };
constexpr const wchar_t* kTabNames[] = {L"Recent", L"Spyro's Adventure", L"Sidekicks", L"Magic Items"};
constexpr int kColumns = 6, kRows = 2, kVersionRows = 5;
constexpr float kWidth = 1600, kHeight = 900; // the layout's own units

struct Card {
    std::vector<int> versions; // indices into kVariants
    int shown = 0;             // the one pictured: the version last used
};

#ifdef _WIN32
HWND g_window = nullptr, g_owner = nullptr;
#endif
RECT g_placed{};
int g_tab = kSkylanders, g_element = kMagic, g_selected = 0, g_top = 0;
std::vector<Card> g_cards;
std::vector<int> g_recent; // indices into kVariants, newest first
bool g_versions = false;   // "Which version?" is up
int g_version = 0, g_version_top = 0;
bool g_auto = false, g_dismissed = false;

// The first Legendary figures have numbers of their own: their character's + 400.
int character_of(const Variant& v) { return v.id >= 400 ? v.id - 400 : v.id; }

using portal::Kind;

// -1 for a magic item.
int element_of(const Variant& v) {
    switch (portal::kind_of(v.id)) {
    case Kind::Item: return -1;
    case Kind::Sidekick: return v.id == 505 ? kEarth : v.id == 514 ? kWater : v.id == 519 ? kTech : kLife;
    default: break;
    }
    const int id = character_of(v);
    if (id == 28) return kMagic; // Dark Spyro
    if (id >= 29) return kUndead; // Hex, Chop Chop, Ghost Roaster, Cynder
    static constexpr int kByFour[] = {kAir, kEarth, kFire, kWater, kMagic, kTech, kLife};
    return kByFour[id / 4];
}

Gdiplus::Color color_of(const Variant& v) {
    const int element = element_of(v);
    return element < 0 ? kItemColor : kElementColors[element];
}

std::wstring wide(const char* text) {
    wchar_t out[128];
    MultiByteToWideChar(CP_UTF8, 0, text, -1, out, 128);
    out[127] = 0;
    return out;
}

int recent_rank(int variant) {
    const auto found = std::find(g_recent.begin(), g_recent.end(), variant);
    return int(found - g_recent.begin());
}

std::filesystem::path file_of(int variant) {
    const Variant& v = kVariants[variant];
    return portal::figure_path(v.id, v.variant, v.name);
}

// "Level 4 - 230 gold" for a figure that has been played with; read once while
// the menu is open.
std::map<int, std::wstring> g_progress;
const std::wstring& progress_of(int variant) {
    const auto [at, added] = g_progress.try_emplace(variant);
    if (added && portal::kind_of(kVariants[variant].id) == Kind::Skylander) {
        int level = 0, gold = 0;
        if (portal::figure_progress(file_of(variant), level, gold)) {
            at->second = L"Level " + std::to_wstring(level) + L"  \u00B7  " + std::to_wstring(gold) + L" gold";
        }
    }
    return at->second;
}

void find_recent() {
    std::vector<std::pair<std::filesystem::file_time_type, int>> used;
    for (int i = 0; i < int(std::size(kVariants)); ++i) {
        std::error_code error;
        const auto time = std::filesystem::last_write_time(file_of(i), error);
        if (!error) used.push_back({time, i});
    }
    std::sort(used.rbegin(), used.rend());
    g_recent.clear();
    for (const auto& entry : used) g_recent.push_back(entry.second);
}

bool listed(int variant) {
    std::error_code error;
    return !options().owned_only || std::filesystem::exists(file_of(variant), error);
}

void fill_list() {
    g_cards.clear();
    if (g_tab == kRecent) {
        for (int i : g_recent) g_cards.push_back({{i}, i});
    } else {
        std::map<int, size_t> characters; // a character's card
        for (int i = 0; i < int(std::size(kVariants)); ++i) {
            if (!listed(i)) continue;
            const Variant& v = kVariants[i];
            const Kind kind = portal::kind_of(v.id);
            if (g_tab != kSkylanders) {
                if (kind == (g_tab == kItems ? Kind::Item : Kind::Sidekick)) g_cards.push_back({{i}, i});
                continue;
            }
            if (kind != Kind::Skylander || element_of(v) != g_element) continue;
            const auto [at, added] = characters.try_emplace(character_of(v), g_cards.size());
            if (added) g_cards.push_back({{}, i});
            Card& card = g_cards[at->second];
            card.versions.push_back(i);
            if (recent_rank(i) < recent_rank(card.shown)) card.shown = i;
        }
    }
    g_selected = g_top = 0;
    g_versions = false;
}

#ifdef _WIN32
void redraw() {
    if (g_window) InvalidateRect(g_window, nullptr, FALSE);
}
void hide_window() { ShowWindow(g_window, SW_HIDE); }
#else
bool g_redraw = false; // at the end of the tick
void redraw() { g_redraw = true; }
void hide_window() { host::overlay::hide(host::overlay::kMenu); }
#endif

void close(bool by_player) {
    if (!g_open) return;
    g_swallow = true; // until the buttons are let go
    g_open = false;
    if (by_player && g_auto) g_dismissed = true;
    hide_window();
}

void select(int index) {
    if (g_cards.empty()) return;
    g_selected = std::clamp(index, 0, int(g_cards.size()) - 1);
    const int row = g_selected / kColumns;
    g_top = std::clamp(g_top, row - kRows + 1, row);
    redraw();
}

void select_version(int index) {
    g_version = std::clamp(index, 0, int(g_cards[g_selected].versions.size()) - 1);
    g_version_top = std::clamp(g_version_top, g_version - kVersionRows + 1, g_version);
    redraw();
}

void change_tab(int to) {
    const bool back = to < g_tab;
    g_tab = (to + kTabs) % kTabs;
    if (g_tab == kRecent && g_recent.empty()) g_tab = back ? kItems : kSkylanders;
    fill_list();
    redraw();
}

void change_element(int to) {
    if (g_tab != kSkylanders) return;
    g_element = (to + kElementCount) % kElementCount;
    fill_list();
    redraw();
}

bool on_portal(int variant) {
    return portal::is_placed(file_of(variant));
}

// Puts the figure on the portal, or takes it off if it is there already (the
// menu then stays up).
void place(int variant) {
    const Variant& v = kVariants[variant];
    std::string error;
    if (on_portal(variant)) {
        portal::remove_file(file_of(variant));
        g_versions = false;
        redraw();
        return;
    }
    // The picker is player 1's: one Skylander, one sidekick and one magic item.
    portal::remove_kind(portal::kind_of(v.id));
    if (!portal::place_variant(v.id, v.variant, v.name, error)) {
        log("portal: %s", error.c_str());
    }
    close(false);
}

// Cross or a click on a card: places it, or first asks which version.
void choose() {
    if (g_cards.empty()) return;
    const Card& card = g_cards[g_selected];
    if (g_versions) {
        place(card.versions[g_version]);
    } else if (card.versions.size() == 1) {
        place(card.versions.front());
    } else {
        g_versions = true;
        g_version_top = 0;
        select_version(int(std::find(card.versions.begin(), card.versions.end(), card.shown) -
                           card.versions.begin()));
    }
}

// --------------------------------------------------------------- pictures
// The portraits and element symbols the launcher's games took from the owner's
// discs: Documents\Skylanders\Pictures\<game>\<id>-<variant>.png and
// element-<name>.png. Without them a figure shows its initials.
Gdiplus::Bitmap* picture(const std::wstring& name) {
    static const std::vector<std::filesystem::path> folders = [] {
        std::vector<std::filesystem::path> found;
#ifdef _WIN32
        PWSTR documents = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &documents))) {
            std::error_code error;
            const auto root = std::filesystem::path(documents) / L"Skylanders" / L"Pictures";
            for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
                if (it->is_directory(error)) found.push_back(it->path());
            }
        }
        CoTaskMemFree(documents);
#else
        // Linux: where the launcher keeps its Skylanders folder (it says so), else as it does by itself.
        std::filesystem::path root;
        if (const char* folder = std::getenv("SSAPORT_PICTURES")) {
            root = folder;
        } else if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data) {
            root = std::filesystem::path(data) / "Skylanders/Pictures";
        } else if (const char* home = std::getenv("HOME")) {
            root = std::filesystem::path(home) / ".local/share/Skylanders/Pictures";
        }
        std::error_code error;
        for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
            if (it->is_directory(error)) found.push_back(it->path());
        }
#endif
        return found;
    }();
    static std::map<std::wstring, std::unique_ptr<Gdiplus::Bitmap>> loaded;
    const auto [at, added] = loaded.try_emplace(name);
    if (added) {
        for (const auto& folder : folders) {
            std::error_code error;
            const auto path = folder / name;
            if (!std::filesystem::exists(path, error)) continue;
#ifdef _WIN32
            auto bitmap = std::make_unique<Gdiplus::Bitmap>(path.c_str());
            if (bitmap->GetLastStatus() != Gdiplus::Ok) continue;
#else
            auto bitmap = Gdiplus::load_picture(path.c_str());
            if (!bitmap) continue;
#endif
            at->second = std::move(bitmap);
            break;
        }
    }
    return at->second.get();
}

// ---------------------------------------------------------------- drawing
using namespace Gdiplus;

#ifdef _WIN32
void round_path(GraphicsPath& path, const RectF& r, float radius) {
    const float d = radius * 2;
    path.AddArc(r.X, r.Y, d, d, 180, 90);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    path.CloseFigure();
}

void fill_round(Graphics& g, const RectF& r, float radius, const Color& color) {
    GraphicsPath path;
    round_path(path, r, radius);
    SolidBrush brush(color);
    g.FillPath(&brush, &path);
}

void frame_round(Graphics& g, const RectF& r, float radius, const Color& color, float width) {
    GraphicsPath path;
    round_path(path, r, radius);
    Pen pen(color, width);
    g.DrawPath(&pen, &path);
}

void text(Graphics& g, const std::wstring& s, const RectF& r, float size, const Color& color,
          StringAlignment across = StringAlignmentCenter, bool bold = true) {
    FontFamily family(L"Segoe UI");
    Font font(&family, size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    StringFormat format;
    format.SetAlignment(across);
    format.SetLineAlignment(StringAlignmentCenter);
    SolidBrush brush(color);
    g.DrawString(s.c_str(), -1, &font, r, &format, &brush);
}

void fill_ellipse(Graphics& g, const RectF& r, const Color& color) {
    SolidBrush brush(color);
    g.FillEllipse(&brush, r);
}

void draw_picture(Graphics& g, Bitmap* art, const RectF& r) { g.DrawImage(art, r); }

// Only the circle in r.
void draw_round_picture(Graphics& g, Bitmap* art, const RectF& r) {
    GraphicsPath circle;
    circle.AddEllipse(r);
    const GraphicsState state = g.Save();
    g.SetClip(&circle, CombineModeIntersect);
    g.DrawImage(art, r);
    g.Restore(state);
}
#else
void fill_round(Graphics& g, const RectF& r, float radius, const Color& color) { g.fill_round(r, radius, color); }
void frame_round(Graphics& g, const RectF& r, float radius, const Color& color, float width) {
    g.frame_round(r, radius, color, width);
}
void text(Graphics& g, const std::wstring& s, const RectF& r, float size, const Color& color,
          StringAlignment across = StringAlignmentCenter, bool bold = true) {
    g.text(s, r, size, color, across, bold);
}
void fill_ellipse(Graphics& g, const RectF& r, const Color& color) { g.ellipse(r, color); }
void draw_picture(Graphics& g, Bitmap* art, const RectF& r) { g.picture(*art, r, false); }
void draw_round_picture(Graphics& g, Bitmap* art, const RectF& r) { g.picture(*art, r, true); }
#endif

void medallion(Graphics& g, const Variant& v, float x, float y, float size) {
    fill_ellipse(g, RectF(x, y, size, size), color_of(v));
    Bitmap* art = picture(std::to_wstring(v.id) + L"-" + std::to_wstring(v.variant) + L".png");
    if (!art) art = picture(std::to_wstring(v.id) + L"-0.png");
    if (art) {
        draw_round_picture(g, art, RectF(x, y, size, size));
        return;
    }
    // The initials of the character, not of the version.
    const std::wstring base = portal::kind_of(v.id) == Kind::Skylander
                                  ? wide(portal::kCharacters[character_of(v)])
                                  : wide(v.name);
    std::wstring initials;
    for (size_t i = 0; i < base.size(); ++i) {
        if (i == 0 || base[i - 1] == L' ' || base[i - 1] == L'-') initials += base[i];
    }
    text(g, initials, RectF(x, y, size, size), size * 0.36f, Color(255, 255, 255, 255));
}

void element_icon(Graphics& g, int element, float x, float y, float size) {
    std::wstring name = kElements[element];
    name[0] = wchar_t(name[0] - L'A' + L'a');
    if (Bitmap* art = picture(L"element-" + name + L".png")) {
        draw_picture(g, art, RectF(x, y, size, size));
        return;
    }
    fill_ellipse(g, RectF(x, y, size, size), kElementColors[element]);
    text(g, name.substr(0, 1), RectF(x, y, size, size), size * 0.5f, Color(255, 255, 255, 255));
}

RectF tab_rect(int tab) {
    constexpr float kLeft[] = {502, 604, 848, 1010}, kWide[] = {90, 232, 150, 170};
    return RectF(kLeft[tab], 98, kWide[tab], 44);
}
// The chosen element is a longer button with its name.
RectF element_rect(int element) {
    const float x = 502 + element * 68.0f + (element > g_element ? 70.0f : 0.0f);
    return RectF(x, 160, element == g_element ? 128.0f : 58.0f, 58);
}
RectF card_rect(int cell) {
    return RectF(502 + (cell % kColumns) * 176.0f, 236 + (cell / kColumns) * 234.0f, 162, 220);
}
RectF version_rect(int row) { return RectF(690, 318 + row * 78.0f, 690, 68); }

// "S2" and the like, under a card's name.
std::wstring mark_of(const Variant& v) {
    if (portal::kind_of(v.id) != Kind::Skylander) return wide(v.category);
    const std::string name = v.name;
    if (const size_t at = name.find("(Series "); at != std::string::npos) {
        return L"S" + wide(name.substr(at + 8, 1).c_str());
    }
    if (name.find("LightCore") != std::string::npos) return L"LightCore";
    if (name.rfind("Legendary", 0) == 0) return L"Legendary";
    return std::string(v.category) == "Cores" ? L"S1" : wide(v.category);
}

void side_panel(Graphics& g, int variant) {
    const Variant& v = kVariants[variant];
    const int element = element_of(v);
    const Color color = color_of(v);
    fill_round(g, RectF(40, 97, 428, 696), 22, Color(255, 36, 38, 82));
    fill_round(g, RectF(40, 97, 428, 64), 22, color);
    if (element >= 0) element_icon(g, element, 54, 105, 48);
    text(g, element >= 0 ? kElements[element] : L"Magic Item", RectF(element >= 0 ? 112.0f : 62.0f, 97, 340, 64),
         28, Color(255, 255, 255, 255), StringAlignmentNear);
    fill_ellipse(g, RectF(92, 360, 324, 130), Color(90, color.GetR(), color.GetG(), color.GetB()));
    fill_ellipse(g, RectF(118, 388, 272, 100), Color(255, 55, 60, 100));
    fill_ellipse(g, RectF(150, 396, 208, 62), Color(255, 205, 195, 240));
    medallion(g, v, 134, 192, 240);
    text(g, wide(v.name), RectF(58, 506, 392, 90), 32, Color(255, 255, 255, 255));
    if (const std::wstring& progress = progress_of(variant); !progress.empty()) {
        text(g, progress, RectF(58, 730, 392, 40), 22, Color(255, 250, 200, 80));
    }
    const std::wstring tags[] = {wide(v.category), wide(v.game)};
    for (int i = 0; i < 2; ++i) {
        const RectF chip(92, 610 + i * 52.0f, 324, 40);
        fill_round(g, chip, 19, Color(255, 70, 72, 128));
        text(g, tags[i], chip, 19, Color(255, 225, 235, 250), StringAlignmentCenter, false);
    }
}

void on_badge(Graphics& g, float x, float y) {
    const RectF chip(x, y, 114, 26);
    fill_round(g, chip, 12, Color(255, 60, 165, 85));
    text(g, L"On Portal", chip, 15, Color(255, 255, 255, 255));
}

void draw_card(Graphics& g, const Card& card, const RectF& r, bool selected) {
    const Variant& v = kVariants[card.shown];
    const Color color = color_of(v);
    fill_round(g, r, 16, Color(255, BYTE(30 + color.GetR() / 6), BYTE(30 + color.GetG() / 6),
                                BYTE(55 + color.GetB() / 6)));
    if (selected) frame_round(g, r, 16, Color(255, 250, 200, 80), 6);
    medallion(g, v, r.X + 12, r.Y + 12, 138);
    if (element_of(v) >= 0) element_icon(g, element_of(v), r.X + 10, r.Y + 120, 36);
    if (card.versions.size() > 1) {
        const RectF chip(r.X + 46, r.Y + 130, 104, 24);
        fill_round(g, chip, 11, Color(220, 20, 22, 50));
        text(g, std::to_wstring(card.versions.size()) + L" versions", chip, 15, Color(255, 255, 255, 255));
    }
    const bool character = portal::kind_of(v.id) == Kind::Skylander && g_tab != kRecent;
    text(g, wide(character ? portal::kCharacters[character_of(v)] : v.name),
         RectF(r.X + 4, r.Y + 156, r.Width - 8, 40), 16, Color(255, 255, 255, 255));
    text(g, mark_of(v), RectF(r.X + 4, r.Y + 194, r.Width - 8, 20), 14, Color(255, 250, 200, 80));
    if (std::any_of(card.versions.begin(), card.versions.end(), on_portal)) on_badge(g, r.X + 24, r.Y + 6);
}

void draw_versions(Graphics& g, const Card& card) {
    fill_round(g, RectF(490, 232, 1070, 560), 1, Color(150, 10, 14, 34));
    const int count = int(card.versions.size()), rows = min(count, kVersionRows);
    const RectF box(666, 246, 738, 88 + rows * 78.0f);
    fill_round(g, box, 24, Color(255, 28, 36, 80));
    frame_round(g, box, 24, Color(255, 250, 200, 80), 3);
    text(g, L"Which version?", RectF(690, 262, 500, 44), 26, Color(255, 250, 200, 80), StringAlignmentNear);
    if (count > kVersionRows) {
        text(g, std::to_wstring(g_version + 1) + L" of " + std::to_wstring(count), RectF(1180, 262, 200, 44), 18,
             Color(255, 180, 190, 215), StringAlignmentFar);
    }
    for (int row = 0; row < rows; ++row) {
        const int index = g_version_top + row;
        const Variant& v = kVariants[card.versions[index]];
        const RectF r = version_rect(row);
        fill_round(g, r, 14, index == g_version ? Color(255, 70, 80, 125) : Color(255, 36, 46, 94));
        if (index == g_version) frame_round(g, r, 14, Color(255, 250, 200, 80), 4);
        medallion(g, v, r.X + 10, r.Y + 8, 52);
        text(g, wide(v.name), RectF(r.X + 76, r.Y + 6, r.Width - 90, 32), 22, Color(255, 255, 255, 255),
             StringAlignmentNear);
        const std::wstring& progress = progress_of(card.versions[index]);
        text(g, wide(v.category) + L"   " + wide(v.game) + (progress.empty() ? L"" : L"   " + progress),
             RectF(r.X + 76, r.Y + 38, r.Width - 90, 24), 16,
             Color(255, 190, 200, 230), StringAlignmentNear, false);
        if (on_portal(card.versions[index])) on_badge(g, r.X + r.Width - 130, r.Y + 21);
    }
}

void draw(Graphics& g) {
    g.Clear(Color(255, 22, 30, 68));
#ifdef _WIN32
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
#endif
    frame_round(g, RectF(8, 8, kWidth - 16, kHeight - 16), 34, Color(255, 120, 175, 235), 9);
    text(g, L"PORTAL OF POWER", RectF(42, 26, 700, 56), 40, Color(255, 250, 200, 80), StringAlignmentNear);
    fill_round(g, RectF(1430, 32, 126, 42), 20, Color(255, 60, 135, 240));
    text(g, L"Player 1", RectF(1430, 32, 126, 42), 20, Color(255, 255, 255, 255));

    for (int tab = 0; tab < kTabs; ++tab) {
        const RectF r = tab_rect(tab);
        const bool on = tab == g_tab;
        fill_round(g, r, 20, on ? Color(255, 250, 200, 80) : Color(255, 45, 54, 100));
        text(g, kTabNames[tab], r, 20, on ? Color(255, 30, 30, 50) : Color(255, 215, 225, 245));
    }
    if (g_tab == kSkylanders) {
        for (int element = 0; element < kElementCount; ++element) {
            const RectF r = element_rect(element);
            if (element == g_element) {
                fill_round(g, r, 28, kElementColors[element]);
                frame_round(g, r, 28, Color(255, 250, 200, 80), 4);
                text(g, kElements[element], RectF(r.X + 52, r.Y, r.Width - 56, r.Height), 18,
                     Color(255, 255, 255, 255));
            }
            element_icon(g, element, r.X + 4, r.Y + 4, 50);
        }
    }

    if (!g_cards.empty()) {
        const Card& card = g_cards[g_selected];
        side_panel(g, g_versions ? card.versions[g_version] : card.shown);
    }
    for (int cell = 0; cell < kColumns * kRows; ++cell) {
        const int index = g_top * kColumns + cell;
        if (index >= int(g_cards.size())) break;
        draw_card(g, g_cards[index], card_rect(cell), index == g_selected);
    }
    if (g_cards.empty()) {
        text(g, options().owned_only ? L"No figures here." : L"Nothing used yet.", RectF(502, 380, 1040, 60), 26, Color(255, 180, 190, 215));
    } else {
        text(g, std::to_wstring(g_selected + 1) + L" of " + std::to_wstring(g_cards.size()),
             RectF(1300, 804, 250, 28), 17, Color(255, 180, 190, 215), StringAlignmentFar);
    }
    if (g_versions) draw_versions(g, g_cards[g_selected]);
    text(g,
#ifdef _WIN32
         g_versions ? L"Cross: Place or remove      Circle: Back"
                    : L"Cross: Place or remove      Circle: Close      L2 / R2: Category      L1 / R1: Element"
                      L"      PS or touchpad: Open or close",
#else  // a Steam Deck's own buttons
         g_versions ? L"A: Place or remove      B: Back"
                    : L"A: Place or remove      B: Close      L2 / R2: Category      L1 / R1: Element"
                      L"      Both sticks: Open or close",
#endif
         RectF(46, 836, 1500, 36), 21, Color(255, 215, 225, 245), StringAlignmentNear, false);
}

#ifdef _WIN32
void paint(HWND window) {
    PAINTSTRUCT ps;
    const HDC dc = BeginPaint(window, &ps);
    RECT client;
    GetClientRect(window, &client);
    Bitmap buffer(max<int>(client.right, 1), max<int>(client.bottom, 1), PixelFormat32bppPARGB);
    {
        Graphics g(&buffer);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        g.ScaleTransform(client.right / kWidth, client.bottom / kHeight);
        draw(g);
    }
    Graphics(dc).DrawImage(&buffer, 0, 0);
    EndPaint(window, &ps);
}
#endif

void click(float x, float y) {
    if (g_versions) {
        const int rows = min(int(g_cards[g_selected].versions.size()), kVersionRows);
        for (int row = 0; row < rows; ++row) {
            if (version_rect(row).Contains(x, y)) {
                g_version = g_version_top + row;
                choose();
                return;
            }
        }
        g_versions = false; // a click beside the list
        redraw();
        return;
    }
    for (int tab = 0; tab < kTabs; ++tab) {
        if (tab_rect(tab).Contains(x, y)) {
            change_tab(tab);
            return;
        }
    }
    for (int element = 0; element < kElementCount; ++element) {
        if (g_tab == kSkylanders && element_rect(element).Contains(x, y)) {
            change_element(element);
            return;
        }
    }
    for (int cell = 0; cell < kColumns * kRows; ++cell) {
        const int index = g_top * kColumns + cell;
        if (index < int(g_cards.size()) && card_rect(cell).Contains(x, y)) {
            g_selected = index;
            choose();
            return;
        }
    }
}

#ifdef _WIN32
LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_PAINT:
        paint(window);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE; // the game window stays the one in front
    case WM_LBUTTONDOWN: {
        RECT client;
        GetClientRect(window, &client);
        click(GET_X_LPARAM(lparam) * kWidth / max<LONG>(client.right, 1),
              GET_Y_LPARAM(lparam) * kHeight / max<LONG>(client.bottom, 1));
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (g_versions) select_version(g_version + (GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? -1 : 1));
        else select(g_selected + (GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? -kColumns : kColumns));
        return 0;
    default:
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

// Over the middle of the game, following it.
void position() {
    RECT client;
    GetClientRect(g_owner, &client);
    POINT origin{};
    ClientToScreen(g_owner, &origin);
    const float scale = min(client.right * 0.9f / kWidth, client.bottom * 0.9f / kHeight);
    const int w = int(kWidth * scale), h = int(kHeight * scale);
    const RECT wanted{origin.x + (client.right - w) / 2, origin.y + (client.bottom - h) / 2, w, h};
    if (std::memcmp(&wanted, &g_placed, sizeof wanted) == 0) return;
    g_placed = wanted;
    SetWindowPos(g_window, nullptr, wanted.left, wanted.top, w, h, SWP_NOACTIVATE | SWP_NOZORDER);
    const HRGN round = CreateRoundRectRgn(0, 0, w + 1, h + 1, int(76 * scale), int(76 * scale));
    SetWindowRgn(g_window, round, TRUE); // the window owns the region now
    redraw();
}

bool create(HWND owner) {
    ULONG_PTR token;
    const GdiplusStartupInput input;
    if (GdiplusStartup(&token, &input, nullptr) != Ok) return false;
    WNDCLASSW window_class{};
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // the arrow
    window_class.lpszClassName = L"SSAPortPicker";
    RegisterClassW(&window_class);
    g_owner = owner;
    g_window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED, window_class.lpszClassName,
                               L"Portal of Power", WS_POPUP, 0, 0, 16, 9, owner, nullptr,
                               window_class.hInstance, nullptr);
    if (!g_window) return false;
    SetLayeredWindowAttributes(g_window, 0, 244, LWA_ALPHA);
    return true;
}

void show_menu() {
    position();
    ShowWindow(g_window, SW_SHOWNOACTIVATE);
}
#else
// Drawn at its size on the screen, over the middle of the game (linux/overlay.h).
void position() {
    uint32_t width, height;
    host::drawable_size(width, height);
    const float scale = min(width * 0.9f / kWidth, height * 0.9f / kHeight);
    const int w = int(kWidth * scale), h = int(kHeight * scale);
    const RECT wanted{(int(width) - w) / 2, (int(height) - h) / 2, w, h};
    if (std::memcmp(&wanted, &g_placed, sizeof wanted) == 0) return;
    g_placed = wanted;
    redraw();
}

void paint() {
    g_redraw = false;
    Bitmap picture;
    picture.width = max(int(g_placed.right), 1);
    picture.height = max(int(g_placed.bottom), 1);
    picture.rgba.resize(size_t(picture.width) * picture.height * 4);
    const float scale = picture.width / kWidth;
    Graphics g(picture, scale);
    draw(g);
    host::overlay::show(host::overlay::kMenu, {g_placed.left, g_placed.top, picture.width, picture.height,
                                               int(38 * scale), std::move(picture.rgba)});
}

void show_menu() { position(); }
bool create(HWND) { return true; }
#endif

void open(bool by_itself) {
    g_auto = by_itself;
    log("picker: opened %s", by_itself ? "by itself" : "by a button");
    portal::rescan();
    g_progress.clear();
    find_recent();
    g_tab = g_recent.empty() ? kSkylanders : kRecent;
    fill_list();
    g_open = true;
    g_placed = {};
    show_menu();
    redraw();
}

// Puts back the Skylander that was played before the one on the portal.
void quick_swap() {
    portal::rescan();
    find_recent();
    for (const int i : g_recent) {
        if (portal::kind_of(kVariants[i].id) != Kind::Skylander || on_portal(i)) continue;
        log("picker: quick swap");
        place(i);
        return;
    }
}

} // namespace

bool take_input(uint32_t hold, float stick_x, float stick_y) {
    if (stick_x < -0.5f) hold |= vpad::kLeft;
    if (stick_x > 0.5f) hold |= vpad::kRight;
    if (stick_y > 0.5f) hold |= vpad::kUp;
    if (stick_y < -0.5f) hold |= vpad::kDown;
    g_held = hold;
    if (g_open) return true;
    if (g_swallow && hold == 0) g_swallow = false;
    return g_swallow || (hold & vpad::kHome) || opening_buttons(hold) ||
           (options().quick_swap && (hold & kQuickSwap) == kQuickSwap);
}

#ifndef _WIN32
void mouse_down(float x, float y) {
    if (!g_open || g_placed.right <= 0) return;
    const float scale = g_placed.right / kWidth;
    const float at_x = (x - g_placed.left) / scale, at_y = (y - g_placed.top) / scale;
    if (at_x >= 0 && at_y >= 0 && at_x < kWidth && at_y < kHeight) click(at_x, at_y);
}

void mouse_wheel(float up) {
    if (!g_open || up == 0) return;
    if (g_versions) select_version(g_version + (up > 0 ? -1 : 1));
    else select(g_selected + (up > 0 ? -kColumns : kColumns));
}
#endif

namespace {
void update(HWND game_window) {
    static const bool ready = create(game_window);
    if (!ready) return;

    // Buttons newly pressed; arrows repeat while held.
    static uint32_t before = 0;
    static ULONGLONG repeat_at = 0;
    const uint32_t held = g_held;
    const ULONGLONG now = GetTickCount64();
    uint32_t pressed = held & ~before;
    constexpr uint32_t kArrows = vpad::kLeft | vpad::kRight | vpad::kUp | vpad::kDown;
    if (pressed & kArrows) repeat_at = now + 400;
    else if ((held & kArrows) && now >= repeat_at) {
        pressed |= held & kArrows;
        repeat_at = now + 110;
    }
    const bool toggle = (opening_buttons(held) && !opening_buttons(before)) ||
                        (options().home && (held & ~before & vpad::kHome));
    const bool swap = options().quick_swap && !g_open && (held & kQuickSwap) == kQuickSwap &&
                      (before & kQuickSwap) != kQuickSwap;
    before = held;
    if (swap) quick_swap();

    // In the log, so that a prompt the picker missed can be looked up afterwards.
    static uint64_t seen = ~uint64_t{0};
    const uint32_t state = guest_word(kGameState), overlay = guest_word(kOverlayUp);
    const bool message = player_one_message(), empty = !portal::has_skylander();
    const uint64_t words = uint64_t{state} << 34 | uint64_t{overlay} << 2 | uint64_t{message} << 1 | uint64_t{empty};
    if (words != seen) {
        seen = words;
        log("picker: game state %u, overlay %u, player message %s, Skylander %s", state, overlay,
            message ? "yes" : "no", empty ? "none" : "on the portal");
    }

    static ULONGLONG asked_since = 0;
    const bool asks = game_asks();
    if (!asks) {
        asked_since = 0;
        g_dismissed = false;
        if (g_open && g_auto) close(false);
    } else if (asked_since == 0) {
        asked_since = now;
    } else if (options().by_itself && !g_open && !g_dismissed && now - asked_since >= kOpenDelay) {
        open(true);
        return;
    }

    if (!g_open) {
        if (toggle) open(false);
        return;
    }
    position();
    if (toggle) {
        close(true);
    } else if (g_versions) {
        if (pressed & vpad::kB) {
            g_versions = false;
            redraw();
        } else if (pressed & vpad::kA) choose();
        else if (pressed & vpad::kUp) select_version(g_version - 1);
        else if (pressed & vpad::kDown) select_version(g_version + 1);
    } else if (pressed & vpad::kB) close(true);
    else if (pressed & vpad::kA) choose();
    else if (pressed & vpad::kZL) change_tab(g_tab - 1);
    else if (pressed & vpad::kZR) change_tab(g_tab + 1);
    else if (pressed & vpad::kL) change_element(g_element - 1);
    else if (pressed & vpad::kR) change_element(g_element + 1);
    else if (pressed & vpad::kLeft) select(g_selected - 1);
    else if (pressed & vpad::kRight) select(g_selected + 1);
    else if (pressed & vpad::kUp) select(g_selected - kColumns);
    else if (pressed & vpad::kDown) select(g_selected + kColumns);
}
} // namespace

void tick(HWND__* game_window) {
    update(game_window);
#ifndef _WIN32
    if (g_open && g_redraw) paint();
#endif
}

} // namespace cafe::picker
