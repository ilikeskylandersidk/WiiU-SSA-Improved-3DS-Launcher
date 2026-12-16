#pragma once

// Wii U edition of the launcher: the Spyro's Adventure card runs SSAPort, a PC port of the Wii U
// game, and takes only that Wii U dump (not the Xbox 360 disc). The other games are unchanged.
//
// coreoflight.ini next to the launcher:
//   ssa      = <folder with "Skylanders Spyro's Adventure.exe">
//   ssa_disc = <the extracted game's folder, the one holding code\ and content\>
// Neither is needed where the launcher sits in the port's build folder (build\<launcher>, the port
// in build\runtime, the game in game\extracted).

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>

#include "games.h"
#include "profiles.h"

namespace coreoflight {

bool IsWiiuSpyro(const Game& game);
// Whether `exe` is SSAPort's program.
bool IsSpyroPort(const std::filesystem::path& exe);
// The port and the game where the port's own build leaves them; empty when not there.
std::filesystem::path BuiltPortExe(const std::filesystem::path& launcher_dir, const Game& game);
std::filesystem::path BuiltPortGame(const std::filesystem::path& exe);
// The folder the port keeps the profile's saves in: the main profile's where they always were.
std::filesystem::path PortSaveDir(const Profile& profile, const std::filesystem::path& exe);
// A Wii U game as the player would pick it: an extracted folder (code\*.rpx) or Cemu's .wua.
bool LooksLikeWiiuGame(const std::filesystem::path& path);
// Whether the folder holds the one build SSAPort was made from (its program's SHA-256).
bool IsPortedSpyro(const std::filesystem::path& folder);
std::filesystem::path PortedRpx(const std::filesystem::path& folder);

// The music of the game's own title menu, for the card: decoded from the game's files into `wav`
// on its own thread (the file appears once it is complete).
void StartSpyroMusicExport(const std::filesystem::path& folder, const std::filesystem::path& wav);

// Takes the player's pick on its own thread: checks it, unpacks a .wua into Games\wiiu-spyro next
// to the launcher, and records the folder in coreoflight.ini.
class WiiuSpyroImport {
 public:
  void Start(const std::filesystem::path& chosen, const std::filesystem::path& launcher_dir);
  bool running() const { return work_ && !work_->done.load(); }
  // Once, when a run has ended: its message; `changed` if the card needs another look.
  bool Finished(std::string& message, bool& changed);

 private:
  struct Work {
    std::atomic<bool> done{false};
    bool ok = false;
    std::string message;
  };
  std::shared_ptr<Work> work_;
};

}  // namespace coreoflight
