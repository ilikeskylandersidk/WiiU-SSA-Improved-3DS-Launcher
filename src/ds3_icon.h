#pragma once

#include <filesystem>

namespace coreoflight {

// Gives a 3DS game's program the game's own icon (`smdh`: icon.bin of its dump), unless it has one already. The
// packages come without: the icon is the game's, so it can only come from the player's dump.
void SetDs3ExeIcon(const std::filesystem::path& exe, const std::filesystem::path& smdh);

}  // namespace coreoflight
