// Guest memory: one 4 GiB reservation that mirrors the Wii U address space.
// Windows version of Tekken-Tag-2-Recompiled's memory.cpp (MIT, see LICENSE).

#include "cafe/runtime.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <atomic>

namespace cafe {
namespace {

constexpr uint64_t kGuestSpace = uint64_t{1} << 32;
constexpr uint64_t kGuard = 0x10000; // accesses may straddle the 4 GiB top

uint8_t* g_base = nullptr;

// One bit per committed guest page. The renderer asks about addresses many
// times a frame, far too often to ask Windows (VirtualQuery) each time.
constexpr uint32_t kPageShift = 12;
std::atomic<uint64_t> g_committed[(kGuestSpace >> kPageShift) / 64];

} // namespace

uint8_t* guest_base() { return g_base; }

void reserve_guest_memory() {
    g_base = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, kGuestSpace + kGuard, MEM_RESERVE, PAGE_NOACCESS));
    if (!g_base) {
        fatal("cannot reserve 4 GiB of address space (error %lu)", GetLastError());
    }
}

void commit_guest_memory(uint32_t address, uint32_t size) {
    if (size == 0) {
        return;
    }
    if (!VirtualAlloc(g_base + address, size, MEM_COMMIT, PAGE_READWRITE)) {
        fatal("cannot commit guest memory 0x%08X+0x%X (error %lu)", address, size, GetLastError());
    }
    for (uint64_t page = address >> kPageShift; page <= (uint64_t{address} + size - 1) >> kPageShift; ++page) {
        g_committed[page / 64].fetch_or(uint64_t{1} << (page % 64), std::memory_order_release);
    }
}

bool guest_memory_committed(uint32_t address, uint32_t size) {
    const uint64_t end = uint64_t{address} + (size ? size : 1);
    if (end > kGuestSpace) return false;
    for (uint64_t page = address >> kPageShift; page <= (end - 1) >> kPageShift; ++page) {
        if (!(g_committed[page / 64].load(std::memory_order_acquire) >> (page % 64) & 1)) return false;
    }
    return true;
}

} // namespace cafe
