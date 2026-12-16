// coreinit FS: the Wii U file functions, over the extracted game folder.
//
//   /vol/content, /vol/code, /vol/meta  the folders of the extracted title,
//                                       read-only
//   /vol/save                           build\save (created as needed)
//
// Relative paths are taken from /vol/content. Windows already ignores letter
// case in file names, as the console does.
//
// Status values, the FSStat layout and the function signatures follow
// Tekken-Tag-2-Recompiled's fs.cpp (MIT, see runtime/LICENSE). FSClient and
// FSCmdBlock are opaque to the title; asynchronous calls do their work at
// once and then deliver the completion.

#include "mod.h"
#include "kernel.h"
#include "fs.h"

#include "cafe/export.h"
#include "cafe/runtime.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace cafe::os {
namespace {

namespace stdfs = std::filesystem;

enum Status : int32_t {
    kOk = 0,
    kEnd = -2,
    kNotFound = -6,
    kNotFile = -7,
    kNotDir = -8,
    kAccessError = -9,
    kPermissionError = -10,
    kMediaError = -17,
};

struct File {
    FILE* stream = nullptr;
    ~File() {
        if (stream) std::fclose(stream);
    }
};

struct Directory {
    std::vector<stdfs::directory_entry> entries;
    size_t next = 0;
};

std::mutex g_mutex; // guards everything below
stdfs::path g_title_root, g_save_root;
std::map<int32_t, std::unique_ptr<File>> g_files;
std::map<int32_t, Directory> g_directories;
std::map<uint32_t, int32_t> g_last_status; // FSClient -> last FSStatus
int32_t g_next_handle = 1;

// SSAPORT_TRACE_FS=1 logs every open, stat and read.
bool tracing() {
    static const bool enabled = std::getenv("SSAPORT_TRACE_FS") != nullptr;
    return enabled;
}

#ifndef _WIN32
// Linux tells letter case apart in file names, the console and Windows do not:
// the name in `folder` that is `name` but for case. `name` itself if there is
// none. The game's own folders do not change, so each is read once.
stdfs::path any_case(const stdfs::path& folder, const std::string& name, bool keep) {
    std::error_code error;
    if (stdfs::exists(folder / name, error)) return folder / name;
    const auto lower = [](std::string text) {
        for (char& c : text) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        }
        return text;
    };
    using Names = std::map<std::string, std::string>; // lower case -> as it is
    static std::mutex mutex;
    static std::map<std::string, Names> folders;
    std::lock_guard lock(mutex);
    const auto [at, added] = folders.try_emplace(folder.string());
    if (added || !keep) {
        at->second.clear();
        for (stdfs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
            const std::string own = it->path().filename().string();
            at->second.try_emplace(lower(own), own);
        }
    }
    const auto found = at->second.find(lower(name));
    return folder / (found == at->second.end() ? name : found->second);
}
#endif

struct Resolved {
    stdfs::path host;
    bool writable = false;
};

// Maps a guest path onto the host. False for paths outside the known volumes,
// including ones that try to climb out with "..".
bool resolve(std::string_view guest, Resolved& out) {
    std::string path(guest);
    if (path.empty()) return false;
    if (path.front() != '/') path = "/vol/content/" + path;

    std::vector<std::string> parts;
    for (size_t at = 0; at < path.size();) {
        const size_t slash = path.find('/', at);
        const size_t end = slash == std::string::npos ? path.size() : slash;
        const std::string part = path.substr(at, end - at);
        at = end + 1;
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            if (parts.empty()) return false;
            parts.pop_back();
            continue;
        }
        if (part.find_first_of("\\:") != std::string::npos) return false;
        parts.push_back(part);
    }
    if (parts.size() < 2 || parts[0] != "vol") return false;

    const std::string& volume = parts[1];
    if (volume == "content" || volume == "code" || volume == "meta") {
        out.host = g_title_root / volume;
        out.writable = false;
    } else if (volume == "save") {
        out.host = g_save_root;
        out.writable = true;
    } else {
        return false;
    }
    for (size_t i = 2; i < parts.size(); ++i) {
#ifdef _WIN32
        out.host /= stdfs::path(std::u8string(parts[i].begin(), parts[i].end()));
#else
        out.host = any_case(out.host, parts[i], !out.writable);
#endif
    }
    // The mod's copy of a game file is read in place of the game's.
    if (volume == "content" && parts.size() > 2) {
        cafe::mod::find_content(out.host.lexically_relative(g_title_root / "content"), out.host);
    }
    return true;
}

// FSErrorFlag bits a caller lists in errorMask to receive that status back
// instead of the system's fatal error screen.
uint32_t mask_bit(int32_t status) {
    switch (status) {
    case kNotFound: return 0x8;
    case kNotFile: return 0x10;
    case kNotDir: return 0x20;
    case kAccessError: return 0x40;
    case kPermissionError: return 0x80;
    default: return 0;
    }
}

int32_t finish(uint32_t client, int32_t status, uint32_t mask, const char* operation,
               std::string_view path = {}) {
    {
        std::lock_guard lock(g_mutex);
        g_last_status[client] = status;
    }
    if (status < 0 && status != kEnd && !(mask & mask_bit(status))) {
        log("FS: %s %.*s failed with status %d, which the game did not say it expects", operation,
            static_cast<int>(path.size()), path.data(), status);
    } else if (tracing() && !path.empty()) {
        log("fs: %s %.*s -> %d", operation, static_cast<int>(path.size()), path.data(), status);
    }
    return status;
}

// FSStat, 0x64 bytes: flags, permissions, owner, group, size, allocated size.
void write_stat(uint8_t* out, bool directory, uint64_t size) {
    std::memset(out, 0, 0x64);
    *reinterpret_cast<be<uint32_t>*>(out + 0x00) = directory ? 0x80000000u : 0x01000000u;
    *reinterpret_cast<be<uint32_t>*>(out + 0x04) = 0x666;
    *reinterpret_cast<be<uint32_t>*>(out + 0x10) = static_cast<uint32_t>(size);
    *reinterpret_cast<be<uint32_t>*>(out + 0x14) = static_cast<uint32_t>(size);
}

File* file_for(int32_t handle) {
    std::lock_guard lock(g_mutex);
    const auto it = g_files.find(handle);
    return it == g_files.end() ? nullptr : it->second.get();
}

// ---------------------------------------------------------------- operations

int32_t open_file(std::string_view path, std::string_view mode, be<int32_t>* handle) {
    Resolved target;
    if (!resolve(path, target) || mode.empty()) return kNotFound;
    const bool writing = mode.find_first_of("wa+") != std::string_view::npos;
    if (writing && !target.writable) return kPermissionError;
    std::error_code error;
    if (stdfs::is_directory(target.host, error)) return kNotFile;

    std::wstring host_mode;
    for (const char c : mode) {
        if (c == 'r' || c == 'w' || c == 'a' || c == '+') host_mode += static_cast<wchar_t>(c);
    }
    host_mode += L'b';
    auto file = std::make_unique<File>();
    file->stream = _wfopen(target.host.c_str(), host_mode.c_str());
    if (!file->stream) return kNotFound;

    std::lock_guard lock(g_mutex);
    const int32_t h = g_next_handle++;
    g_files[h] = std::move(file);
    if (handle) *handle = h;
    return kOk;
}

// Returns the number of whole `size`-byte items transferred, or a status.
int32_t read_file(int32_t handle, uint8_t* destination, uint32_t size, uint32_t count,
                  const uint32_t* position) {
    File* file = file_for(handle);
    if (!file) return kMediaError;
    if (size == 0 || count == 0) return 0;
    if (position && _fseeki64(file->stream, *position, SEEK_SET) != 0) return kMediaError;
    const size_t bytes = std::fread(destination, 1, size_t{size} * count, file->stream);
    if (std::ferror(file->stream)) return kMediaError;
    if (tracing()) log("fs: read handle %d, %zu bytes", handle, bytes);
    return static_cast<int32_t>(bytes / size);
}

int32_t write_file(int32_t handle, const uint8_t* source, uint32_t size, uint32_t count,
                   const uint32_t* position) {
    File* file = file_for(handle);
    if (!file) return kMediaError;
    if (size == 0 || count == 0) return 0;
    if (position && _fseeki64(file->stream, *position, SEEK_SET) != 0) return kMediaError;
    const size_t bytes = std::fwrite(source, 1, size_t{size} * count, file->stream);
    if (std::fflush(file->stream) != 0) return kMediaError;
    return static_cast<int32_t>(bytes / size);
}

int32_t seek_file(int32_t handle, uint32_t position) {
    File* file = file_for(handle);
    if (!file) return kMediaError;
    return _fseeki64(file->stream, position, SEEK_SET) == 0 ? kOk : kMediaError;
}

int32_t tell_file(int32_t handle, be<uint32_t>* position) {
    File* file = file_for(handle);
    if (!file) return kMediaError;
    if (position) *position = static_cast<uint32_t>(_ftelli64(file->stream));
    return kOk;
}

// Size of an open file, leaving its position where it was.
bool file_size(FILE* stream, uint64_t& size) {
    const int64_t here = _ftelli64(stream);
    if (here < 0 || _fseeki64(stream, 0, SEEK_END) != 0) return false;
    size = static_cast<uint64_t>(_ftelli64(stream));
    return _fseeki64(stream, here, SEEK_SET) == 0;
}

int32_t is_eof(int32_t handle) {
    File* file = file_for(handle);
    uint64_t size = 0;
    if (!file || !file_size(file->stream, size)) return kMediaError;
    return static_cast<uint64_t>(_ftelli64(file->stream)) >= size ? kEnd : kOk;
}

int32_t close_file(int32_t handle) {
    std::lock_guard lock(g_mutex);
    return g_files.erase(handle) ? kOk : kMediaError;
}

int32_t stat_file(int32_t handle, uint8_t* out) {
    File* file = file_for(handle);
    uint64_t size = 0;
    if (!file || !file_size(file->stream, size)) return kMediaError;
    if (out) write_stat(out, false, size);
    return kOk;
}

int32_t stat_path(std::string_view path, uint8_t* out) {
    Resolved target;
    if (!resolve(path, target)) return kNotFound;
    std::error_code error;
    const stdfs::file_status status = stdfs::status(target.host, error);
    if (error || !stdfs::exists(status)) return kNotFound;
    const bool directory = stdfs::is_directory(status);
    uint64_t size = 0;
    if (!directory) size = stdfs::file_size(target.host, error);
    if (error) return kMediaError;
    if (out) write_stat(out, directory, size);
    return kOk;
}

int32_t open_dir(std::string_view path, be<int32_t>* handle) {
    Resolved target;
    if (!resolve(path, target)) return kNotFound;
    std::error_code error;
    if (!stdfs::exists(target.host, error)) return kNotFound;
    if (!stdfs::is_directory(target.host, error)) return kNotDir;
    Directory directory;
    for (stdfs::directory_iterator it(target.host, error), end; !error && it != end; it.increment(error)) {
        directory.entries.push_back(*it);
    }
    if (error) return kMediaError;

    std::lock_guard lock(g_mutex);
    const int32_t h = g_next_handle++;
    g_directories[h] = std::move(directory);
    if (handle) *handle = h;
    return kOk;
}

// FSDirEntry: FSStat (0x64 bytes) followed by the name (256 bytes).
int32_t read_dir(int32_t handle, uint8_t* out) {
    std::lock_guard lock(g_mutex);
    const auto it = g_directories.find(handle);
    if (it == g_directories.end()) return kMediaError;
    Directory& directory = it->second;
    if (directory.next >= directory.entries.size()) return kEnd;
    const stdfs::directory_entry& entry = directory.entries[directory.next++];
    std::error_code error;
    const bool is_directory = entry.is_directory(error);
    const uint64_t size = is_directory ? 0 : entry.file_size(error);
    if (out) {
        write_stat(out, is_directory, size);
        const std::u8string name = entry.path().filename().u8string();
        char* destination = reinterpret_cast<char*>(out + 0x64);
        std::memset(destination, 0, 256);
        std::memcpy(destination, name.data(), std::min<size_t>(name.size(), 255));
    }
    return kOk;
}

int32_t rewind_dir(int32_t handle) {
    std::lock_guard lock(g_mutex);
    const auto it = g_directories.find(handle);
    if (it == g_directories.end()) return kMediaError;
    it->second.next = 0;
    return kOk;
}

int32_t close_dir(int32_t handle) {
    std::lock_guard lock(g_mutex);
    return g_directories.erase(handle) ? kOk : kMediaError;
}

int32_t make_dir(std::string_view path) {
    Resolved target;
    if (!resolve(path, target)) return kNotFound;
    if (!target.writable) return kPermissionError;
    std::error_code error;
    stdfs::create_directories(target.host, error);
    return error ? kAccessError : kOk;
}

// A file or an empty folder, as FSRemove takes.
int32_t remove_path(std::string_view path) {
    Resolved target;
    if (!resolve(path, target)) return kNotFound;
    if (!target.writable) return kPermissionError;
    std::error_code error;
    const bool removed = stdfs::remove(target.host, error);
    if (error) return kAccessError;
    return removed ? kOk : kNotFound;
}

// ---------------------------------------------------------------- setup calls

int32_t FSInit() { return kOk; }
void FSShutdown() {}
int32_t FSAddClient(uint32_t, uint32_t) { return kOk; }
int32_t FSAddClientEx(uint32_t, uint32_t, uint32_t) { return kOk; }
int32_t FSDelClient(uint32_t, uint32_t) { return kOk; }
void FSInitCmdBlock(GuestAddress block) { std::memset(block.as<uint8_t>(), 0, 0xA80); }
int32_t FSSetCmdPriority(uint32_t, uint32_t) { return kOk; }
void FSSetStateChangeNotification(uint32_t, uint32_t) {}
void FSCancelAllCommands(uint32_t) {}

int32_t FSGetLastError(uint32_t client) {
    std::lock_guard lock(g_mutex);
    const auto it = g_last_status.find(client);
    return it == g_last_status.end() ? kOk : it->second;
}

// The number the system's error screen would show; any non-zero one will do.
int32_t FSGetLastErrorCodeForViewer(uint32_t client) {
    return FSGetLastError(client) < 0 ? 1500100 : 0;
}

// ---------------------------------------------------------------- synchronous

int32_t FSOpenFile(uint32_t client, uint32_t, uint32_t path, uint32_t mode, be<int32_t>* handle,
                   uint32_t mask) {
    return finish(client, open_file(guest_string(path), guest_string(mode), handle), mask, "open",
                  guest_string(path));
}

int32_t FSReadFile(uint32_t client, uint32_t, uint8_t* destination, uint32_t size, uint32_t count,
                   int32_t handle, uint32_t, uint32_t mask) {
    return finish(client, read_file(handle, destination, size, count, nullptr), mask, "read");
}

// The two WithPos calls have nine arguments; errorMask, the ninth, is on the
// guest stack.
int32_t read_at(uint32_t client, uint8_t* destination, uint32_t size, uint32_t count,
                uint32_t position, int32_t handle, uint32_t mask) {
    return finish(client, read_file(handle, destination, size, count, &position), mask, "read");
}

int32_t FSReadFileWithPos(PPCContext& ctx, uint32_t client, uint32_t, uint8_t* destination,
                          uint32_t size, uint32_t count, uint32_t position, int32_t handle,
                          uint32_t) {
    const uint32_t mask = *guest<be<uint32_t>>(ctx.r[1] + 8);
    return read_at(client, destination, size, count, position, handle, mask);
}

int32_t FSWriteFile(uint32_t client, uint32_t, const uint8_t* source, uint32_t size,
                    uint32_t count, int32_t handle, uint32_t, uint32_t mask) {
    return finish(client, write_file(handle, source, size, count, nullptr), mask, "write");
}

int32_t FSWriteFileWithPos(PPCContext& ctx, uint32_t client, uint32_t, const uint8_t* source,
                           uint32_t size, uint32_t count, uint32_t position, int32_t handle,
                           uint32_t) {
    const uint32_t mask = *guest<be<uint32_t>>(ctx.r[1] + 8);
    return finish(client, write_file(handle, source, size, count, &position), mask, "write");
}

int32_t FSSetPosFile(uint32_t client, uint32_t, int32_t handle, uint32_t position, uint32_t mask) {
    return finish(client, seek_file(handle, position), mask, "seek");
}

int32_t FSGetPosFile(uint32_t client, uint32_t, int32_t handle, be<uint32_t>* position,
                     uint32_t mask) {
    return finish(client, tell_file(handle, position), mask, "tell");
}

int32_t FSIsEof(uint32_t client, uint32_t, int32_t handle, uint32_t mask) {
    return finish(client, is_eof(handle), mask, "eof");
}

int32_t FSCloseFile(uint32_t client, uint32_t, int32_t handle, uint32_t mask) {
    return finish(client, close_file(handle), mask, "close");
}

int32_t FSGetStat(uint32_t client, uint32_t, uint32_t path, uint8_t* out, uint32_t mask) {
    return finish(client, stat_path(guest_string(path), out), mask, "stat", guest_string(path));
}

int32_t FSGetStatFile(uint32_t client, uint32_t, int32_t handle, uint8_t* out, uint32_t mask) {
    return finish(client, stat_file(handle, out), mask, "stat");
}

int32_t FSOpenDir(uint32_t client, uint32_t, uint32_t path, be<int32_t>* handle, uint32_t mask) {
    return finish(client, open_dir(guest_string(path), handle), mask, "opendir", guest_string(path));
}

int32_t FSReadDir(uint32_t client, uint32_t, int32_t handle, uint8_t* out, uint32_t mask) {
    return finish(client, read_dir(handle, out), mask, "readdir");
}

int32_t FSRewindDir(uint32_t client, uint32_t, int32_t handle, uint32_t mask) {
    return finish(client, rewind_dir(handle), mask, "rewinddir");
}

int32_t FSCloseDir(uint32_t client, uint32_t, int32_t handle, uint32_t mask) {
    return finish(client, close_dir(handle), mask, "closedir");
}

int32_t FSMakeDir(uint32_t client, uint32_t, uint32_t path, uint32_t mask) {
    return finish(client, make_dir(guest_string(path)), mask, "mkdir", guest_string(path));
}

int32_t FSRemove(uint32_t client, uint32_t, uint32_t path, uint32_t mask) {
    return finish(client, remove_path(guest_string(path)), mask, "remove", guest_string(path));
}

// ---------------------------------------------------------------- asynchronous
//
// FSAsyncData is { callback, parameter, message queue }. The work is done at
// once; completion calls callback(client, block, status, parameter). Queue
// delivery is not written yet and stops with a message if the game asks.

int32_t complete(PPCContext& ctx, uint32_t client, uint32_t block, uint32_t async, int32_t status) {
    const auto* data = guest<be<uint32_t>>(async);
    if (!data) fatal("FS: asynchronous call without FSAsyncData");
    const uint32_t callback = data[0], parameter = data[1], queue = data[2];
    if (callback != 0) {
        call_guest(ctx, callback, {client, block, static_cast<uint32_t>(status), parameter});
    } else if (queue != 0) {
        fatal("FS: the game wants an asynchronous result in a message queue (0x%08X), which "
              "the runtime does not deliver yet", queue);
    }
    return kOk;
}

int32_t FSOpenFileAsync(PPCContext& ctx, uint32_t client, uint32_t block, uint32_t path,
                        uint32_t mode, be<int32_t>* handle, uint32_t mask, uint32_t async) {
    const int32_t status = FSOpenFile(client, block, path, mode, handle, mask);
    return complete(ctx, client, block, async, status);
}

int32_t FSReadFileAsync(PPCContext& ctx, uint32_t client, uint32_t block, uint8_t* destination,
                        uint32_t size, uint32_t count, int32_t handle, uint32_t flag, uint32_t mask) {
    // The ninth argument (FSAsyncData) is passed on the guest stack.
    const uint32_t async = *guest<be<uint32_t>>(ctx.r[1] + 8);
    const int32_t status = FSReadFile(client, block, destination, size, count, handle, flag, mask);
    return complete(ctx, client, block, async, status);
}

int32_t FSReadFileWithPosAsync(PPCContext& ctx, uint32_t client, uint32_t block,
                               uint8_t* destination, uint32_t size, uint32_t count,
                               uint32_t position, int32_t handle, uint32_t) {
    // Arguments nine and ten (errorMask, FSAsyncData) are on the guest stack.
    const uint32_t mask = *guest<be<uint32_t>>(ctx.r[1] + 8);
    const uint32_t async = *guest<be<uint32_t>>(ctx.r[1] + 12);
    const int32_t status =
        read_at(client, destination, size, count, position, handle, mask);
    return complete(ctx, client, block, async, status);
}

int32_t FSWriteFileAsync(PPCContext& ctx, uint32_t client, uint32_t block, const uint8_t* source,
                         uint32_t size, uint32_t count, int32_t handle, uint32_t, uint32_t mask) {
    // The ninth argument (FSAsyncData) is passed on the guest stack.
    const uint32_t async = *guest<be<uint32_t>>(ctx.r[1] + 8);
    const int32_t status =
        finish(client, write_file(handle, source, size, count, nullptr), mask, "write");
    return complete(ctx, client, block, async, status);
}

int32_t FSWriteFileWithPosAsync(PPCContext& ctx, uint32_t client, uint32_t block,
                                const uint8_t* source, uint32_t size, uint32_t count,
                                uint32_t position, int32_t handle, uint32_t) {
    // Arguments nine and ten (errorMask, FSAsyncData) are on the guest stack.
    const uint32_t mask = *guest<be<uint32_t>>(ctx.r[1] + 8);
    const uint32_t async = *guest<be<uint32_t>>(ctx.r[1] + 12);
    const int32_t status =
        finish(client, write_file(handle, source, size, count, &position), mask, "write");
    return complete(ctx, client, block, async, status);
}

int32_t FSCloseFileAsync(PPCContext& ctx, uint32_t client, uint32_t block, int32_t handle,
                         uint32_t mask, uint32_t async) {
    return complete(ctx, client, block, async, FSCloseFile(client, block, handle, mask));
}

int32_t FSGetStatAsync(PPCContext& ctx, uint32_t client, uint32_t block, uint32_t path,
                       uint8_t* out, uint32_t mask, uint32_t async) {
    return complete(ctx, client, block, async, FSGetStat(client, block, path, out, mask));
}

int32_t FSGetStatFileAsync(PPCContext& ctx, uint32_t client, uint32_t block, int32_t handle,
                           uint8_t* out, uint32_t mask, uint32_t async) {
    return complete(ctx, client, block, async, FSGetStatFile(client, block, handle, out, mask));
}

// ---------------------------------------------------------------- nn_save
// The save library is FS with paths under the save folder. Account slot 0xFF
// is the common area; any other slot is the one local player.

std::string save_directory(uint8_t slot) {
    return std::string("/vol/save/") + (slot == 0xFF ? "common" : "80000001");
}

int32_t SAVEInit() { return kOk; }
void SAVEShutdown() {}

int32_t SAVEInitSaveDir(uint8_t slot) {
    make_dir(save_directory(slot));
    make_dir(save_directory(0xFF));
    return kOk;
}

int32_t SAVEOpenFile(uint32_t client, uint32_t, uint8_t slot, uint32_t path, uint32_t mode,
                     be<int32_t>* handle, uint32_t mask) {
    const std::string full = save_directory(slot) + "/" + std::string(guest_string(path));
    return finish(client, open_file(full, guest_string(mode), handle), mask, "save open", full);
}

int32_t SAVEGetStat(uint32_t client, uint32_t, uint8_t slot, uint32_t path, uint8_t* out,
                    uint32_t mask) {
    const std::string full = save_directory(slot) + "/" + std::string(guest_string(path));
    return finish(client, stat_path(full, out), mask, "save stat", full);
}

int32_t SAVERemove(uint32_t client, uint32_t, uint8_t slot, uint32_t path, uint32_t mask) {
    const std::string full = save_directory(slot) + "/" + std::string(guest_string(path));
    return finish(client, remove_path(full), mask, "save remove", full);
}

// The PC has room to spare; the game only needs to hear that there is enough.
int32_t SAVEGetFreeSpaceSize(uint32_t, uint32_t, uint8_t, be<uint64_t>* free_size, uint32_t) {
    if (free_size) *free_size = uint64_t{1} << 30;
    return kOk;
}

int32_t SAVEFlushQuota(uint32_t, uint32_t, uint8_t, uint32_t) { return kOk; }

} // namespace

void open_game_files(const std::filesystem::path& title_root, const std::filesystem::path& save_root) {
    std::lock_guard lock(g_mutex);
    g_title_root = title_root;
    g_save_root = save_root;
    std::error_code error;
    stdfs::create_directories(save_root, error);
    if (!stdfs::is_directory(title_root / "content", error)) {
        fatal("no content folder next to the game's code folder");
    }
}

CAFE_EXPORT(nn_save, SAVEInit, SAVEInit);
CAFE_EXPORT(nn_save, SAVEShutdown, SAVEShutdown);
CAFE_EXPORT(nn_save, SAVEInitSaveDir, SAVEInitSaveDir);
CAFE_EXPORT(nn_save, SAVEOpenFile, SAVEOpenFile);
CAFE_EXPORT(nn_save, SAVEFlushQuota, SAVEFlushQuota);
CAFE_EXPORT(nn_save, SAVEGetStat, SAVEGetStat);
CAFE_EXPORT(nn_save, SAVERemove, SAVERemove);
CAFE_EXPORT(nn_save, SAVEGetFreeSpaceSize, SAVEGetFreeSpaceSize);
CAFE_EXPORT(coreinit, FSInit, FSInit);
CAFE_EXPORT(coreinit, FSShutdown, FSShutdown);
CAFE_EXPORT(coreinit, FSAddClient, FSAddClient);
CAFE_EXPORT(coreinit, FSAddClientEx, FSAddClientEx);
CAFE_EXPORT(coreinit, FSDelClient, FSDelClient);
CAFE_EXPORT(coreinit, FSInitCmdBlock, FSInitCmdBlock);
CAFE_EXPORT(coreinit, FSSetCmdPriority, FSSetCmdPriority);
CAFE_EXPORT(coreinit, FSSetStateChangeNotification, FSSetStateChangeNotification);
CAFE_EXPORT(coreinit, FSCancelAllCommands, FSCancelAllCommands);
CAFE_EXPORT(coreinit, FSGetLastError, FSGetLastError);
CAFE_EXPORT(coreinit, FSOpenFile, FSOpenFile);
CAFE_EXPORT(coreinit, FSReadFile, FSReadFile);
CAFE_EXPORT(coreinit, FSReadFileWithPos, FSReadFileWithPos);
CAFE_EXPORT(coreinit, FSWriteFile, FSWriteFile);
CAFE_EXPORT(coreinit, FSWriteFileWithPos, FSWriteFileWithPos);
CAFE_EXPORT(coreinit, FSSetPosFile, FSSetPosFile);
CAFE_EXPORT(coreinit, FSGetPosFile, FSGetPosFile);
CAFE_EXPORT(coreinit, FSIsEof, FSIsEof);
CAFE_EXPORT(coreinit, FSCloseFile, FSCloseFile);
CAFE_EXPORT(coreinit, FSGetStat, FSGetStat);
CAFE_EXPORT(coreinit, FSGetStatFile, FSGetStatFile);
CAFE_EXPORT(coreinit, FSOpenDir, FSOpenDir);
CAFE_EXPORT(coreinit, FSReadDir, FSReadDir);
CAFE_EXPORT(coreinit, FSRewindDir, FSRewindDir);
CAFE_EXPORT(coreinit, FSCloseDir, FSCloseDir);
CAFE_EXPORT(coreinit, FSMakeDir, FSMakeDir);
CAFE_EXPORT(coreinit, FSRemove, FSRemove);
CAFE_EXPORT(coreinit, FSGetLastErrorCodeForViewer, FSGetLastErrorCodeForViewer);
CAFE_EXPORT(coreinit, FSOpenFileAsync, FSOpenFileAsync);
CAFE_EXPORT(coreinit, FSReadFileAsync, FSReadFileAsync);
CAFE_EXPORT(coreinit, FSReadFileWithPosAsync, FSReadFileWithPosAsync);
CAFE_EXPORT(coreinit, FSCloseFileAsync, FSCloseFileAsync);
CAFE_EXPORT(coreinit, FSWriteFileAsync, FSWriteFileAsync);
CAFE_EXPORT(coreinit, FSWriteFileWithPosAsync, FSWriteFileWithPosAsync);
CAFE_EXPORT(coreinit, FSGetStatAsync, FSGetStatAsync);
CAFE_EXPORT(coreinit, FSGetStatFileAsync, FSGetStatFileAsync);

} // namespace cafe::os
