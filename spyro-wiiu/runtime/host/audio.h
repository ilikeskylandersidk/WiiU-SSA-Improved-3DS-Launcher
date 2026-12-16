#pragma once

// Adapted from Tekken-Tag-2-Recompiled (MIT, commit 842fd65, see runtime/LICENSE).

// Sound output: the TV mix as 48 kHz stereo, played through Windows' default
// playback device (WASAPI, part of Windows). The AX frame clock (os/ax.cpp)
// adjusts itself to how much output is queued, so the game produces sound
// exactly as fast as the device consumes it.
//
// SSAPORT_AUDIO=0 disables the device; SSAPORT_AUDIO_VOLUME=<0..100> sets the
// volume; SSAPORT_AUDIO_DUMP=<file.wav> also writes everything played to a
// WAV file (works without a device).

#include <cstdint>

namespace cafe::host {

constexpr uint32_t kAudioRate = 48000;
// Output kept queued ahead of the device (about 43 ms).
constexpr uint32_t kAudioQueueTarget = 2048;

// Opens the playback device. Call once, before the game starts.
void open_audio();

// True if output goes to a device (frames are then paced by it).
bool audio_device_active();

// Queues interleaved stereo frames, samples in [-1, 1]. Any thread.
void queue_audio(const float* frames, uint32_t count);

// Frames queued for the device and not yet consumed.
uint32_t queued_audio_frames();

} // namespace cafe::host
