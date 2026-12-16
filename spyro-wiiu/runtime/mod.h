#pragma once

// The translation mod's files (mods\ssa-translation).
#include <filesystem>
#include <string>
#include <vector>

namespace cafe::mod {

// The languages languages.cmd installed, by their names in settings.toml
// ("english", "russian", ...), from the mod above `near`.
std::vector<std::string> installed_languages(const std::filesystem::path& near);

// Finds the installed mod in the folders above `near`; stops if it is missing.
void open(const std::filesystem::path& near);

// Where to read /vol/content/<relative> from, if the mod replaces it.
bool find_content(const std::filesystem::path& relative, std::filesystem::path& host);

} // namespace cafe::mod
