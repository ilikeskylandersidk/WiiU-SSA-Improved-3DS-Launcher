// The translation mod (EmanuelNorsk's Cemu pack), always on. Its code changes
// are part of the translated game (see tools/mod/patches.py); this provides its
// files and picks the language: the launcher's setting (SSAPORT_LANGUAGE), from
// the ones installed with languages.cmd. Russian is not one of the game's, so it
// borrows Danish's number, with its own copies of the files that differ.

#include "mod.h"

#include "cafe/ppc_ops.h"
#include "cafe/runtime.h"

#include <cstdlib>
#include <fstream>
#include <string>

// The mod's "remember the chosen language" code, in the cave at +0x1C.
PPC_FUNC(sub_0180001C_orig);

namespace cafe::mod {
namespace {

namespace stdfs = std::filesystem;

constexpr uint32_t kEnglish = 6;
// Where the mod's code keeps the chosen language, for the films' sound.
constexpr uint32_t kSelectedLanguage = 0x01800058;

// The game's own language numbers.
struct Language {
    const char* name;
    uint32_t id;
};
constexpr Language kLanguages[] = {
    {"danish", 4},  {"dutch", 5},    {"english", 6},    {"finnish", 7},  {"french", 8},
    {"german", 9},  {"italian", 14}, {"norwegian", 17}, {"spanish", 21}, {"swedish", 23},
};

stdfs::path g_content; // the mod's copies of game files
stdfs::path g_russian; // over those, while Russian is chosen
uint32_t g_installed = 1u << kEnglish;
uint32_t g_chosen = kEnglish;

// The project folder is some way above the program, in normal and test builds.
stdfs::path find_mod(const stdfs::path& near) {
    std::error_code error;
    for (stdfs::path at = near; !at.empty() && at != at.root_path(); at = at.parent_path()) {
        if (stdfs::is_directory(at / "mods" / "ssa-translation" / "content", error)) {
            return at / "mods" / "ssa-translation";
        }
    }
    return {};
}

uint32_t id_of(const std::string& name) {
    for (const Language& language : kLanguages) {
        if (name == language.name) return language.id;
    }
    return 0;
}

} // namespace

std::vector<std::string> installed_languages(const stdfs::path& near) {
    std::vector<std::string> names = {"english"};
    const stdfs::path mod = find_mod(near);
    if (mod.empty()) return names;
    std::ifstream list(mod / "languages.txt");
    std::vector<std::string> words;
    std::string word;
    bool current = false;
    while (list >> word) {
        if (word == "v2") current = true;
        else words.push_back(word);
    }
    std::error_code error;
    const bool russian = current && stdfs::is_directory(mod / "russian", error);
    for (const std::string& name : words) {
        if (name != "english" && (id_of(name) != 0 || (name == "russian" && russian))) names.push_back(name);
    }
    return names;
}

void open(const stdfs::path& near) {
    const stdfs::path mod = find_mod(near);
    if (mod.empty()) {
        fatal("the translation mod is not installed: run languages.cmd and press Apply");
    }
    g_content = mod / "content";

    const char* setting = std::getenv("SSAPORT_LANGUAGE");
    const std::string wanted = setting ? setting : "english";
    bool found = false;
    for (const std::string& name : installed_languages(near)) {
        if (const uint32_t id = id_of(name)) g_installed |= 1u << id;
        found = found || name == wanted;
    }
    if (found && wanted == "russian") {
        g_russian = mod / "russian";
        g_chosen = id_of("danish");
        g_installed |= 1u << g_chosen;
    } else if (found) {
        g_chosen = id_of(wanted);
    } else {
        log("mod: %s is not installed, using English", wanted.c_str());
    }
    log("mod: files from %s, language %s (%u)", mod.string().c_str(), found ? wanted.c_str() : "english",
        g_chosen);
}

bool find_content(const stdfs::path& relative, stdfs::path& host) {
    for (const stdfs::path* from : {&g_russian, &g_content}) {
        if (from->empty()) continue;
        std::error_code error;
        stdfs::path candidate = *from / relative;
        if (stdfs::exists(candidate, error) && !stdfs::is_directory(candidate, error)) {
            host = std::move(candidate);
            return true;
        }
    }
    return false;
}

} // namespace cafe::mod

PPC_FUNC(sub_0180001C) {
    const uint32_t asked = ctx.r[4] == 22 ? 23u : static_cast<uint32_t>(ctx.r[4]);
    // Choosing a language that is not installed (or the console's Japanese,
    // which the mod removes) would leave the game without its text.
    if (asked >= 32 || !(cafe::mod::g_installed & (1u << asked))) {
        ctx.r[4] = cafe::mod::kEnglish;
        cafe::log("mod: language %u is not installed, using English", asked);
    } else {
        cafe::log("mod: language %u", asked);
    }
    sub_0180001C_orig(ctx, base);
}

// In place of the game's "which language was saved?" (tools/mod/patches.py):
// r10 is its settings object, r25 the answer. An answer other than -1 goes on
// without the screen of flags.
PPC_FUNC(sub_01800E80) {
    const uint32_t id = cafe::mod::g_chosen;
    PPC_STORE_U32(ctx.r[10] + 12, id);
    PPC_STORE_U32(cafe::mod::kSelectedLanguage, id);
    ctx.r[25] = id;
}
