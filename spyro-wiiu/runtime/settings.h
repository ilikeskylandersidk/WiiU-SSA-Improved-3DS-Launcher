// The player's settings (settings.toml in the project folder), which the Core
// of Light launcher shows on the game's Settings screen and writes.

#pragma once

#include <filesystem>

namespace settings {

// --settings_schema=<schema>: the launcher asks which settings there are, their
// current values and the file they live in. False if it cannot be written.
bool write_schema(const std::filesystem::path& schema, const std::filesystem::path& file);

// Turns the file's settings into the runtime's SSAPORT_* switches. A switch
// already set in the environment wins.
void apply(const std::filesystem::path& file);

} // namespace settings
