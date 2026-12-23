// Sound and video that each platform provides.
#pragma once
#include <stdint.h>

#include "starboard/media.h"

constexpr int kAudioRate = 48000;    // Stereo, 16 bits.
constexpr int kAudioPeriod = 1024;   // Frames, 21 ms.
constexpr int kAudioPeriods = 3;     // That the device holds at most.

bool PlatformAudioOpen();
void PlatformAudioClose();
// Queues one period. The caller keeps to kAudioPeriods.
bool PlatformAudioPlay(const int16_t* samples);
// Waits until the device finished a period, at most 100 ms. Returns how many.
int PlatformAudioWait();
// The microphone: kAudioRate, one channel, 16 bits.
bool PlatformMicrophoneAvailable();
bool PlatformMicrophoneOpen();
void PlatformMicrophoneClose();
// What there is by now, or a negative number if it does not work any more.
int PlatformMicrophoneRead(int16_t* samples, int most);
// For threads with little work that must not wait for JavaScript.
void PlatformThreadUrgent();
// Keeps the console awake during a video.
void PlatformVideoPlaying(bool playing);
// Whether the decoder takes this codec, 8 bits, at this size and speed. Zero is
// "not said".
bool PlatformVideoSupported(SbMediaVideoCodec codec, int width, int height, int fps);
// Videos above 1080p do not play after all: YouTube should not pick them.
void VideoLargeFailed();
// The same for the console's hardware.
bool HardwareVideoSupported(SbMediaVideoCodec codec, int width, int height, int fps);
