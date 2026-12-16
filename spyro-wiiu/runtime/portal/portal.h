#pragma once

// A virtual Portal of Power: answers the game's 32-byte commands as the USB
// device would, with figures kept in 1024-byte files. Written for this
// project from the publicly documented protocol; safe to call from any thread.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace cafe::portal {

constexpr size_t kReportSize = 32;

// The characters of Spyro's Adventure; the index is the figure's ID.
inline constexpr const char* kCharacters[] = {
    "Whirlwind",   "Sonic Boom",     "Warnado",       "Lightning Rod", "Bash",
    "Terrafin",    "Dino-Rang",      "Prism Break",   "Sunburn",       "Eruptor",
    "Ignitor",     "Flameslinger",   "Zap",           "Wham-Shell",    "Gill Grunt",
    "Slam Bam",    "Spyro",          "Voodood",       "Double Trouble", "Trigger Happy",
    "Drobot",      "Drill Sergeant", "Boomer",        "Wrecking Ball", "Camo",
    "Zook",        "Stealth Elf",    "Stump Smash",   "Dark Spyro",    "Hex",
    "Chop Chop",   "Ghost Roaster",  "Cynder",
};
constexpr int kCharacterCount = int(sizeof kCharacters / sizeof *kCharacters);

// Where figures are kept. They may be in folders below it; new ones are made in
// `new_folder` below it (may be empty).
void set_folder(const std::filesystem::path& folder, const std::filesystem::path& new_folder);
// Looks through the folder again for figure files added meanwhile.
void rescan();

// A command the game sent to the portal.
void command(const uint8_t* data, size_t size);
// The next report the portal sends back: a reply, or else its status.
// Returns whether it was a reply.
bool next_report(uint8_t (&out)[kReportSize]);
// Whether a reply is waiting.
bool has_reply();

// Figures. Failures return false and set `error`.
bool place_file(const std::filesystem::path& path, std::string& error);
// Puts the character on the portal (creating its file the first time), or
// takes it off if it is already there.
bool toggle_character(int id, std::string& error);
// Puts one version of a character on the portal (host/picker.cpp), its file
// named after it and created the first time.
bool place_variant(int id, int variant, const char* name, std::string& error);
// The file of that figure: one named after it if there is one, else any file
// holding it, else where it would be made.
std::filesystem::path figure_path(int id, int variant, const char* name);
// A figure's level and gold, read from its file. False for a figure that has
// never been played with.
bool figure_progress(const std::filesystem::path& path, int& level, int& gold);
// Whether nothing is on the portal.
bool empty();
// Sidekicks and magic items (with the adventure packs) have their own numbers,
// apart from Skylanders'. Each of the three has its own place on the portal.
enum class Kind { Skylander, Sidekick, Item };
constexpr Kind kind_of(int id) {
    if (id >= 200 && id < 400) return Kind::Item;
    return id >= 500 && id < 600 ? Kind::Sidekick : Kind::Skylander;
}
bool has_skylander();
// Takes off the figures of one kind, and leaves the others.
void remove_kind(Kind kind);
// Whether this figure file is on the portal; remove_file takes it off.
bool is_placed(const std::filesystem::path& path);
void remove_file(const std::filesystem::path& path);
bool is_on_portal(int id);
void remove_all();

} // namespace cafe::portal
