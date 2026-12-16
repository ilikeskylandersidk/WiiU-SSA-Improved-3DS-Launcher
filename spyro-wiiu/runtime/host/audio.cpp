// Sound output through WASAPI in shared mode. queue_audio() appends to a
// queue; a render thread moves it to the device whenever Windows asks for
// more. The queue only starts playing once it holds kAudioQueueTarget frames,
// and fills up to that again after running dry.
//
// The device is Windows' default one. If it stops working (speakers switched
// off, headphones unplugged) the render thread opens the default device of that
// moment, trying again every second until there is one. Changing the default
// while the old device still works is not followed.

#include "host/audio.h"

#include "cafe/runtime.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <audioclient.h>
#include <mmdeviceapi.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

namespace cafe::host {
namespace {

constexpr uint32_t kCapacity = kAudioRate / 4; // frames: 250 ms

std::mutex g_mutex;
float g_ring[2 * kCapacity];
uint32_t g_read = 0, g_queued = 0; // in frames
bool g_playing = false;
float g_volume = 1.0f;
std::atomic<bool> g_active{false};

IAudioClient* g_client = nullptr;
IAudioRenderClient* g_render = nullptr;
HANDLE g_event = nullptr;
UINT32 g_device_frames = 0;

// SSAPORT_AUDIO_DUMP: 16-bit stereo WAV; the header's sizes are rewritten
// every second so a run that is killed still leaves a valid file.
FILE* g_dump = nullptr;
uint32_t g_dump_frames = 0;

void write_wav_header() {
    struct Header {
        char riff[4];
        uint32_t size;
        char wave[8];
        uint32_t format_size;
        uint16_t format, channels;
        uint32_t rate, bytes_per_second;
        uint16_t block, bits;
        char data[4];
        uint32_t data_size;
    };
    static_assert(sizeof(Header) == 44);
    const uint32_t data = g_dump_frames * 4;
    const Header header{{'R', 'I', 'F', 'F'}, 36 + data, {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '},
                        16, 1, 2, kAudioRate, kAudioRate * 4, 4, 16, {'d', 'a', 't', 'a'}, data};
    std::fseek(g_dump, 0, SEEK_SET);
    std::fwrite(&header, sizeof header, 1, g_dump);
    std::fseek(g_dump, 0, SEEK_END);
}

void dump(const float* frames, uint32_t count) {
    for (uint32_t i = 0; i < count; ++i) {
        int16_t sample[2];
        for (int c = 0; c < 2; ++c) {
            sample[c] = static_cast<int16_t>(std::clamp(frames[2 * i + c] * 32768.0f, -32768.0f, 32767.0f));
        }
        std::fwrite(sample, sizeof sample, 1, g_dump);
        if (++g_dump_frames % kAudioRate == 0) {
            write_wav_header();
            std::fflush(g_dump);
        }
    }
}

// Feeds the device until it fails; returns the error.
HRESULT play() {
    for (;;) {
        WaitForSingleObject(g_event, 200);
        UINT32 padding = 0;
        HRESULT result = g_client->GetCurrentPadding(&padding);
        if (FAILED(result)) return result;
        const UINT32 wanted = g_device_frames - padding;
        if (wanted == 0) continue;
        BYTE* buffer = nullptr;
        result = g_render->GetBuffer(wanted, &buffer);
        if (FAILED(result)) return result;
        auto* out = reinterpret_cast<float*>(buffer);
        std::memset(out, 0, wanted * 2 * sizeof(float));
        {
            std::lock_guard lock(g_mutex);
            if (g_queued >= kAudioQueueTarget) g_playing = true;
            if (g_playing) {
                const uint32_t n = std::min<uint32_t>(wanted, g_queued);
                for (uint32_t i = 0; i < n; ++i) {
                    out[2 * i] = g_ring[2 * g_read] * g_volume;
                    out[2 * i + 1] = g_ring[2 * g_read + 1] * g_volume;
                    g_read = (g_read + 1) % kCapacity;
                }
                g_queued -= n;
                if (n < wanted) g_playing = false;
            }
        }
        result = g_render->ReleaseBuffer(wanted, 0);
        if (FAILED(result)) return result;
    }
}

void close_device() {
    if (g_render) g_render->Release();
    if (g_client) g_client->Release();
    if (g_event) CloseHandle(g_event);
    g_render = nullptr;
    g_client = nullptr;
    g_event = nullptr;
}

bool open_device() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&enumerator)))) {
        return false;
    }
    const bool found = SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device));
    enumerator->Release();
    if (!found) return false;
    const HRESULT activated = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                               reinterpret_cast<void**>(&g_client));
    device->Release();
    if (FAILED(activated)) return false;

    WAVEFORMATEX format{};
    format.wFormatTag = 3; // IEEE float
    format.nChannels = 2;
    format.nSamplesPerSec = kAudioRate;
    format.wBitsPerSample = 32;
    format.nBlockAlign = 8;
    format.nAvgBytesPerSec = kAudioRate * 8;
    // Windows converts to whatever the device itself uses.
    const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    constexpr REFERENCE_TIME kBuffer = 200000; // 20 ms in 100 ns units
    if (FAILED(g_client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, kBuffer, 0, &format, nullptr))) {
        return false;
    }
    g_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    return g_event && SUCCEEDED(g_client->SetEventHandle(g_event)) &&
           SUCCEEDED(g_client->GetBufferSize(&g_device_frames)) &&
           SUCCEEDED(g_client->GetService(IID_PPV_ARGS(&g_render))) && SUCCEEDED(g_client->Start());
}

DWORD WINAPI render_main(void*) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    for (;;) {
        if (g_active) {
            const HRESULT error = play();
            log("audio: the playback device stopped working (error %08lX); looking for another",
                static_cast<unsigned long>(error));
            g_active = false;
        }
        close_device();
        Sleep(1000);
        if (!open_device()) continue;
        {
            std::lock_guard lock(g_mutex); // what was queued is out of date
            g_read = g_queued = 0;
            g_playing = false;
        }
        g_active = true;
        log("audio: playing again");
    }
}

} // namespace

void open_audio() {
    if (const char* path = std::getenv("SSAPORT_AUDIO_DUMP")) {
        g_dump = std::fopen(path, "wb");
        if (g_dump) write_wav_header();
        else log("audio: cannot write %s", path);
    }
    if (const char* volume = std::getenv("SSAPORT_AUDIO_VOLUME")) {
        g_volume = std::clamp(static_cast<float>(std::atof(volume)) / 100.0f, 0.0f, 1.0f);
    }
    if (const char* setting = std::getenv("SSAPORT_AUDIO"); setting && std::strcmp(setting, "0") == 0) return;
    g_active = open_device();
    if (!g_active) log("audio: no playback device could be opened; no sound until there is one");
    const HANDLE thread = CreateThread(nullptr, 0, render_main, nullptr, 0, nullptr);
    if (thread) CloseHandle(thread);
    else g_active = false;
}

bool audio_device_active() { return g_active; }

void queue_audio(const float* frames, uint32_t count) {
    if (g_dump) dump(frames, count);
    if (!g_active) return;
    std::lock_guard lock(g_mutex);
    // A stalled device: drop the backlog rather than let it grow.
    if (g_queued + count > kCapacity) g_read = g_queued = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t write = (g_read + g_queued) % kCapacity;
        g_ring[2 * write] = frames[2 * i];
        g_ring[2 * write + 1] = frames[2 * i + 1];
        ++g_queued;
    }
}

uint32_t queued_audio_frames() {
    std::lock_guard lock(g_mutex);
    return g_queued;
}

} // namespace cafe::host
