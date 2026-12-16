// Sound output on Linux (SDL3): host/audio.cpp with SDL's device in place of
// Windows'. The queue only starts playing once it holds kAudioQueueTarget
// frames, and fills up to that again after running dry.

#include "host/audio.h"

#include "cafe/runtime.h"

#include <SDL3/SDL.h>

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

// SDL asks for `wanted` bytes; silence while the queue fills up.
void SDLCALL feed(void*, SDL_AudioStream* stream, int wanted, int) {
    static float out[2 * 1024];
    while (wanted > 0) {
        const uint32_t frames = std::min<uint32_t>(uint32_t(wanted + 7) / 8, 1024);
        std::memset(out, 0, frames * 2 * sizeof(float));
        {
            std::lock_guard lock(g_mutex);
            if (g_queued >= kAudioQueueTarget) g_playing = true;
            if (g_playing) {
                const uint32_t n = std::min(frames, g_queued);
                for (uint32_t i = 0; i < n; ++i) {
                    out[2 * i] = g_ring[2 * g_read] * g_volume;
                    out[2 * i + 1] = g_ring[2 * g_read + 1] * g_volume;
                    g_read = (g_read + 1) % kCapacity;
                }
                g_queued -= n;
                if (n < frames) g_playing = false;
            }
        }
        SDL_PutAudioStreamData(stream, out, int(frames * 8));
        wanted -= int(frames * 8);
    }
}

// The default device; SDL follows it when it changes.
bool open_device() {
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "512");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "Game");
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return false;
    const SDL_AudioSpec format{SDL_AUDIO_F32, 2, int(kAudioRate)};
    SDL_AudioStream* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format, feed, nullptr);
    return stream && SDL_ResumeAudioStreamDevice(stream);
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
    if (!g_active) log("audio: no playback device could be opened: %s", SDL_GetError());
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
