#include "settings.h"

#include "host/window.h"
#include "mod.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace cafe::gpu::vk {
std::vector<std::string> graphics_card_names(); // gpu/vulkan/context.cpp
}

namespace settings {
namespace {

struct Choice {
    std::string value, en, de;
};

struct Setting {
    const char* page;
    const char* name;
    const char* type; // "bool", "int", "string"
    const char* fallback;
    const char* en;
    const char* de;
    const char* help_en;
    const char* help_de;
    std::vector<Choice> options; // none: a bool
};

struct Page {
    const char* en;
    const char* de;
};

constexpr Page kPages[] = {{"Graphics", "Grafik"}, {"Frame rate", "Bildrate"}, {"Game", "Spiel"},
                           {"Portal", "Portal"},   {"Controls", "Steuerung"},  {"Extras", "Extras"}};

// The rows of the launcher's Settings screen, in the order it shows them.
std::vector<Setting> list(const std::filesystem::path& project) {
    static const std::map<std::string, const char*> kLanguageNames = {
        {"english", "English"},     {"danish", "Dansk"},   {"dutch", "Nederlands"}, {"finnish", "Suomi"},
        {"french", "Français"},     {"german", "Deutsch"}, {"italian", "Italiano"}, {"norwegian", "Norsk"},
        {"russian", "Русский"},     {"spanish", "Español"}, {"swedish", "Svenska"}};
    std::vector<Choice> languages;
    for (const std::string& name : cafe::mod::installed_languages(project)) {
        if (const auto it = kLanguageNames.find(name); it != kLanguageNames.end()) {
            languages.push_back({name, it->second, it->second});
        }
    }
    std::vector<Choice> monitors = {{"0", "Automatic", "Automatisch"}};
    for (const std::string& name : cafe::host::monitor_names()) {
        const std::string number = std::to_string(monitors.size());
        monitors.push_back({number, number + ": " + name, number + ": " + name});
    }
    std::vector<Choice> cards = {{"auto", "Automatic", "Automatisch"}};
    for (const std::string& name : cafe::gpu::vk::graphics_card_names()) cards.push_back({name, name, name});
    std::vector<Choice> volumes = {{"0", "Off", "Aus"}};
    for (int v = 10; v <= 100; v += 10) {
        const std::string text = std::to_string(v) + " %";
        volumes.push_back({std::to_string(v), text, text});
    }
    return {
        {"Graphics", "resolution_scale", "int", "4", "Internal resolution", "Interne Auflösung",
         "How finely the game draws, as a multiple of 1280x720.\n2x: right for a 1440p screen.\n"
         "3x: right for a 4K screen.\n4x: the smoothest edges; the graphics card works hardest.",
         "Wie fein das Spiel zeichnet, als Vielfaches von 1280x720.\n2x: passend für 1440p.\n"
         "3x: passend für 4K.\n4x: die glattesten Kanten; die Grafikkarte arbeitet am meisten.",
         {{"1", "1x (720p)", "1x (720p)"}, {"2", "2x (1440p)", "2x (1440p)"}, {"3", "3x (4K)", "3x (4K)"},
          {"4", "4x", "4x"}}},
        {"Graphics", "scene_size", "string", "native", "3D world", "3D-Welt",
         "The game draws its 3D world at 1024x576 and stretches it.\nSharper: draws it at the internal "
         "resolution too.\nAs the console: the smaller picture, a bit soft.\nAt 1x there is no difference.",
         "Das Spiel zeichnet die 3D-Welt in 1024x576 und zieht sie groß.\nSchärfer: auch sie in der "
         "internen Auflösung.\nWie die Konsole: das kleinere Bild, etwas weich.\nBei 1x kein Unterschied.",
         {{"console", "As the console", "Wie die Konsole"}, {"native", "Sharper", "Schärfer"}}},
        {"Graphics", "sharpening", "string", "off", "Sharpening", "Nachschärfen",
         "Sharpens the finished picture.", "Schärft das fertige Bild nach.",
         {{"off", "Off", "Aus"}, {"low", "A little", "Etwas"}, {"medium", "More", "Mehr"},
          {"high", "Strong", "Stark"}}},
        {"Graphics", "texture_filtering", "string", "16x", "Texture filtering", "Texturfilterung",
         "Keeps floors and walls seen at a slant sharp. Off: as the console did.",
         "Hält schräg gesehene Böden und Wände scharf. Aus: wie auf der Konsole.",
         {{"game", "Off", "Aus"}, {"4x", "4x", "4x"}, {"8x", "8x", "8x"}, {"16x", "16x", "16x"}}},
        {"Graphics", "fullscreen", "bool", "true", "Full screen", "Vollbild",
         "Start in full screen. F11 switches while playing.", "Im Vollbild starten. F11 wechselt im Spiel.", {}},
        {"Graphics", "graphics_card", "string", "auto", "Graphics card", "Grafikkarte",
         "Which graphics card draws the game, for PCs with more than one.",
         "Welche Grafikkarte das Spiel zeichnet, für PCs mit mehreren.", cards},
        {"Graphics", "monitor", "int", "0", "Monitor", "Monitor",
         "Which screen the game opens on.", "Auf welchem Bildschirm das Spiel startet.", monitors},
        {"Graphics", "window_size", "string", "auto", "Window size", "Fenstergröße",
         "The window's size outside full screen.", "Die Größe des Fensters außerhalb des Vollbilds.",
         {{"auto", "Automatic", "Automatisch"}, {"1280x720", "1280x720", "1280x720"},
          {"1920x1080", "1920x1080", "1920x1080"}, {"2560x1440", "2560x1440", "2560x1440"}}},

        {"Frame rate", "frame_rate", "int", "60", "Frame rate", "Bildrate",
         "60: the game's own.\n120: experimental. Extra pictures are made in between for 120 Hz "
         "screens; things may flicker or look doubled.",
         "60: die des Spiels.\n120: experimentell. Zwischenbilder für 120-Hz-Bildschirme; Flimmern "
         "oder Doppelbilder sind möglich.",
         {{"60", "60", "60"}, {"120", "120 (experimental)", "120 (experimentell)"}}},
        {"Frame rate", "vsync", "bool", "true", "VSync", "VSync",
         "On: no torn pictures. Off: a little less delay.",
         "An: keine zerrissenen Bilder. Aus: etwas weniger Verzögerung.", {}},

        {"Game", "language", "string", "english", "Language", "Sprache",
#ifdef _WIN32
         "Text and voices. More can be installed with languages.cmd.",
         "Text und Sprache. Weitere lassen sich mit languages.cmd installieren.", languages},
#else // languages.cmd runs on the PC, before the Steam Deck copy is packed
         "Text and voices.", "Text und Sprache.", languages},
#endif
        {"Game", "game_volume", "int", "100", "Volume", "Lautstärke",
         "How loud the game is. Windows' own volume stays as it is.",
         "Wie laut das Spiel ist. Die Lautstärke von Windows bleibt.", volumes},
        {"Game", "show_fps", "bool", "false", "Frame rate display", "Bildratenanzeige",
         "Shows the frame rate in the top left corner.", "Zeigt die Bildrate oben links.", {}},

        {"Portal", "portal_menu_auto_open", "bool", "true", "Menu opens by itself", "Menü öffnet sich selbst",
         "When the game asks for a Skylander, the portal menu comes up.",
         "Wenn das Spiel nach einem Skylander fragt, erscheint das Portalmenü.", {}},
        {"Portal", "portal_menu_owned_only", "bool", "false", "Only my figures", "Nur meine Figuren",
         "The portal menu lists only the figures that have a figure file.\nOff: every one of the game's.",
         "Das Portalmenü zeigt nur Figuren mit einer Figurendatei.\nAus: alle aus dem Spiel.", {}},

        {"Controls", "portal_menu_open_buttons", "string", "home+sticks", "Portal menu", "Portalmenü",
         "What opens the portal menu on a controller.\nHome: the PS or Xbox button, or the touchpad.\n"
         "Select + Start: the two small buttons beside the touchpad or the Xbox button.\n"
         "Sticks: press both sticks in (L3+R3).",
         "Was das Portalmenü am Controller öffnet.\nHome: PS- bzw. Xbox-Taste oder Touchpad.\n"
         "Select + Start: die zwei kleinen Tasten neben dem Touchpad oder der Xbox-Taste.\n"
         "Sticks: beide Sticks drücken (L3+R3).",
         {{"home+sticks", "All of these", "Alle davon"}, {"start", "Select + Start only", "Nur Select + Start"},
          {"home", "Home only", "Nur Home"},
          {"sticks", "Both sticks only", "Nur beide Sticks"}}},
        {"Controls", "portal_quick_swap", "string", "back+x", "Quick swap", "Schnellwechsel",
         "Back+Square (Back+X) puts the Skylander you used before back on the portal. Back is the Create "
         "button on a DualSense.",
         "Zurück+Viereck (Back+X) stellt den vorigen Skylander wieder auf das Portal.",
         {{"back+x", "Back + Square", "Back + X"}, {"off", "Off", "Aus"}}},
        {"Controls", "keyboard", "bool", "true", "Keyboard", "Tastatur",
         "Play with the keyboard as the controller.", "Mit der Tastatur als Controller spielen.", {}},

        {"Extras", "developer_mode", "bool", "false", "Developer mode", "Entwicklermodus",
         "The developers' own test mode that is hidden in the game. It uses its own copy of your save "
         "and figures, so your progress is not touched.",
         "Der versteckte Testmodus der Entwickler. Er nutzt eine eigene Kopie von Spielstand und "
         "Figuren; dein Fortschritt bleibt unberührt.",
         {}},
    };
}

// The presets set several of the graphics rows at once.
struct Preset {
    const char* value;
    const char* en;
    const char* de;
    std::vector<std::pair<const char*, const char*>> sets;
};

const std::vector<Preset>& presets() {
    static const std::vector<Preset> all = {
        {"performance", "Performance", "Leistung",
         {{"resolution_scale", "1"}, {"scene_size", "console"}, {"sharpening", "low"}}},
        {"quality", "Quality", "Qualität",
         {{"resolution_scale", "2"}, {"scene_size", "native"}, {"sharpening", "low"}}},
        {"best", "Best", "Beste",
         {{"resolution_scale", "4"}, {"scene_size", "native"}, {"sharpening", "off"}}},
        {"console", "As on the console", "Wie auf der Konsole",
         {{"resolution_scale", "1"}, {"scene_size", "console"}, {"sharpening", "off"},
          {"texture_filtering", "game"}, {"frame_rate", "60"}}},
    };
    return all;
}

using Values = std::map<std::string, std::string>;

// Reads `name = value` lines; section headers and comments are passed over.
// Every setting has a value afterwards, one of its own options.
Values read(const std::filesystem::path& file, const std::vector<Setting>& all) {
    Values found;
    std::ifstream in(file);
    std::string line;
    const auto trim = [](const std::string& s) {
        const size_t a = s.find_first_not_of(" \t\r\""), b = s.find_last_not_of(" \t\r\"");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    while (std::getline(in, line)) {
        const size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        found[trim(line.substr(0, equals))] =
            trim(line.substr(equals + 1, line.find('#', equals) - equals - 1));
    }
    // The one picture setting there was before the rows below it replaced it.
    if (const auto old = found.find("picture_quality"); old != found.end()) {
        if (old->second == "original") {
            found.try_emplace("scene_size", "console");
            found.try_emplace("resolution_scale", "2");
        } else if (old->second == "sharp") {
            found.try_emplace("resolution_scale", "2");
        }
    }
    Values values;
    for (const Setting& s : all) {
        std::string value = s.fallback;
        if (const auto it = found.find(s.name); it != found.end()) {
            const std::string& v = it->second;
            const bool known = s.options.empty()
                                   ? v == "true" || v == "false"
                                   : std::any_of(s.options.begin(), s.options.end(),
                                                 [&](const Choice& c) { return c.value == v; });
            if (known) value = v;
        }
        values[s.name] = value;
    }
    return values;
}

std::string json_text(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '\n') out += "\\n";
        else if (c == '"' || c == '\\') out += std::string("\\") + c;
        else if (static_cast<unsigned char>(c) >= 0x20) out += c;
    }
    return out + "\"";
}

std::string preset_json(const std::vector<Setting>& all, const Values& values) {
    std::string current, options, sets;
    for (const Preset& p : presets()) {
        bool matches = true;
        std::string assignments;
        for (const auto& [name, value] : p.sets) {
            matches = matches && values.at(name) == value;
            const auto s = std::find_if(all.begin(), all.end(),
                                        [&](const Setting& x) { return std::string(x.name) == name; });
            if (!assignments.empty()) assignments += ",";
            assignments += "[" + json_text(name) + "," + json_text(value) + "," + json_text(s->page) + "," +
                           json_text(s->type) + "]";
        }
        if (matches && current.empty()) current = p.value;
        if (!options.empty()) options += ",", sets += ",";
        options += "{\"value\":" + json_text(p.value) + ",\"en\":" + json_text(p.en) + ",\"de\":" + json_text(p.de) + "}";
        sets += json_text(p.value) + ":[" + assignments + "]";
    }
    return "{\"preset\":true,\"en\":\"Preset\",\"de\":\"Voreinstellung\",\"restart\":true,"
           "\"help_en\":" +
           json_text("Sets resolution, 3D world and sharpening together.\nPerformance: for weaker PCs.\n"
                  "Quality: twice the resolution, lightly sharpened.\nBest: four times, the smoothest.\n"
                  "As on the console: the Wii U's picture.") +
           ",\"help_de\":" +
           json_text("Stellt Auflösung, 3D-Welt und Nachschärfen zusammen ein.\nLeistung: für schwächere PCs.\n"
                  "Qualität: doppelte Auflösung, leicht nachgeschärft.\nBeste: vierfach, am glattesten.\n"
                  "Wie auf der Konsole: das Bild der Wii U.") +
           ",\"current\":" + json_text(current) + ",\"options\":[" + options + "],\"presets\":{" + sets + "}}";
}

void set_default(const char* name, const std::string& value) {
    if (std::getenv(name) == nullptr) _putenv_s(name, value.c_str());
}

} // namespace

bool write_schema(const std::filesystem::path& schema, const std::filesystem::path& file) {
    const std::vector<Setting> all = list(file.parent_path());
    const Values values = read(file, all);
    const auto utf8 = file.generic_u8string();
    std::string json = "{\"config_file\":" + json_text(std::string(utf8.begin(), utf8.end())) + ",\"pages\":[";
    bool first_page = true;
    for (const Page& page : kPages) {
        std::string rows;
        if (std::string(page.en) == "Graphics") rows = preset_json(all, values);
        for (const Setting& s : all) {
            if (std::string(s.page) != page.en) continue;
            if (!rows.empty()) rows += ",";
            rows += "{\"cvar\":" + json_text(s.name) + ",\"type\":" + json_text(s.type) +
                    ",\"category\":" + json_text(s.page) + ",\"restart\":true,\"en\":" + json_text(s.en) +
                    ",\"de\":" + json_text(s.de) + ",\"help_en\":" + json_text(s.help_en) +
                    ",\"help_de\":" + json_text(s.help_de) + ",\"value\":" + json_text(values.at(s.name));
            if (!s.options.empty()) {
                rows += ",\"options\":[";
                for (size_t i = 0; i < s.options.size(); ++i) {
                    const Choice& c = s.options[i];
                    if (i) rows += ",";
                    rows += "{\"value\":" + json_text(c.value) + ",\"en\":" + json_text(c.en) +
                            ",\"de\":" + json_text(c.de) + "}";
                }
                rows += "]";
            }
            rows += "}";
        }
        if (!first_page) json += ",";
        first_page = false;
        json += "{\"en\":" + json_text(page.en) + ",\"de\":" + json_text(page.de) + ",\"settings\":[" + rows + "]}";
    }
    json += "]}";
    std::ofstream out(schema, std::ios::binary);
    out << json;
    // (The launcher only asks a program that has "settings_schema" in it, as
    // plain text.)
    if (!out.good()) std::fprintf(stderr, "ssaport: cannot write the --settings_schema file\n");
    return out.good();
}

void apply(const std::filesystem::path& file) {
    const Values v = read(file, list(file.parent_path()));
    set_default("SSAPORT_LANGUAGE", v.at("language"));
    set_default("SSAPORT_SCALE", v.at("resolution_scale"));
    if (v.at("scene_size") == "native") set_default("SSAPORT_SCENE_SCALE", "1");
    const std::string& sharpening = v.at("sharpening");
    if (sharpening != "off") {
        set_default("SSAPORT_SHARPEN", sharpening == "low" ? "0.3" : sharpening == "medium" ? "0.65" : "1.0");
    }
    const std::string& filtering = v.at("texture_filtering");
    if (filtering != "game") set_default("SSAPORT_ANISOTROPY", filtering.substr(0, filtering.size() - 1));
    if (v.at("fullscreen") == "false") set_default("SSAPORT_WINDOWED", "1");
    if (v.at("monitor") != "0") set_default("SSAPORT_MONITOR", v.at("monitor"));
    if (v.at("window_size") != "auto") set_default("SSAPORT_WINDOW_SIZE", v.at("window_size"));
    if (v.at("graphics_card") != "auto") set_default("SSAPORT_GRAPHICS_CARD", v.at("graphics_card"));
    set_default("SSAPORT_FPS", v.at("frame_rate"));
    if (v.at("vsync") == "false") set_default("SSAPORT_VSYNC", "0");
    if (v.at("game_volume") != "100") set_default("SSAPORT_AUDIO_VOLUME", v.at("game_volume"));
    if (v.at("show_fps") == "true") set_default("SSAPORT_SHOW_FPS", "1");
    if (v.at("portal_menu_auto_open") == "false") set_default("SSAPORT_PICKER_AUTO", "0");
    if (v.at("portal_menu_owned_only") == "true") set_default("SSAPORT_PICKER_OWNED", "1");
    set_default("SSAPORT_PICKER_BUTTONS", v.at("portal_menu_open_buttons"));
    if (v.at("portal_quick_swap") == "off") set_default("SSAPORT_QUICK_SWAP", "0");
    if (v.at("keyboard") == "false") set_default("SSAPORT_KEYBOARD", "0");
    if (v.at("developer_mode") == "true") set_default("SSAPORT_DEBUG_MENU", "development");
}

} // namespace settings
