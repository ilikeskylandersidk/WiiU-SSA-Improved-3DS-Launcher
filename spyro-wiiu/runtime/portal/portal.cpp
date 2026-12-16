#include "portal/portal.h"
#include "portal/variants.h"

#include "cafe/runtime.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <random>
#include <string>
#include <system_error>
#include <vector>

namespace cafe::portal {
namespace {

constexpr size_t kFigureSize = 1024;
constexpr size_t kBlockSize = 16;
constexpr int kSlots = 8;

// Status bits of a slot, as the portal reports them.
constexpr uint8_t kAbsent = 0, kPresent = 1, kRemoved = 2, kAdded = 3;

struct Slot {
    std::array<uint8_t, kFigureSize> data{};
    std::filesystem::path path;
    int id = -1;
    bool present = false;
    uint8_t status = kAbsent;
    std::deque<uint8_t> changes; // one per status report
};

std::mutex g_mutex;
Slot g_slots[kSlots];
std::deque<std::array<uint8_t, kReportSize>> g_replies;
std::filesystem::path g_folder = "figures";
std::filesystem::path g_new_folder; // below g_folder, for figures made here
// The figure files under g_folder: by the name of the file, and by what is in
// it (id and variant), the latest used first.
std::map<std::wstring, std::filesystem::path> g_by_name;
std::map<uint32_t, std::vector<std::filesystem::path>> g_by_figure;
bool g_active = false;
uint8_t g_counter = 0;

bool tracing() {
    static const bool on = std::getenv("SSAPORT_TRACE_PORTAL") != nullptr;
    return on;
}

std::string utf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

void reply(std::initializer_list<uint8_t> bytes) {
    std::array<uint8_t, kReportSize> report{};
    std::copy(bytes.begin(), bytes.end(), report.begin());
    g_replies.push_back(report);
}

void save(const Slot& slot) {
    // Keep the file as it was before the game first changed it.
    std::error_code ignored;
    std::filesystem::path backup = slot.path;
    backup += ".bak";
    if (!std::filesystem::exists(backup, ignored)) {
        std::filesystem::copy_file(slot.path, backup, ignored);
    }
    std::ofstream file(slot.path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(slot.data.data()), slot.data.size());
    if (!file) log("note: cannot save the figure to %s", utf8(slot.path).c_str());
}

// CRC-16/CCITT-FALSE, which figures use to check their contents.
uint16_t crc16(const uint8_t* data, size_t size) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < size; ++i) {
        crc ^= uint16_t(data[i] << 8);
        for (int bit = 0; bit < 8; ++bit) {
            crc = uint16_t((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
        }
    }
    return crc;
}

// A figure that has never been played with.
std::array<uint8_t, kFigureSize> blank_figure(int id, int variant = 0) {
    std::array<uint8_t, kFigureSize> data{};
    std::random_device random;
    for (int i = 0; i < 4; ++i) data[i] = uint8_t(random());
    data[4] = data[0] ^ data[1] ^ data[2] ^ data[3];
    data[5] = 0x81;
    data[6] = 0x01;
    data[7] = 0x0F;
    // Access bits of the 16 sectors (the last block of each).
    for (int sector = 0; sector < 16; ++sector) {
        const uint8_t first[4] = {0x0F, 0x0F, 0x0F, 0x69}, rest[4] = {0x7F, 0x0F, 0x08, 0x69};
        std::memcpy(&data[sector * 64 + 0x36], sector == 0 ? first : rest, 4);
    }
    data[0x10] = uint8_t(id);
    data[0x11] = uint8_t(id >> 8);
    data[0x1C] = uint8_t(variant);
    data[0x1D] = uint8_t(variant >> 8);
    const uint16_t crc = crc16(data.data(), 0x1E);
    data[0x1E] = uint8_t(crc);
    data[0x1F] = uint8_t(crc >> 8);
    return data;
}

void take_off(Slot& slot) {
    if (!slot.present) return;
    slot.present = false;
    slot.changes.push_back(kRemoved);
    slot.changes.push_back(kAbsent);
}

// Caller holds the lock.
bool place(const std::filesystem::path& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "Cannot open " + utf8(path);
        return false;
    }
    std::array<uint8_t, kFigureSize> data{};
    file.read(reinterpret_cast<char*>(data.data()), data.size());
    if (file.gcount() != std::streamsize(kFigureSize) || file.peek() != EOF) {
        error = "Not a figure file (it must be exactly 1024 bytes): " + utf8(path);
        return false;
    }
    std::error_code ignored;
    for (const Slot& slot : g_slots) {
        if (slot.present && std::filesystem::equivalent(slot.path, path, ignored)) return true;
    }
    // Prefer a slot that has finished reporting its last removal.
    Slot* free = nullptr;
    for (Slot& slot : g_slots) {
        if (slot.present) continue;
        if (!free || (slot.changes.empty() && !free->changes.empty())) free = &slot;
    }
    if (!free) {
        error = "The portal is full.";
        return false;
    }
    free->data = data;
    free->path = path;
    free->id = data[0x10] | (data[0x11] << 8);
    free->present = true;
    free->changes.push_back(kAdded);
    free->changes.push_back(kPresent);
    log("portal: placed %s (figure ID %d)", utf8(path.filename()).c_str(), free->id);
    return true;
}

void query(uint8_t which, uint8_t block) {
    const int index = which & 0x0F;
    if (index >= kSlots || !g_slots[index].present || block >= kFigureSize / kBlockSize) {
        reply({'Q', 0x01, block});
        return;
    }
    std::array<uint8_t, kReportSize> report{};
    report[0] = 'Q';
    report[1] = uint8_t(0x10 | index);
    report[2] = block;
    std::memcpy(&report[3], &g_slots[index].data[block * kBlockSize], kBlockSize);
    g_replies.push_back(report);
}

void write(uint8_t which, uint8_t block, const uint8_t* bytes) {
    const int index = which & 0x0F;
    // Block 0 is the chip's read-only identity.
    if (index >= kSlots || !g_slots[index].present || block == 0 ||
        block >= kFigureSize / kBlockSize) {
        reply({'W', 0x01, block});
        return;
    }
    std::memcpy(&g_slots[index].data[block * kBlockSize], bytes, kBlockSize);
    save(g_slots[index]);
    reply({'W', uint8_t(0x10 | index), block});
}

} // namespace

namespace {

std::wstring lower(std::wstring text) {
    for (wchar_t& c : text) c = wchar_t(std::towlower(c));
    return text;
}

uint32_t figure_key(int id, int variant) { return uint32_t(id) << 16 | uint32_t(variant); }

// The first 0x20 bytes of a figure file: who it is.
bool read_identity(const std::filesystem::path& path, int& id, int& variant) {
    std::ifstream file(path, std::ios::binary);
    uint8_t head[0x20]{};
    if (!file.read(reinterpret_cast<char*>(head), sizeof head)) return false;
    id = head[0x10] | head[0x11] << 8;
    variant = head[0x1C] | head[0x1D] << 8;
    return true;
}

// Caller holds the lock.
void remember(const std::filesystem::path& path) {
    int id = 0, variant = 0;
    if (!read_identity(path, id, variant)) return;
    g_by_name.try_emplace(lower(path.stem().wstring()), path);
    g_by_figure[figure_key(id, variant)].push_back(path);
}

// Caller holds the lock.
void scan() {
    g_by_name.clear();
    g_by_figure.clear();
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> found;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator it(g_folder, error), end; !error && it != end;
         it.increment(error)) {
        const std::wstring extension = lower(it->path().extension().wstring());
        if (extension != L".sky" && extension != L".dump" && extension != L".bin" && extension != L".dmp") continue;
        // The launcher's copies of real toys stay as they are.
        if (lower(it->path().generic_wstring()).find(L"/real/") != std::wstring::npos) continue;
        std::error_code failed;
        if (it->file_size(failed) != kFigureSize || failed) continue;
        const auto time = it->last_write_time(failed);
        if (!failed) found.push_back({time, it->path()});
    }
    std::sort(found.rbegin(), found.rend());
    for (const auto& entry : found) remember(entry.second);
}

bool is_chase(const std::wstring& name) {
    return std::any_of(std::begin(kVariants), std::end(kVariants), [&](const Variant& v) {
        return std::strcmp(v.category, "Chase Variants") == 0 &&
               lower(std::filesystem::path(v.name).wstring()) == name;
    });
}

// Caller holds the lock.
std::filesystem::path find_figure(int id, int variant, const char* name) {
    const std::wstring wanted = lower(std::filesystem::path(name).wstring());
    std::error_code error;
    // A chase figure holds the same data as the plain one (Chrome Spyro: Spyro),
    // so only its file's name tells them apart.
    if (const auto at = g_by_figure.find(figure_key(id, variant)); at != g_by_figure.end()) {
        for (const auto& path : at->second) {
            if (lower(path.stem().wstring()) == wanted && std::filesystem::exists(path, error)) return path;
        }
        if (!is_chase(wanted)) {
            for (const auto& path : at->second) {
                if (!is_chase(lower(path.stem().wstring())) && std::filesystem::exists(path, error)) return path;
            }
        }
    }
    if (const auto at = g_by_name.find(wanted); at != g_by_name.end() && std::filesystem::exists(at->second, error)) {
        return at->second;
    }
    return g_folder / g_new_folder / (std::string(name) + ".sky");
}

// Makes the file of a figure that has none. Caller holds the lock.
bool make_figure(const std::filesystem::path& path, int id, int variant, std::string& error) {
    std::error_code failed;
    if (std::filesystem::exists(path, failed)) return true;
    std::filesystem::create_directories(path.parent_path(), failed);
    const auto data = blank_figure(id, variant);
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(data.data()), data.size());
    file.close();
    if (!file) {
        error = "Cannot create " + utf8(path);
        return false;
    }
    remember(path);
    return true;
}

// One 16-byte block of a figure, decrypted: AES-128 under the MD5 of the
// figure's first two blocks, the block's number and a fixed line of text.
bool decrypt_block(const std::array<uint8_t, kFigureSize>& data, uint8_t block, uint8_t (&out)[kBlockSize]) {
    constexpr char kConstant[] = " Copyright (C) 2010 Activision. All Rights Reserved. ";
    uint8_t material[0x21 + sizeof kConstant - 1];
    std::memcpy(material, data.data(), 0x20);
    material[0x20] = block;
    std::memcpy(material + 0x21, kConstant, sizeof kConstant - 1);
    uint8_t key[16], input[kBlockSize];
    std::memcpy(input, &data[block * kBlockSize], kBlockSize);
    if (BCryptHash(BCRYPT_MD5_ALG_HANDLE, nullptr, 0, material, sizeof material, key, sizeof key) < 0) return false;
    BCRYPT_KEY_HANDLE handle = nullptr;
    if (BCryptGenerateSymmetricKey(BCRYPT_AES_ECB_ALG_HANDLE, &handle, nullptr, 0, key, sizeof key, 0) < 0) return false;
    ULONG written = 0;
    const NTSTATUS status = BCryptDecrypt(handle, input, kBlockSize, nullptr, nullptr, 0, out, kBlockSize, &written, 0);
    BCryptDestroyKey(handle);
    return status >= 0 && written == kBlockSize;
}

bool blank_block(const std::array<uint8_t, kFigureSize>& data, uint8_t block) {
    const uint8_t* first = &data[block * kBlockSize];
    return std::all_of(first, first + kBlockSize, [](uint8_t b) { return b == 0; });
}

} // namespace

void set_folder(const std::filesystem::path& folder, const std::filesystem::path& new_folder) {
    std::lock_guard lock(g_mutex);
    g_folder = folder;
    g_new_folder = new_folder;
    scan();
}

void rescan() {
    std::lock_guard lock(g_mutex);
    scan();
}

bool figure_progress(const std::filesystem::path& path, int& level, int& gold) {
    std::array<uint8_t, kFigureSize> data{};
    std::ifstream file(path, std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(data.data()), data.size())) return false;
    // A figure keeps its progress twice; each copy starts with a block holding
    // a counter (at 9), a checksum, the experience and the gold.
    uint8_t areas[2][kBlockSize]{};
    bool valid[2]{};
    for (int i = 0; i < 2; ++i) {
        const uint8_t block = i == 0 ? 0x08 : 0x24;
        if (blank_block(data, block) || !decrypt_block(data, block, areas[i])) continue;
        uint8_t check[kBlockSize];
        std::memcpy(check, areas[i], kBlockSize);
        check[0x0E] = 0x05;
        check[0x0F] = 0x00;
        valid[i] = crc16(check, sizeof check) == (areas[i][0x0E] | areas[i][0x0F] << 8);
    }
    if (!valid[0] && !valid[1]) return false;
    const int which = !valid[0] ? 1 : valid[1] && uint8_t(areas[0][9] + 1) == areas[1][9] ? 1 : 0;
    const uint8_t* area = areas[which];
    uint32_t experience = area[0] | area[1] << 8 | area[2] << 16;
    gold = area[3] | area[4] << 8;
    // Experience gained above level 10 (in the later games) is kept apart.
    uint8_t extra[2][kBlockSize]{};
    const bool has[2] = {!blank_block(data, 0x11) && decrypt_block(data, 0x11, extra[0]),
                         !blank_block(data, 0x2D) && decrypt_block(data, 0x2D, extra[1])};
    if ((has[0] || has[1]) && (area[0x16] & 1)) {
        const int newer = !has[0] || (has[1] && uint8_t(extra[0][2] + 1) == extra[1][2]) ? 1 : 0;
        const uint8_t* e = extra[newer];
        experience += uint32_t(e[3] | e[4] << 8) +
                      (uint32_t(e[8]) | uint32_t(e[9]) << 8 | uint32_t(e[10]) << 16 | uint32_t(e[11]) << 24);
    }
    constexpr uint32_t kLevels[] = {0,     1000,  2200,  3800,  6000,   9000,   13000,  18200,  24800,  33000,
                                    42700, 53900, 66600, 80800, 96500, 113700, 132400, 152600, 174300, 197500};
    level = 0;
    for (const uint32_t needed : kLevels) level += experience >= needed;
    return true;
}

void command(const uint8_t* data, size_t size) {
    std::array<uint8_t, kReportSize> in{};
    std::memcpy(in.data(), data, std::min(size, in.size()));
    std::lock_guard lock(g_mutex);
    if (tracing()) {
        log("portal command: %c %02X %02X %02X (%zu bytes)", in[0], in[1], in[2], in[3], size);
    }
    switch (in[0]) {
    case 'R': // reset: the reply identifies the portal
        g_active = false;
        g_replies.clear();
        reply({'R', 0x02, 0x1B});
        break;
    case 'A': // start or stop reporting figures
        if (in[1] != 0 && !g_active) {
            for (Slot& slot : g_slots) {
                if (slot.present && slot.changes.empty()) {
                    slot.changes.push_back(kAdded);
                    slot.changes.push_back(kPresent);
                }
            }
        }
        g_active = in[1] != 0;
        reply({'A', in[1], 0xFF, 0x77});
        break;
    case 'Q': query(in[1], in[2]); break;
    case 'W': write(in[1], in[2], &in[3]); break;
    case 'J': reply({'J'}); break;
    case 'M': reply({'M', in[1], 0x00, 0x19}); break;
    default: break; // colours ('C', 'L') and status requests need no reply
    }
}

bool has_reply() {
    std::lock_guard lock(g_mutex);
    return !g_replies.empty();
}

bool next_report(uint8_t (&out)[kReportSize]) {
    std::lock_guard lock(g_mutex);
    if (!g_replies.empty()) {
        std::memcpy(out, g_replies.front().data(), kReportSize);
        g_replies.pop_front();
        return true;
    }
    uint32_t status = 0;
    for (int i = kSlots - 1; i >= 0; --i) {
        Slot& slot = g_slots[i];
        if (!slot.changes.empty()) {
            slot.status = slot.changes.front();
            slot.changes.pop_front();
        }
        status = (status << 2) | slot.status;
    }
    std::memset(out, 0, kReportSize);
    out[0] = 'S';
    for (int i = 0; i < 4; ++i) out[1 + i] = uint8_t(status >> (8 * i));
    out[5] = g_counter++;
    out[6] = g_active ? 1 : 0;
    return false;
}

bool place_file(const std::filesystem::path& path, std::string& error) {
    std::lock_guard lock(g_mutex);
    return place(path, error);
}

bool toggle_character(int id, std::string& error) {
    if (id < 0 || id >= kCharacterCount) {
        error = "No such character.";
        return false;
    }
    std::lock_guard lock(g_mutex);
    bool removed = false;
    for (Slot& slot : g_slots) {
        if (slot.present && slot.id == id) {
            take_off(slot);
            removed = true;
        }
    }
    if (removed) {
        log("portal: removed %s", kCharacters[id]);
        return true;
    }
    const std::filesystem::path path = find_figure(id, 0, kCharacters[id]);
    if (!make_figure(path, id, 0, error)) return false;
    return place(path, error);
}

std::filesystem::path figure_path(int id, int variant, const char* name) {
    std::lock_guard lock(g_mutex);
    return find_figure(id, variant, name);
}

bool place_variant(int id, int variant, const char* name, std::string& error) {
    std::lock_guard lock(g_mutex);
    const std::filesystem::path path = find_figure(id, variant, name);
    std::error_code failed;
    if (std::filesystem::exists(path, failed)) {
        // Makes it the most recently used one.
        std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now(), failed);
    } else if (!make_figure(path, id, variant, error)) {
        return false;
    }
    return place(path, error);
}

bool empty() {
    std::lock_guard lock(g_mutex);
    for (const Slot& slot : g_slots) {
        if (slot.present) return false;
    }
    return true;
}

bool has_skylander() {
    std::lock_guard lock(g_mutex);
    for (const Slot& slot : g_slots) {
        if (slot.present && kind_of(slot.id) == Kind::Skylander) return true;
    }
    return false;
}

void remove_kind(Kind kind) {
    std::lock_guard lock(g_mutex);
    for (Slot& slot : g_slots) {
        if (slot.present && kind_of(slot.id) == kind) take_off(slot);
    }
}

bool is_placed(const std::filesystem::path& path) {
    std::lock_guard lock(g_mutex);
    std::error_code ignored;
    for (const Slot& slot : g_slots) {
        if (slot.present && std::filesystem::equivalent(slot.path, path, ignored)) return true;
    }
    return false;
}

void remove_file(const std::filesystem::path& path) {
    std::lock_guard lock(g_mutex);
    std::error_code ignored;
    for (Slot& slot : g_slots) {
        if (slot.present && std::filesystem::equivalent(slot.path, path, ignored)) {
            take_off(slot);
            log("portal: removed figure ID %d", slot.id);
        }
    }
}

bool is_on_portal(int id) {
    std::lock_guard lock(g_mutex);
    for (const Slot& slot : g_slots) {
        if (slot.present && slot.id == id) return true;
    }
    return false;
}

void remove_all() {
    std::lock_guard lock(g_mutex);
    for (Slot& slot : g_slots) take_off(slot);
    log("portal: all figures removed");
}

} // namespace cafe::portal
