// The USB library (nsyshid) with one device plugged in: the virtual Portal of
// Power (portal/portal.cpp). Transfers finish a little later on their own
// guest thread, which calls the game back as the console does.

#include "kernel.h"

#include "cafe/export.h"
#include "cafe/runtime.h"
#include "cafe/sysmem.h"
#include "portal/portal.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <map>
#include <mutex>

namespace cafe::os {
namespace {

using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

constexpr uint32_t kHandle = 1;
// The portal sends a report about this often when it has nothing to answer.
constexpr milliseconds kStatusInterval{20};
constexpr milliseconds kReplyDelay{2};

struct Transfer {
    uint32_t callback, parameter, buffer, size;
    bool read;
};

std::mutex g_mutex;
std::condition_variable g_wake;
std::multimap<Clock::time_point, Transfer> g_pending;
Thread* g_thread = nullptr;

DWORD WINAPI hid_main(void*) {
    bind_current_thread(g_thread);
    std::unique_lock lock(g_mutex);
    for (;;) {
        if (g_pending.empty()) {
            g_wake.wait(lock);
            continue;
        }
        const Clock::time_point due = g_pending.begin()->first;
        if (due > Clock::now()) {
            g_wake.wait_until(lock, due);
            continue;
        }
        const Transfer transfer = g_pending.begin()->second;
        g_pending.erase(g_pending.begin());
        lock.unlock();
        uint32_t size = transfer.size;
        if (transfer.read) {
            uint8_t report[portal::kReportSize];
            portal::next_report(report);
            size = std::min<uint32_t>(size, portal::kReportSize);
            std::memcpy(guest<uint8_t>(transfer.buffer), report, size);
        }
        // callback(handle, error, buffer, bytes, context)
        call_guest(g_thread->ctx, transfer.callback,
                   {kHandle, 0, transfer.buffer, size, transfer.parameter});
        lock.lock();
    }
}

void queue(const Transfer& transfer, milliseconds delay) {
    std::lock_guard lock(g_mutex);
    if (g_thread == nullptr) {
        g_thread = create_internal_thread("cafe usb", 1);
        const HANDLE host = CreateThread(nullptr, 64u << 20, hid_main, nullptr,
                                         STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
        if (!host) fatal("cannot create the USB thread (error %lu)", GetLastError());
        CloseHandle(host);
    }
    g_pending.emplace(Clock::now() + delay, transfer);
    g_wake.notify_one();
}

// attach_callback(client, device, attached): the portal is already plugged in
// when the game starts listening.
int32_t HIDAddClient(PPCContext& ctx, uint32_t client, uint32_t callback) {
    static uint32_t device = 0;
    if (!device) device = system_alloc(0x14);
    std::memset(guest<uint8_t>(device), 0, 0x14);
    *guest<be<uint32_t>>(device) = kHandle;
    // The vendor and product IDs stay little-endian, as USB sends them: the
    // game swaps them itself before comparing with 1430:0150.
    uint8_t* bytes = guest<uint8_t>(device);
    bytes[8] = 0x30;
    bytes[9] = 0x14;
    bytes[10] = 0x50;
    bytes[11] = 0x01;
    *guest<be<uint16_t>>(device + 0x10) = uint16_t(portal::kReportSize);
    *guest<be<uint16_t>>(device + 0x12) = uint16_t(portal::kReportSize);
    log("portal: the game is listening for USB devices; plugging in the virtual portal");
    call_guest(ctx, callback, {client, device, 1});
    return 0;
}
int32_t HIDDelClient(uint32_t) { return 0; }

// Without a callback a transfer is finished when the call returns.
int32_t HIDSetIdle(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t callback, uint32_t parameter) {
    if (callback) queue({callback, parameter, 0, 0, false}, kReplyDelay);
    return 0;
}
int32_t HIDSetProtocol(uint32_t, uint32_t, uint32_t, uint32_t callback, uint32_t parameter) {
    if (callback) queue({callback, parameter, 0, 0, false}, kReplyDelay);
    return 0;
}
int32_t HIDSetReport(uint32_t, uint32_t, uint32_t, uint32_t buffer, uint32_t size,
                     uint32_t callback, uint32_t parameter) {
    if (buffer) portal::command(guest<uint8_t>(buffer), size);
    if (!callback) return int32_t(size);
    queue({callback, parameter, buffer, size, false}, kReplyDelay);
    return 0;
}
int32_t HIDWrite(uint32_t, uint32_t buffer, uint32_t size, uint32_t callback, uint32_t parameter) {
    return HIDSetReport(0, 0, 0, buffer, size, callback, parameter);
}
int32_t HIDRead(uint32_t, uint32_t buffer, uint32_t size, uint32_t callback, uint32_t parameter) {
    if (!callback) fatal("HIDRead without a callback is not written yet");
    queue({callback, parameter, buffer, size, true},
          portal::has_reply() ? kReplyDelay : kStatusInterval);
    return 0;
}

} // namespace

CAFE_EXPORT(nsyshid, HIDAddClient, HIDAddClient);
CAFE_EXPORT(nsyshid, HIDDelClient, HIDDelClient);
CAFE_EXPORT(nsyshid, HIDSetIdle, HIDSetIdle);
CAFE_EXPORT(nsyshid, HIDSetProtocol, HIDSetProtocol);
CAFE_EXPORT(nsyshid, HIDSetReport, HIDSetReport);
CAFE_EXPORT(nsyshid, HIDWrite, HIDWrite);
CAFE_EXPORT(nsyshid, HIDRead, HIDRead);

} // namespace cafe::os
