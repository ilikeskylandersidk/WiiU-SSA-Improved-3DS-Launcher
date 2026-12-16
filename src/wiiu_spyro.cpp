#include "wiiu_spyro.h"

#include <zarchive/zarchivereader.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <thread>
#include <vector>

#include "platform.h"
#include "wua_unpack.h"

namespace coreoflight {
namespace {

namespace fs = std::filesystem;

constexpr char kRpxName[] = "tfbGame_cafe.rpx";
// code\tfbGame_cafe.rpx of the dump the port was translated from. Any other program would not
// match the port's code, so nothing else is accepted.
constexpr char kRpxSha256[] = "8be8316c9b0518779339c0248abb1dde7baf2c2428eafe6e25ead83e91ec7dd3";

bool RightProgram(const std::vector<char>& data) {
  return IdentifyXex(data.data(), data.size()).sha256 == kRpxSha256;
}

bool SafeName(std::string_view name) {
  return !name.empty() && name != "." && name != ".." && name.find_first_of("/\\:") == std::string_view::npos;
}

bool UnpackTree(ZArchiveReader& reader, const std::string& inside, const fs::path& out, int depth) {
  const ZArchiveNodeHandle dir = reader.LookUp(inside, false, true);
  if (dir == ZARCHIVE_INVALID_NODE || depth > 32) return false;
  std::error_code ec;
  fs::create_directories(out, ec);
  if (ec) return false;
  std::vector<char> buffer(4 << 20);
  for (uint32_t i = 0, count = reader.GetDirEntryCount(dir); i < count; ++i) {
    ZArchiveReader::DirEntry entry;
    if (!reader.GetDirEntry(dir, i, entry) || !SafeName(entry.name)) return false;
    const std::string path = inside + "/" + std::string(entry.name);
    const fs::path target = out / PathFromUtf8(std::string(entry.name));
    if (entry.isDirectory) {
      if (!UnpackTree(reader, path, target, depth + 1)) return false;
      continue;
    }
    const ZArchiveNodeHandle node = reader.LookUp(path);
    if (node == ZARCHIVE_INVALID_NODE) return false;
    std::ofstream file(target, std::ios::binary | std::ios::trunc);
    for (uint64_t at = 0, size = reader.GetFileSize(node); at < size;) {
      const uint64_t want = std::min<uint64_t>(buffer.size(), size - at);
      if (reader.ReadFromFile(node, at, want, buffer.data()) != want) return false;
      file.write(buffer.data(), std::streamsize(want));
      at += want;
    }
    if (!file.flush()) return false;
  }
  return true;
}

// Checks a .wua holds the ported build and unpacks that title into `target`.
std::string UnpackWua(const fs::path& wua, const fs::path& target) {
  std::unique_ptr<ZArchiveReader> reader(ZArchiveReader::OpenFromFile(wua));
  if (!reader) return "That .wua is damaged or isn't one.";
  const ZArchiveNodeHandle root = reader->LookUp("");
  if (root == ZARCHIVE_INVALID_NODE) return "That .wua is empty.";
  for (uint32_t i = 0, count = reader->GetDirEntryCount(root); i < count; ++i) {
    ZArchiveReader::DirEntry entry;
    if (!reader->GetDirEntry(root, i, entry) || !entry.isDirectory || !SafeName(entry.name)) continue;
    const std::string title(entry.name);
    const ZArchiveNodeHandle node = reader->LookUp(title + "/code/" + kRpxName);
    if (node == ZARCHIVE_INVALID_NODE) continue;
    const uint64_t size = reader->GetFileSize(node);
    if (size > (uint64_t(256) << 20)) continue;
    std::vector<char> data(size);
    if (reader->ReadFromFile(node, 0, size, data.data()) != size || !RightProgram(data)) continue;
    // Unpacked beside the target and renamed at the end, so a stopped run leaves nothing half done.
    const fs::path partial = fs::path(target).concat(".part");
    std::error_code ec;
    fs::remove_all(partial, ec);
    for (const char* part : {"code", "content", "meta"}) {
      if (!UnpackTree(*reader, title + "/" + part, partial / part, 0) && std::strcmp(part, "meta") != 0) {
        fs::remove_all(partial, ec);
        return "Couldn't unpack the .wua (is the drive full?).";
      }
    }
    fs::remove_all(target, ec);
    fs::rename(partial, target, ec);
    return ec ? "Couldn't put the unpacked game in place." : "";
  }
  return "That .wua isn't the Spyro's Adventure build this port was made from.";
}

bool SaveChoice(const fs::path& launcher_dir, const fs::path& folder) {
  const fs::path file = launcher_dir / "coreoflight.ini";
  std::vector<std::string> lines;
  {
    std::ifstream in(file);
    for (std::string line; std::getline(in, line);) {
      if (!line.starts_with("ssa_disc")) lines.push_back(line);
    }
  }
  lines.push_back("ssa_disc = " + PathUtf8(folder));
  std::ofstream out(file, std::ios::trunc);
  for (const std::string& line : lines) out << line << '\n';
  return bool(out.flush());
}

// The title menu's music in content\level\Title.arc: an FSB5 bank holding one stereo sound under
// this name, found by matching a recording of the port's menu.
constexpr char kMenuMusic[] = "0x603ba842.wav.hz";

uint32_t Little32(const unsigned char* p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

// Decodes the menu music of the bank starting at `bank` (GameCube DSP ADPCM, the two channels
// taking turns every two bytes) into 16-bit samples. False if it isn't that bank.
bool DecodeMenuMusic(const unsigned char* bank, size_t size, std::vector<int16_t>& out, uint32_t& rate) {
  // FSB5 version 1: a 60-byte header, then the sound headers, the names and the data.
  if (size < 68 || Little32(bank + 4) != 1 || Little32(bank + 8) != 1 || Little32(bank + 24) != 6) return false;
  const uint64_t headers = Little32(bank + 12), names = Little32(bank + 16), data_size = Little32(bank + 20);
  const uint64_t data_at = 60 + headers + names;
  if (headers < 8 || names < 4 + sizeof(kMenuMusic) || data_at + data_size > size) return false;
  if (std::memcmp(bank + 60 + headers + Little32(bank + 60 + headers), kMenuMusic, sizeof(kMenuMusic)) != 0) {
    return false;
  }
  const uint64_t info = uint64_t(Little32(bank + 60)) | uint64_t(Little32(bank + 64)) << 32;
  constexpr uint32_t kRates[] = {0, 8000, 11000, 11025, 16000, 22050, 24000, 32000, 44100, 48000};
  rate = (info >> 1 & 15) < 10 ? kRates[info >> 1 & 15] : 0;
  const size_t channels = (info >> 5 & 1) + 1, samples = size_t(info >> 34);
  // The extra blocks after the sound's header: 7 holds the decoder's numbers, 46 bytes a channel.
  const unsigned char* numbers = nullptr;
  for (uint64_t at = 68, more = info & 1; more && at + 4 <= 60 + headers;) {
    const uint32_t block = Little32(bank + at);
    const uint32_t length = block >> 1 & 0xFFFFFF, type = block >> 25;
    more = block & 1;
    at += 4;
    if (at + length > 60 + headers) return false;
    if (type == 2 && length >= 4) rate = Little32(bank + at);
    if (type == 7 && length >= 46 * channels) numbers = bank + at;
    at += length;
  }
  if (!numbers || !rate || !samples || samples > data_size / (8 * channels) * 14) return false;
  const unsigned char* data = bank + data_at;
  out.assign(samples * channels, 0);
  for (size_t c = 0; c < channels; ++c) {
    int coefficient[16];
    for (int i = 0; i < 16; ++i) {
      coefficient[i] = int16_t(numbers[46 * c + 2 * i] << 8 | numbers[46 * c + 2 * i + 1]);
    }
    int64_t last = 0, before = 0;
    // The channel's n-th byte: 8 bytes are one predictor byte and 14 samples.
    auto byte = [&](size_t n) { return data[(n / 2) * 2 * channels + 2 * c + n % 2]; };
    for (size_t s = 0; s < samples;) {
      const size_t frame = s / 14 * 8;
      const unsigned head = byte(frame);
      const int c1 = coefficient[(head >> 4 & 7) * 2], c2 = coefficient[(head >> 4 & 7) * 2 + 1];
      for (size_t i = 0; i < 14 && s < samples; ++i, ++s) {
        const unsigned both = byte(frame + 1 + i / 2);
        int nibble = i % 2 ? both & 15 : both >> 4;
        if (nibble > 7) nibble -= 16;
        const int64_t value = std::clamp<int64_t>(
            ((int64_t(nibble) * (int64_t(1) << (head & 15)) * 2048) + 1024 + c1 * last + c2 * before) >> 11, -32768,
            32767);
        out[s * channels + c] = int16_t(value);
        before = last;
        last = value;
      }
    }
  }
  return true;
}

bool WriteWav(const fs::path& file, const std::vector<int16_t>& pcm, uint32_t rate) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  auto put = [&](uint32_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) out.put(char(value >> (8 * i)));
  };
  const uint32_t size = uint32_t(pcm.size() * 2);
  out.write("RIFF", 4);
  put(36 + size, 4);
  out.write("WAVEfmt ", 8);
  put(16, 4);
  put(1, 2);  // PCM
  put(2, 2);  // stereo
  put(rate, 4);
  put(rate * 4, 4);
  put(4, 2);
  put(16, 2);
  out.write("data", 4);
  put(size, 4);
  out.write(reinterpret_cast<const char*>(pcm.data()), std::streamsize(size));
  return bool(out.flush());
}

}  // namespace

void StartSpyroMusicExport(const fs::path& folder, const fs::path& wav) {
  std::thread([folder, wav] {
    try {
      std::ifstream in(folder / "content" / "level" / "Title.arc", std::ios::binary);
      if (!in) return;
      const std::vector<char> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      const std::string_view all(file.data(), file.size());
      std::vector<int16_t> pcm;
      uint32_t rate = 0;
      for (size_t at = all.find("FSB5"); at != std::string_view::npos; at = all.find("FSB5", at + 4)) {
        if (!DecodeMenuMusic(reinterpret_cast<const unsigned char*>(file.data()) + at, file.size() - at, pcm, rate)) {
          continue;
        }
        if (pcm.size() % 2) return;
        // Written beside it and renamed, so the player never opens a half-written file.
        const fs::path partial = fs::path(wav).concat(".part");
        std::error_code ec;
        fs::create_directories(wav.parent_path(), ec);
        if (WriteWav(partial, pcm, rate)) fs::rename(partial, wav, ec);
        fs::remove(partial, ec);
        return;
      }
    } catch (const std::exception&) {
      // No music then: the card is silent, as before.
    }
  }).detach();
}

bool IsWiiuSpyro(const Game& game) { return std::strcmp(game.key, "ssa") == 0; }

fs::path PortedRpx(const fs::path& folder) { return folder / "code" / kRpxName; }

bool IsSpyroPort(const fs::path& exe) { return exe.stem() == "Skylanders Spyro's Adventure"; }

fs::path BuiltPortExe(const fs::path& launcher_dir, const Game& game) {
  const fs::path exe = launcher_dir.parent_path() / "runtime" / game.exe;
  std::error_code ec;
  return fs::is_regular_file(exe, ec) ? exe : fs::path();
}

fs::path BuiltPortGame(const fs::path& exe) {
  const fs::path folder = exe.parent_path().parent_path().parent_path() / "game" / "extracted" /
                          "0005000010142d00_v0";
  std::error_code ec;
  return fs::is_regular_file(PortedRpx(folder), ec) ? folder : fs::path();
}

fs::path PortSaveDir(const Profile& profile, const fs::path& exe) {
  return IsMainProfile(profile) ? exe.parent_path().parent_path() / "save" : profile.root / "SSAPort" / "save";
}

bool LooksLikeWiiuGame(const fs::path& path) {
  std::error_code ec;
  return IsWuaFile(path) || fs::is_regular_file(PortedRpx(path), ec);
}

bool IsPortedSpyro(const fs::path& folder) {
  std::ifstream in(PortedRpx(folder), std::ios::binary);
  if (!in) return false;
  const std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return RightProgram(data);
}

void WiiuSpyroImport::Start(const fs::path& chosen, const fs::path& launcher_dir) {
  if (running()) return;
  work_ = std::make_shared<Work>();
  std::thread([work = work_, chosen, launcher_dir] {
    try {
      fs::path folder = chosen;
      std::string problem;
      if (IsWuaFile(chosen)) {
        folder = launcher_dir / "Games" / "wiiu-spyro";
        std::error_code ec;
        fs::create_directories(folder.parent_path(), ec);
        if (!IsPortedSpyro(folder)) problem = UnpackWua(chosen, folder);
      } else if (!IsPortedSpyro(folder)) {
        problem = "That isn't the Wii U Spyro's Adventure this port was made from.";
      }
      if (problem.empty() && !SaveChoice(launcher_dir, folder)) problem = "Couldn't write coreoflight.ini.";
      work->ok = problem.empty();
      work->message = problem.empty() ? "Wii U game added, ready to play." : problem;
    } catch (const std::exception& e) {
      work->message = std::string("Couldn't read that game: ") + e.what();
    }
    work->done = true;
  }).detach();
}

bool WiiuSpyroImport::Finished(std::string& message, bool& changed) {
  if (!work_ || !work_->done.load()) return false;
  message = work_->message;
  changed = work_->ok;
  work_.reset();
  return true;
}

}  // namespace coreoflight
