#pragma once

#include <filesystem>

namespace cafe::os {

// Where the FS functions find the game. `title_root` holds code, content and
// meta; `save_root` is where the game may write.
void open_game_files(const std::filesystem::path& title_root, const std::filesystem::path& save_root);

} // namespace cafe::os
