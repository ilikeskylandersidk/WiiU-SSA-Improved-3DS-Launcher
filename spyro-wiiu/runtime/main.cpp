// Stand-in runtime: puts tfbGame_cafe.rpx into guest memory, sets up the Wii U
// system state the game expects and runs its entry point. It stops at the
// first thing the game needs that does not exist yet.
// Based on Tekken-Tag-2-Recompiled's main.cpp and loader.cpp (MIT, see LICENSE).

#include "settings.h"
#include "cafe/export.h"
#include "cafe/generated.h"
#include "cafe/layout.h"
#include "cafe/runtime.h"
#include "cafe/sysmem.h"
#include "debug_menu.h"
#include "host/audio.h"
#include "host/window.h"
#include "mod.h"
#include "os/fs.h"
#include "portal/portal.h"
#include "rpx.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <bcrypt.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace cafe::os {
void init_heaps(uint32_t mem2_begin);
int run_main_thread(uint32_t entry, uint32_t argc, uint32_t argv, uint32_t stack_size,
                    uint32_t sda_base, uint32_t sda2_base);
} // namespace cafe::os

namespace {

using namespace cafe;

std::string sha256_hex(const std::vector<uint8_t>& data) {
    unsigned char digest[32];
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(data.data()),
                   static_cast<ULONG>(data.size()), digest, sizeof digest) != 0) {
        fatal("cannot compute SHA-256");
    }
    std::string hex;
    for (const unsigned char byte : digest) {
        char text[3];
        std::snprintf(text, sizeof text, "%02x", byte);
        hex += text;
    }
    return hex;
}

// SSAPORT_FIGURE="Spyro;C:\path\dump.sky" puts figures on the portal at
// start-up: character names or figure files, separated by semicolons.
void place_startup_figures() {
    const char* list = std::getenv("SSAPORT_FIGURE");
    if (!list) return;
    const std::string text(list);
    for (size_t pos = 0; pos < text.size();) {
        const size_t found = text.find(';', pos);
        const size_t end = found == std::string::npos ? text.size() : found;
        const std::string item = text.substr(pos, end - pos);
        pos = end + 1;
        if (item.empty()) continue;
        int id = 0;
        while (id < portal::kCharacterCount && item != portal::kCharacters[id]) ++id;
        std::string error;
        const bool placed = id < portal::kCharacterCount ? portal::toggle_character(id, error)
                                                         : portal::place_file(item, error);
        if (!placed) log("portal: %s", error.c_str());
    }
}

// The debug menu gets its own saves and figures, so that trying things out
// cannot change normal progress. They start as a copy of it.
std::filesystem::path progress_folder(const std::filesystem::path& normal) {
    if (!debug_menu::enabled()) return normal;
    std::filesystem::path separate = normal;
    separate += "_debug";
    std::error_code error;
    if (!std::filesystem::exists(separate, error) && std::filesystem::exists(normal, error)) {
        std::filesystem::copy(normal, separate, std::filesystem::copy_options::recursive, error);
        // A partial copy would look like real progress next time: stop here.
        if (error) fatal("cannot copy %s to %s", normal.string().c_str(), separate.string().c_str());
    }
    log("debug menu: using %s", separate.string().c_str());
    return separate;
}

// Returns the first address past the game's data, where free memory starts.
uint32_t load_game(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        fatal("cannot open %s", path.string().c_str());
    }
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(file), {}};
    const std::string digest = sha256_hex(bytes);
    if (digest != cafe_program_info.rpx_sha256) {
        fatal("this is not the RPX the code was generated from\n  expected %s\n  found    %s",
              cafe_program_info.rpx_sha256, digest.c_str());
    }

    // Same loader as the recompiler, so addresses in the generated code match.
    const rpx::Image image = rpx::load(bytes);
    uint32_t data_end = layout::kMem2Base;
    for (const auto& section : image.sections) {
        if (!section.allocated() || section.size == 0 || section.address == 0 ||
            (section.type != rpx::kShtProgbits && section.type != rpx::kShtNobits)) {
            continue;
        }
        commit_guest_memory(section.address, section.size); // fresh pages are zero
        if (section.type == rpx::kShtProgbits) {
            std::memcpy(guest_pointer(section.address), section.data.data(), section.size);
        }
        if (section.address >= layout::kMem2Base) {
            data_end = std::max(data_end, section.address + section.size);
        }
    }
    // The same code changes the translator made, and the data that goes with them.
    if (cafe_code_cave.value != 0) {
        commit_guest_memory(cafe_code_cave.address, cafe_code_cave.value);
    }
    for (size_t i = 0; i < cafe_code_patch_count; ++i) {
        const uint32_t word = __builtin_bswap32(cafe_code_patches[i].value);
        std::memcpy(guest_pointer(cafe_code_patches[i].address), &word, sizeof word);
    }
    commit_guest_memory(layout::kDataImportBase,
                        layout::kDataImportLimit - layout::kDataImportBase);
    return data_end;
}

// Objects the game imports as data are created by the library that owns them;
// anything the runtime does not provide yet stays zeroed.
void init_data_imports() {
    int empty = 0;
    for (size_t i = 0; i < cafe_guest_import_count; ++i) {
        const GuestImport& import = cafe_guest_imports[i];
        if (!import.is_data) continue;
        if (const DataExport* data = find_data_export(import.module, import.name)) {
            data->initialize(import.address);
        } else {
            ++empty;
        }
    }
    log("note: %d imported data objects are not provided yet and are left zeroed", empty);
}

} // namespace

#ifdef _WIN32
// The program has no console window of its own. Started from a terminal or a
// script, its messages go there (unless they are already redirected).
void use_parent_console() {
    const auto missing = [](DWORD which) {
        const HANDLE handle = GetStdHandle(which);
        return handle == nullptr || handle == INVALID_HANDLE_VALUE;
    };
    const bool out = missing(STD_OUTPUT_HANDLE), err = missing(STD_ERROR_HANDLE);
    if ((!out && !err) || !AttachConsole(ATTACH_PARENT_PROCESS)) return;
    FILE* stream = nullptr;
    if (out) freopen_s(&stream, "CONOUT$", "w", stdout);
    if (err) freopen_s(&stream, "CONOUT$", "w", stderr);
}
#else
void use_parent_console() {}
#endif

// The first time the game keeps its figures somewhere else (the launcher's
// figures folder), the ones it had in the project folder are copied there, so
// that nobody starts again from nothing. The old files stay.
void copy_old_figures(const std::filesystem::path& old_folder,
                      const std::filesystem::path& new_folder) {
    std::error_code error;
    const auto marker = new_folder / ".copied-from-ssaport";
    if (std::filesystem::exists(marker, error) || !std::filesystem::is_directory(old_folder, error)) return;
    std::filesystem::create_directories(new_folder, error);
    if (error) return;
    int copied = 0;
    for (std::filesystem::directory_iterator it(old_folder, error), end; !error && it != end; it.increment(error)) {
        if (it->path().extension() != ".sky") continue;
        std::error_code failed;
        if (std::filesystem::copy_file(it->path(), new_folder / it->path().filename(),
                                       std::filesystem::copy_options::skip_existing, failed)) {
            ++copied;
        }
        if (failed) return; // try again next time
    }
    if (!error) std::ofstream(marker) << "1\n";
    log("portal: copied %d figures from the project's figures folder", copied);
}

int wmain(int argc, wchar_t** argv) {
    use_parent_console();
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    // The project folder, above build\runtime.
    const auto project = std::filesystem::path(self).parent_path().parent_path().parent_path();
    const auto settings_file = project / "settings.toml";
    // The launcher's Settings screen asks what there is to set, then quits us.
    if (argc == 2 && std::wstring_view(argv[1]).starts_with(L"--settings_schema=")) {
        return settings::write_schema(argv[1] + std::wstring_view(L"--settings_schema=").size(), settings_file) ? 0 : 1;
    }
    settings::apply(settings_file);
    // Without a path (double-clicking the program in build\runtime), the game
    // in the project's game folder.
    std::wstring game_path;
    // --figures= and --save=: where the launcher wants them kept.
    std::filesystem::path figures_option, save_option;
    for (int i = 1; i < argc; ++i) {
        const std::wstring_view argument(argv[i]);
        if (argument.starts_with(L"--figures=")) {
            figures_option = argument.substr(std::wstring_view(L"--figures=").size());
        } else if (argument.starts_with(L"--save=")) {
            save_option = argument.substr(std::wstring_view(L"--save=").size());
        } else {
            game_path = argument;
        }
    }
    if (game_path.empty()) {
        const auto found = project / "game/extracted/0005000010142d00_v0/code/tfbGame_cafe.rpx";
        if (std::filesystem::exists(found)) game_path = found.wstring();
    }
    if (game_path.empty()) {
        std::fprintf(stderr, "usage: \"Skylanders Spyro's Adventure.exe\" path\\to\\tfbGame_cafe.rpx\n");
        return 2;
    }
    open_log();
    install_fault_handler();
    reserve_guest_memory();
    init_system_heap();
    uint32_t free_memory = 0;
    try {
        free_memory = load_game(game_path.c_str());
    } catch (const std::exception& error) {
        fatal("cannot load the game: %s", error.what());
    }
    build_dispatch_table();
    // <title>\code\tfbGame_cafe.rpx: the game's files are next to "code", and
    // saves go to build\save, next to the runtime's own folder.
    const std::filesystem::path rpx = std::filesystem::absolute(game_path);
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    mod::open(std::filesystem::path(exe).parent_path());
    os::open_game_files(rpx.parent_path().parent_path(),
                        progress_folder(!save_option.empty()
                                            ? save_option
                                            : std::filesystem::path(exe).parent_path().parent_path() / "save"));
    // figures\ is in the project folder, above build\runtime, so that cleaning
    // the build does not lose progress saved on figures.
    const auto old_figures = project / "figures";
    if (figures_option.empty()) {
        portal::set_folder(progress_folder(old_figures), {});
    } else {
        // The launcher's folder holds every game's figures: new ones go in
        // this game's folder there.
        const wchar_t* own = L"Spyro's Adventure";
        if (!debug_menu::enabled()) copy_old_figures(old_figures, figures_option / own);
        portal::set_folder(progress_folder(figures_option), own);
    }
    place_startup_figures();
    os::init_heaps(free_memory);
    init_data_imports();
    log("game loaded: %zu functions, %zu system imports, entry 0x%08X",
        cafe_guest_function_count, cafe_guest_import_count, cafe_program_info.entry_point);
    host::open_audio();
    log("starting the game...");

    // argv = { "tfbGame_cafe.rpx" }, as the Cafe loader passes it.
    const uint32_t arguments = system_alloc(8);
    const uint32_t name = system_alloc(32);
    std::strcpy(reinterpret_cast<char*>(guest_pointer(name)), "tfbGame_cafe.rpx");
    *reinterpret_cast<uint32_t*>(guest_pointer(arguments)) = __builtin_bswap32(name);

    const auto run = [&] {
        return os::run_main_thread(cafe_program_info.entry_point, 1, arguments,
                                   cafe_program_info.stack_size, cafe_program_info.sda_base,
                                   cafe_program_info.sda2_base);
    };
    // Windows delivers a window's messages to the thread that made it, so the
    // main thread looks after the window and the game runs beside it.
    // SSAPORT_GPU=null runs without a window and draws nothing.
    const char* gpu = std::getenv("SSAPORT_GPU");
    int result = 0;
    if ((gpu && std::strcmp(gpu, "null") == 0) ||
        !host::open_window(L"Skylanders Spyro's Adventure")) {
        result = run();
    } else {
        std::atomic<bool> finished{false};
        std::thread game([&] {
            result = run();
            finished = true;
        });
        if (!host::run_event_loop([&] { return finished.load(); })) {
            log("the window was closed");
            std::fflush(nullptr);
            std::_Exit(0); // the game's threads are still running
        }
        game.join();
    }
    log("the game's main thread ended with %d", result);
    return result;
}

#ifndef _WIN32
int main(int argc, char** argv) {
    std::vector<std::wstring> arguments;
    for (int i = 0; i < argc; ++i) arguments.push_back(std::filesystem::path(argv[i]).wstring());
    std::vector<wchar_t*> pointers;
    for (std::wstring& argument : arguments) pointers.push_back(argument.data());
    pointers.push_back(nullptr);
    const int result = wmain(argc, pointers.data());
    std::fflush(nullptr);
    std::_Exit(result); // some of the game's threads may still be running
}
#endif
