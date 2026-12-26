// The test bed's sound and microphone.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <thread>

#include "platform_media.h"
#include "sound.h"
#include "starboard/common/log.h"

using Clock = std::chrono::steady_clock;
static FakeSound& g_sound = *new FakeSound;
static int g_queued;

bool PlatformAudioOpen() {
  g_sound.Open();
  return true;
}
void PlatformAudioClose() {
  g_sound.Close();
  g_queued = 0;
}
bool PlatformAudioPlay(const int16_t* samples) {
  if (g_queued >= kAudioPeriods) return false;
  g_sound.Queue(samples, kAudioPeriod);
  ++g_queued;
  return true;
}
int PlatformAudioWait() {
  if (g_sound.Empty()) return 0;
  std::this_thread::sleep_until(g_sound.Next());
  const int count = g_sound.Finished();
  g_queued -= count;
  return count;
}

// The microphone hears the file $COBALT_MICROPHONE, 48 kHz, one channel, 16
// bits without a header, from when it opens. Then it is quiet.
static FILE* g_heard;
static Clock::time_point g_heard_since;
static int64_t g_heard_frames;
bool PlatformMicrophoneAvailable() { return getenv("COBALT_MICROPHONE"); }
bool PlatformMicrophoneOpen() {
  g_heard = fopen(getenv("COBALT_MICROPHONE"), "rb");
  g_heard_since = Clock::now();
  g_heard_frames = 0;
  return g_heard;
}
void PlatformMicrophoneClose() {
  fclose(g_heard);
  g_heard = nullptr;
}
int PlatformMicrophoneRead(int16_t* samples, int most) {
  const int64_t due = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - g_heard_since).count() * kAudioRate / 1'000'000;
  const int count = static_cast<int>(std::min<int64_t>(most, due - g_heard_frames));
  const size_t read = fread(samples, 2, count, g_heard);
  memset(samples + read, 0, (count - read) * 2);
  g_heard_frames += count;
  return count;
}

void PlatformThreadUrgent() {}
void PlatformVideoPlaying(bool playing) { SB_LOG(INFO) << "Video playing: " << playing; }
bool PlatformVideoSupported(SbMediaVideoCodec codec, int width, int height, int fps) {
  static const char* const all = getenv("COBALT_4K");  // As the console, to see what YouTube picks.
  if (all && !strcmp(all, "only") && height && height < 2160) return false;
  if (all) return HardwareVideoSupported(codec, width, height, fps);
  // $COBALT_H264: only that, to check the form of the samples.
  return codec == (getenv("COBALT_H264") ? kSbMediaVideoCodecH264 : kSbMediaVideoCodecVp9) && width <= 854 && height <= 480;  // Software is slow.
}
