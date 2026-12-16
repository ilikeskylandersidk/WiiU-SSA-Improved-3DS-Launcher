#include "ds3_settings.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <fstream>
#include <map>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace coreoflight {

namespace {

namespace fs = std::filesystem;

// The game's own values for keys its file doesn't have (3dsrecomp runtime/settings.h).
const std::map<std::string, std::string> kGameDefaults = {
    {"scale", "0"}, {"msaa", "4"}, {"aniso", "16"}, {"tex_filter", "0"}, {"layout", "0"}, {"fullscreen", "0"},
    {"fill", "0"}, {"split", "0"}, {"pip", "0"}, {"monitor", "0"}, {"vsync", "1"}, {"fps", "30"}, {"speed", "100"}, {"show_fps", "0"},
    {"volume", "100"}, {"auto_backup", "1"}, {"real_portal", "0"}, {"portal_auto", "1"}, {"portal_owned", "0"},
    {"buttons", "0"}, {"portal_buttons", "2"}, {"full_gold", "0"},
};

struct PictureLevel {
  const char *value, *en, *de;
  const char *scale, *msaa, *aniso, *tex_filter;
};
constexpr PictureLevel kLevels[] = {
    {"original", "As on the 3DS", "Wie auf dem 3DS", "1", "1", "1", "0"},
    {"performance", "Performance", "Leistung", "2", "2", "4", "0"},
#ifndef _WIN32
    // 3x is 720 lines, what its 1280x800 screen shows; more only costs speed and battery there
    {"deck", "Steam Deck", "Steam Deck", "3", "2", "8", "0"},
#endif
    {"quality", "Quality", "Qualit\xC3\xA4t", "4", "4", "16", "0"},
    {"best", "Best", "Beste", "6", "8", "16", "1"},
};

std::map<std::string, std::string> ReadValues(const fs::path& file) {
  std::map<std::string, std::string> values = kGameDefaults;
  std::ifstream in(file);
  for (std::string line; std::getline(in, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t eq = line.find('=');
    if (eq == std::string::npos || line[0] == '#') continue;
    values[line.substr(0, eq)] = line.substr(eq + 1);
  }
  return values;
}

GameSetting Choice(const char* key, const std::string& value, const char* en, const char* de, const char* help_en,
                   const char* help_de, std::vector<SettingChoice> options) {
  GameSetting s;
  s.cvar = key;
  s.en = en;
  s.de = de;
  s.help_en = help_en;
  s.help_de = help_de;
  s.type = "int";
  s.value = value;
  s.options = std::move(options);
  return s;
}

GameSetting OnOff(const char* key, const std::string& value, const char* en, const char* de, const char* help_en,
                  const char* help_de) {
  return Choice(key, value, en, de, help_en, help_de, {{"0", "Off", "Aus"}, {"1", "On", "An"}});
}

int MonitorCount() {
#ifdef _WIN32
  return GetSystemMetrics(SM_CMONITORS);
#else
  return 1;
#endif
}

}  // namespace

fs::path Ds3SettingsFile(const Ds3Game& game) { return Ds3SaveFolder(game) / game.title_id / "settings.ini"; }

bool EnsureDs3Settings(const Ds3Game& game) {
  const fs::path file = Ds3SettingsFile(game);
  std::error_code ec;
  if (fs::exists(file, ec)) return true;
  fs::create_directories(file.parent_path(), ec);
  std::ofstream out(file, std::ios::binary);
  for (const PictureLevel& l : kLevels) {
#ifdef _WIN32
    if (std::string(l.value) != "best") continue;
#else
    if (std::string(l.value) != "deck") continue;
#endif
    out << "scale=" << l.scale << "\nmsaa=" << l.msaa << "\naniso=" << l.aniso << "\ntex_filter=" << l.tex_filter
        << "\n";
  }
  out << "fps=60\nlayout=3\npip=0\n";  // large top screen, small bottom one; nothing popping up over the top screen alone
#ifndef _WIN32
  out << "fullscreen=1\n";  // a handheld: no window to place
#endif
  return bool(out.flush());
}

std::shared_ptr<GameSettings> Ds3SettingsPages(const Ds3Game& game) {
  auto settings = std::make_shared<GameSettings>();
  settings->config_file = Ds3SettingsFile(game);
  auto v = ReadValues(settings->config_file);

  GameSettingsPage page;
  page.en = "Graphics";
  page.de = "Grafik";

  GameSetting preset;
  preset.en = "Preset";
  preset.de = "Voreinstellung";
  preset.help_en =
      "Sets the resolution, smooth edges and textures together.\n"
      "As on the 3DS: the handheld's own small picture.\n"
      "Performance: twice the resolution. For weaker PCs.\n"
#ifdef _WIN32
      "Quality (recommended): four times the resolution.\n"
#else
      "Steam Deck (recommended): three times the resolution, right for its screen.\n"
      "Quality: four times the resolution.\n"
#endif
      "Best: six times the resolution, the smoothest edges and sharper textures. For strong graphics cards.";
  preset.help_de =
      "Stellt Aufl\xC3\xB6sung, Kantengl\xC3\xA4ttung und Texturen zusammen ein.\n"
      "Wie auf dem 3DS: das kleine Bild des Handhelds.\n"
      "Leistung: die doppelte Aufl\xC3\xB6sung. F\xC3\xBCr schw\xC3\xA4" "chere PCs.\n"
      "Qualit\xC3\xA4t (empfohlen): die vierfache Aufl\xC3\xB6sung.\n"
      "Beste: die sechsfache Aufl\xC3\xB6sung, die glattesten Kanten und sch\xC3\xA4rfere Texturen. F\xC3\xBCr starke Grafikkarten.";
  preset.type = "string";
  for (const PictureLevel& l : kLevels) {
    preset.options.push_back({l.value, l.en, l.de});
    preset.presets[l.value] = {{"scale", l.scale, "", "int"},
                               {"msaa", l.msaa, "", "int"},
                               {"aniso", l.aniso, "", "int"},
                               {"tex_filter", l.tex_filter, "", "int"}};
    if (v["scale"] == l.scale && v["msaa"] == l.msaa && v["aniso"] == l.aniso && v["tex_filter"] == l.tex_filter) {
      preset.value = l.value;
    }
  }
  page.settings.push_back(std::move(preset));

  page.settings.push_back(Choice(
      "scale", v["scale"], "Internal resolution", "Interne Aufl\xC3\xB6sung",
      "How finely the game draws its picture before it fills your screen. The 3DS's top screen has only 240 lines, "
      "so higher is much sharper. 6x fills a 1440p monitor exactly, 4x to 5x a 1080p one.\n\n"
      "Automatic follows the window's size, but the game lowers it by itself when it runs slowly, down to 1x.",
      "Wie fein das Spiel sein Bild zeichnet, bevor es deinen Bildschirm f\xC3\xBCllt. Der obere 3DS-Bildschirm hat nur "
      "240 Zeilen, h\xC3\xB6her ist also viel sch\xC3\xA4rfer. 6x f\xC3\xBCllt einen 1440p-Monitor genau, 4x bis 5x einen mit 1080p.\n\n"
      "Automatisch richtet sich nach dem Fenster, das Spiel senkt sie aber von selbst bis auf 1x, wenn es langsam "
      "l\xC3\xA4uft.",
      {{"0", "Automatic", "Automatisch"},
       {"1", "1x (240p, as on the 3DS)", "1x (240p, wie auf dem 3DS)"},
       {"2", "2x (480p)", "2x (480p)"},
       {"3", "3x (720p)", "3x (720p)"},
       {"4", "4x (960p)", "4x (960p)"},
       {"5", "5x (1200p)", "5x (1200p)"},
       {"6", "6x (1440p)", "6x (1440p)"}}));
  page.settings.push_back(Choice(
      "msaa", v["msaa"], "Smooth edges (anti-aliasing)", "Kantengl\xC3\xA4ttung (Anti-Aliasing)",
      "Smooths the stair steps on the edges of characters and objects.",
      "Gl\xC3\xA4ttet die Treppenstufen an den Kanten von Figuren und Gegenst\xC3\xA4nden.",
      {{"1", "Off", "Aus"}, {"2", "2x", "2x"}, {"4", "4x", "4x"}, {"8", "8x", "8x"}}));
  page.settings.push_back(Choice(
      "aniso", v["aniso"], "Texture filtering", "Texturfilterung",
      "Keeps floors and walls sharp when you see them at a flat angle.",
      "H\xC3\xA4lt B\xC3\xB6" "den und W\xC3\xA4nde scharf, auch wenn du flach darauf schaust.",
      {{"1", "Off", "Aus"}, {"2", "2x", "2x"}, {"4", "4x", "4x"}, {"8", "8x", "8x"}, {"16", "16x", "16x"}}));
  page.settings.push_back(Choice(
      "tex_filter", v["tex_filter"], "Sharper textures", "Sch\xC3\xA4rfere Texturen",
      "Redraws the 3DS's small textures larger while you play.\n"
      "Sharp: crisp cartoon edges.\nSmooth: softer, for painted surfaces.",
      "Zeichnet die kleinen Texturen des 3DS beim Spielen gr\xC3\xB6\xC3\x9F" "er nach.\n"
      "Scharf: klare Comic-Kanten.\nWeich: sanfter, f\xC3\xBCr gemalte Fl\xC3\xA4" "chen.",
      {{"0", "Off", "Aus"}, {"1", "Sharp", "Scharf"}, {"2", "Smooth", "Weich"}}));
  std::vector<SettingChoice> layouts = {
      {"3", "Large top, small bottom", "Oben gro\xC3\x9F, unten klein"},
      {"1", "Top screen only", "Nur der obere"},
      {"0", "Stacked, as on the 3DS", "\xC3\x9C" "bereinander, wie auf dem 3DS"},
  };
  // one picked in the game's own menu (Esc), kept as it is
  if (v["layout"] == "2") layouts.push_back({"2", "Side by side", "Nebeneinander"});
  if (v["layout"] == "4") layouts.push_back({"4", "Bottom screen only", "Nur der untere"});
  if (v["layout"] == "5") layouts.push_back({"5", "Stacked, bottom first", "\xC3\x9C" "bereinander, unten zuerst"});
  page.settings.push_back(Choice(
      "layout", v["layout"], "Screen layout", "Bildschirm-Anordnung",
      "Where the 3DS's two screens go.\n"
      "Large top, small bottom: the top screen large on the left, the bottom one small on the right.\n"
      "Top screen only: it fills the window.\n"
      "A left click on the bottom screen is a touch on it.\n\n"
      "Backspace, or R2 on the controller, switches between these two while you play.",
      "Wo die zwei Bildschirme des 3DS hinkommen.\n"
      "Oben gro\xC3\x9F, unten klein: der obere gro\xC3\x9F links, der untere klein rechts.\n"
      "Nur der obere: Er f\xC3\xBCllt das Fenster.\n"
      "Ein Linksklick auf den unteren Bildschirm ist eine Ber\303\274hrung.\n\n"
      "Die R\xC3\xBC" "cktaste oder R2 am Controller wechselt beim Spielen zwischen diesen beiden.",
      std::move(layouts)));
  page.settings.push_back(Choice(
      "fill", v["fill"], "Top screen on a wide monitor", "Oberer Bildschirm auf breiten Monitoren",
      "For \"Top screen only\". The 3DS's top screen is a little narrower than a 16:9 monitor.\n"
      "Whole picture: nothing cut or stretched, with a thin black bar left and right.\n"
      "Fill, edges cut: no stretching, but about 3% is lost at the top and at the bottom.\n"
      "Fill, stretched: everything is seen, about 7% wider than it should be.",
      "F\303\274r \"Nur der obere\". Der obere 3DS-Bildschirm ist etwas schmaler als ein 16:9-Monitor.\n"
      "Ganzes Bild: nichts abgeschnitten oder verzerrt, links und rechts ein schmaler schwarzer Streifen.\n"
      "F\303\274llen, Rand abgeschnitten: nicht verzerrt, aber oben und unten fehlen etwa 3 %.\n"
      "F\303\274llen, gestreckt: Alles ist zu sehen, etwa 7 % breiter als es sein sollte.",
      {{"0", "Whole picture", "Ganzes Bild"},
       {"1", "Fill, edges cut", "F\303\274llen, Rand abgeschnitten"},
       {"2", "Fill, stretched", "F\303\274llen, gestreckt"}}));
  page.settings.push_back(OnOff(
      "split", v["split"], "Separate windows", "Getrennte Fenster",
      "Each screen in its own window, so they can go on two monitors. F11 makes the one you are in full screen.",
      "Jeder Bildschirm in seinem eigenen Fenster, zum Beispiel auf zwei Monitoren. F11 macht das aktive zum Vollbild."));
  page.settings.push_back(Choice(
      "pip", v["pip"], "Other screen in a corner", "Anderer Bildschirm in der Ecke",
      "For \"Top screen only\": shows the bottom screen small in a corner. Drag it with the mouse to move it.",
      "F\303\274r \"Nur der obere\": zeigt den unteren Bildschirm klein in einer Ecke. Zum Verschieben mit der Maus ziehen.",
      {{"0", "Off", "Aus"}, {"1", "While it changes", "Wenn sich etwas \303\244ndert"}, {"2", "Always", "Immer"}}));
  if (const int n = MonitorCount(); n > 1 || v["monitor"] != "0") {
    std::vector<SettingChoice> monitors = {{"0", "Where it was last", "Wo es zuletzt war"}};
    for (int i = 1; i <= std::max(n, std::atoi(v["monitor"].c_str())) && i <= 8; i++) {
      monitors.push_back({std::to_string(i), "Monitor " + std::to_string(i), "Monitor " + std::to_string(i)});
    }
    page.settings.push_back(Choice("monitor", v["monitor"], "Monitor", "Monitor", "The monitor the game opens on.",
                                   "Der Monitor, auf dem das Spiel startet.", std::move(monitors)));
  }
  page.settings.push_back(Choice("fullscreen", v["fullscreen"], "Full screen", "Vollbild",
                                 "Starts the game in full screen. F11 switches while you play.",
                                 "Startet das Spiel im Vollbild. F11 schaltet beim Spielen um.",
                                 {{"0", "Off", "Aus"}, {"1", "On", "An"}}));
  settings->pages.push_back(std::move(page));

  page = {};
  page.en = "Frame rate";
  page.de = "Bildrate";
  page.settings.push_back(Choice(
      "fps", v["fps"], "Frame rate", "Bildrate",
      "How many pictures a second the levels and races draw.\n"
      "30: as on the 3DS.\n"
      "60: twice as smooth. The game, its timers and its music keep their normal speed.\n\n"
      "Menus and dialogs always run at 60.",
      "Wie viele Bilder pro Sekunde die Level und Rennen zeichnen.\n"
      "30: wie auf dem 3DS.\n"
      "60: doppelt so fl\303\274ssig. Spiel, Zeiten und Musik behalten ihr normales Tempo.\n\n"
      "Men\303\274s und Dialoge laufen immer mit 60.",
      {{"30", "30 FPS (original)", "30 FPS (Original)"}, {"60", "60 FPS", "60 FPS"}}));
  page.settings.push_back(OnOff(
      "vsync", v["vsync"], "VSync", "VSync",
      "Waits for the monitor before each picture, so the picture doesn't tear. Off at 2x speed by itself.",
      "Wartet vor jedem Bild auf den Monitor, damit das Bild nicht zerrei\303\237t. Bei doppeltem Tempo von selbst aus."));
  page.settings.push_back(Choice(
      "speed", v["speed"], "Game speed", "Spieltempo",
      "The speed the game starts with. Faster isn't smoother: the whole game runs faster, as it was made for the "
      "3DS's own frame rate.\n\n"
      "L2 on the controller, or Space, switches to 2x and back while you play.",
      "Das Tempo, mit dem das Spiel startet. Schneller hei\303\237t nicht fl\303\274ssiger: Das ganze Spiel l\303\244uft schneller, weil es "
      "f\303\274r die Bildrate des 3DS gemacht ist.\n\n"
      "L2 am Controller oder die Leertaste schaltet beim Spielen auf 2x und zur\303\274ck.",
      {{"50", "50%", "50 %"}, {"75", "75%", "75 %"}, {"100", "100% (as on the 3DS)", "100 % (wie auf dem 3DS)"},
       {"150", "150%", "150 %"}, {"200", "200%", "200 %"}, {"300", "300%", "300 %"}}));
  page.settings.push_back(OnOff("show_fps", v["show_fps"], "Frame rate display", "Bildrate anzeigen",
                                "Shows the frames per second in the corner.",
                                "Zeigt die Bilder pro Sekunde in der Ecke."));
  settings->pages.push_back(std::move(page));

  page = {};
  page.en = "Game";
  page.de = "Spiel";
  GameSetting volume = Choice("volume", v["volume"], "Volume", "Lautst\303\244rke", "How loud the game is.",
                              "Wie laut das Spiel ist.", {});
  volume.slider_min = 0;
  volume.slider_max = 100;
  volume.slider_unit = " %";
  page.settings.push_back(std::move(volume));
  page.settings.push_back(OnOff(
      "auto_backup", v["auto_backup"], "Back up the save", "Spielstand sichern",
      "Copies your save each time the game starts; the last 5 copies are kept. Esc in the game, then Saves, brings "
      "one back.",
      "Kopiert deinen Spielstand bei jedem Start; die letzten 5 Kopien bleiben. Esc im Spiel, dann Saves, holt eine "
      "zur\303\274ck."));
  settings->pages.push_back(std::move(page));

  page = {};
  page.en = "Portal";
  page.de = "Portal";
  page.settings.push_back(Choice(
      "real_portal", v["real_portal"], "Portal used", "Benutztes Portal",
      "Portal menu: pick your Skylanders on the screen, no toys needed.\n"
      "Real USB portal: your own Portal of Power and toys.",
      "Portal-Men\303\274: Skylanders auf dem Bildschirm aussuchen, ganz ohne Figuren.\n"
      "Echtes USB-Portal: dein eigenes Portal of Power mit Figuren.",
      {{"0", "Portal menu", "Portal-Men\303\274"}, {"1", "Real USB portal", "Echtes USB-Portal"}}));
  page.settings.push_back(OnOff(
      "portal_auto", v["portal_auto"], "Menu opens by itself", "Men\303\274 \303\266ffnet sich von selbst",
      "The portal menu opens whenever the game asks you to place a Skylander.",
      "Das Portal-Men\303\274 \303\266ffnet sich, wenn das Spiel nach einem Skylander fragt."));
  page.settings.push_back(OnOff(
      "portal_owned", v["portal_owned"], "Only my figures", "Nur meine Figuren",
      "Off: every Skylander the game knows can be picked. A figure you don't have yet is made for you.\n"
      "On: only the figures you already have.",
      "Aus: Jeder Skylander, den das Spiel kennt, ist w\303\244hlbar. Eine Figur, die du noch nicht hast, wird angelegt.\n"
      "An: nur die Figuren, die du schon hast."));
  settings->pages.push_back(std::move(page));

  page = {};
  page.en = "Controls";
  page.de = "Steuerung";
  page.settings.push_back(Choice(
      "buttons", v["buttons"], "Controller buttons", "Controller-Tasten",
      "By place: the button on the right is A, as on the 3DS (Circle on a PlayStation controller).\n"
      "By letter: the button at the bottom is A, as printed on an Xbox controller or a Steam Deck (Cross on a "
      "PlayStation controller).\n\n"
      "In both: L2 or Space 2x speed, R2 or Backspace switches the screens, the left stick pressed is ZL.",
      "Nach Platz: Die rechte Taste ist A, wie auf dem 3DS (Kreis am PlayStation-Controller).\n"
      "Nach Buchstabe: Die untere Taste ist A, wie auf dem Xbox-Controller oder Steam Deck aufgedruckt (Kreuz am "
      "PlayStation-Controller).\n\n"
      "Immer: L2 oder Leertaste doppeltes Tempo, R2 oder R\303\274cktaste wechselt die Bildschirme, linker Stick gedr\303\274ckt ist "
      "ZL.",
      {{"0", "By place, as on the 3DS", "Nach Platz, wie auf dem 3DS"}, {"1", "By letter, as on Xbox", "Nach Buchstabe, wie auf der Xbox"}}));
  page.settings.push_back(Choice(
      "portal_buttons", v["portal_buttons"], "Portal menu button", "Taste f\303\274r das Portal-Men\303\274",
      "What opens the portal menu on the controller. F6 does on the keyboard.\n"
      "On a Steam Deck use Select + Start: its Steam button never reaches the game.\n\n"
      "Select + R1 opens the pause menu (Esc), Select + Square swaps to the Skylander before (F2), F5 empties the "
      "portal.",
      "Was das Portal-Men\303\274 am Controller \303\266ffnet. Auf der Tastatur ist es F6.\n"
      "Auf dem Steam Deck Select + Start nehmen: Die Steam-Taste kommt nie beim Spiel an.\n\n"
      "Select + R1 \303\266ffnet das Pausenmen\303\274 (Esc), Select + Quadrat wechselt zum vorigen Skylander (F2), F5 leert das "
      "Portal.",
      {{"2", "PS / Xbox button or Select + Start", "PS-/Xbox-Taste oder Select + Start"},
       {"0", "PS / Xbox button", "PS-/Xbox-Taste"},
       {"1", "Select + Start", "Select + Start"}}));
  settings->pages.push_back(std::move(page));

  page = {};
  page.en = "Extras";
  page.de = "Extras";
  page.settings.push_back(OnOff(
      "full_gold", v["full_gold"], "Full gold", "Volles Gold",
      "Each Skylander you place comes with the most gold a figure can hold (65,000).",
      "Jeder Skylander, den du aufstellst, hat so viel Gold, wie auf eine Figur passt (65.000)."));
  settings->pages.push_back(std::move(page));
  return settings;
}

}  // namespace coreoflight
