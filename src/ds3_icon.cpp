#include "ds3_icon.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

#include "hub_log.h"

namespace coreoflight {

namespace fs = std::filesystem;

#ifdef _WIN32
namespace {

struct Picture {
  int side = 0;
  std::vector<std::array<float, 3>> px;  // blue, green, red
};

// A picture of an SMDH: RGB565 in 8x8 tiles, the pixels of a tile in Z order.
Picture ReadPicture(const std::vector<unsigned char>& smdh, size_t at, int side) {
  Picture p{side, std::vector<std::array<float, 3>>(size_t(side) * side)};
  for (int i = 0; i < side * side; ++i) {
    const int tile = i / 64, w = i % 64;
    const int x = tile % (side / 8) * 8 + ((w & 1) | ((w >> 1) & 2) | ((w >> 2) & 4));
    const int y = tile / (side / 8) * 8 + (((w >> 1) & 1) | ((w >> 2) & 2) | ((w >> 3) & 4));
    const unsigned v = smdh[at + i * 2] | unsigned(smdh[at + i * 2 + 1]) << 8;
    const unsigned r = v >> 11, g = (v >> 5) & 63, b = v & 31;
    p.px[size_t(y) * side + x] = {float(b << 3 | b >> 2), float(g << 2 | g >> 4), float(r << 3 | r >> 2)};
  }
  return p;
}

// To another size (Lanczos): the rows, turned on their side; twice gives the whole picture.
Picture Resize(const Picture& from, int side) {
  if (from.side == side) return from;
  std::vector<std::array<float, 3>> cur = from.px;
  int w = from.side, h = from.side;
  for (int pass = 0; pass < 2; ++pass) {
    const float k = float(w) / side, stretch = std::max(k, 1.0f);
    std::vector<std::array<float, 3>> out(size_t(side) * h);
    for (int x = 0; x < side; ++x) {
      const float c = (x + 0.5f) * k - 0.5f;
      const int lo = int(std::ceil(c - 3 * stretch)), hi = int(std::floor(c + 3 * stretch));
      for (int y = 0; y < h; ++y) {
        std::array<float, 3> sum{};
        float total = 0;
        for (int i = lo; i <= hi; ++i) {
          const float t = (float(i) - c) / stretch * 3.14159265f;
          const float f = std::fabs(t) < 1e-4f ? 1.0f : 3 * std::sin(t) * std::sin(t / 3) / (t * t);
          const auto& q = cur[size_t(y) * w + std::clamp(i, 0, w - 1)];
          for (int n = 0; n < 3; ++n) sum[n] += q[n] * f;
          total += f;
        }
        for (float& v : sum) v /= total;
        out[size_t(x) * h + y] = sum;  // (turned)
      }
    }
    cur = std::move(out);
    w = h;
    h = side;
  }
  return {side, std::move(cur)};
}

std::vector<unsigned char> Dib(const Picture& p) {
  const int n = p.side;
  BITMAPINFOHEADER head{};
  head.biSize = sizeof(head);
  head.biWidth = n;
  head.biHeight = n * 2;  // (with the mask)
  head.biPlanes = 1;
  head.biBitCount = 32;
  std::vector<unsigned char> out(sizeof(head));
  std::memcpy(out.data(), &head, sizeof(head));
  for (int y = n - 1; y >= 0; --y) {
    for (int x = 0; x < n; ++x) {
      for (float v : p.px[size_t(y) * n + x]) out.push_back((unsigned char)(std::clamp(v, 0.0f, 255.0f) + 0.5f));
      out.push_back(255);
    }
  }
  out.resize(out.size() + size_t((n + 31) / 32 * 4) * n);
  return out;
}

bool HasIcon(const fs::path& exe) {
  const HMODULE m = LoadLibraryExW(exe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
  if (!m) return true;  // (not a program that could get one)
  bool found = false;
  EnumResourceNamesW(m, MAKEINTRESOURCEW(14), [](HMODULE, LPCWSTR, LPWSTR, LONG_PTR p) -> BOOL {
    *reinterpret_cast<bool*>(p) = true;
    return FALSE;
  }, reinterpret_cast<LONG_PTR>(&found));
  FreeLibrary(m);
  return found;
}

}  // namespace

void SetDs3ExeIcon(const fs::path& exe, const fs::path& smdh_file) {
  std::error_code ec;
  if (!fs::is_regular_file(exe, ec) || !fs::is_regular_file(smdh_file, ec) || HasIcon(exe)) return;
  std::ifstream in(smdh_file, std::ios::binary);
  const std::vector<unsigned char> smdh((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  constexpr size_t kSmall = 0x2040, kLarge = 0x24C0;  // 24x24 and 48x48
  if (smdh.size() < kLarge + 48 * 48 * 2 || std::memcmp(smdh.data(), "SMDH", 4) != 0) return;
  const Picture small_one = ReadPicture(smdh, kSmall, 24), large = ReadPicture(smdh, kLarge, 48);

  // Into a copy, which then takes the program's place: whatever goes wrong, the game still starts.
  fs::path copy = exe;
  copy += L".new";
  fs::copy_file(exe, copy, fs::copy_options::overwrite_existing, ec);
  if (ec) return;
  const HANDLE update = BeginUpdateResourceW(copy.c_str(), FALSE);
  bool ok = update != nullptr;
  std::vector<unsigned char> group = {0, 0, 1, 0, 0, 0};
  auto put = [&](unsigned v, int bytes) {
    for (int i = 0; i < bytes; ++i) group.push_back((unsigned char)(v >> (8 * i)));
  };
  unsigned id = 0;
  for (const int side : {16, 24, 32, 48, 64, 256}) {
    if (!ok) break;
    std::vector<unsigned char> dib = Dib(Resize(side <= 24 ? small_one : large, side));
    ++id;
    put(unsigned(side) & 255, 1), put(unsigned(side) & 255, 1), put(0, 2), put(1, 2), put(32, 2);
    put(unsigned(dib.size()), 4), put(id, 2);
    ok = UpdateResourceW(update, MAKEINTRESOURCEW(3), MAKEINTRESOURCEW(id), 0, dib.data(), DWORD(dib.size()));
  }
  group[4] = (unsigned char)id;
  ok = ok && UpdateResourceW(update, MAKEINTRESOURCEW(14), MAKEINTRESOURCEW(1), 0, group.data(), DWORD(group.size()));
  if (update) ok = EndUpdateResourceW(update, !ok) && ok;
  if (ok) {
    fs::rename(copy, exe, ec);  // (not while the game runs: then the next time)
    ok = !ec;
  }
  if (!ok) fs::remove(copy, ec);
  const std::u8string name = exe.filename().u8string();
  HubLog("3DS: " + std::string(name.begin(), name.end()) + (ok ? " got the game's icon" : ": the icon couldn't be set"));
}
#else
void SetDs3ExeIcon(const fs::path&, const fs::path&) {}
#endif

}  // namespace coreoflight
