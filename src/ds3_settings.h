#pragma once

// The settings page of a 3DS game (ds3_ui.h, Tab or Start on its card): the same screen as the
// console games' (settings_ui.h), over the settings.ini the 3DS program keeps next to its saves.

#include <filesystem>
#include <memory>

#include "ds3_games.h"
#include "game_settings.h"

namespace coreoflight {

// <save folder>\<title id>\settings.ini: the file the game reads at its start and writes when it ends.
std::filesystem::path Ds3SettingsFile(const Ds3Game& game);

// Before a game's very first start: a settings file with the Quality picture. Without one the game
// picks its resolution itself and can drop to the 3DS's own 240 lines on any PC. A file that is
// there stays as it is. False if it couldn't be written.
bool EnsureDs3Settings(const Ds3Game& game);

// The pages with the values the game would start with.
std::shared_ptr<GameSettings> Ds3SettingsPages(const Ds3Game& game);

}  // namespace coreoflight
