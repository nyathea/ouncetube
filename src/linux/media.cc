// The test bed's sound: a device that plays in real time, into the WAV file
// $COBALT_SOUND.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <deque>
#include <thread>

#include "platform_media.h"
#include "starboard/common/log.h"

namespace {
using Clock = std::chrono::steady_clock;
constexpr auto kPeriod = std::chrono::nanoseconds(1'000'000'000LL * kAudioPeriod / kAudioRate);
std::deque<Clock::time_point>& g_ends = *new std::deque<Clock::time_point>;  // Of the queued periods.
Clock::time_point g_last;
FILE* g_file;
uint32_t g_bytes;

void WriteHeader() {
  const uint32_t rate = kAudioRate, second = rate * 4, riff = g_bytes + 36, format = 16;
  const uint16_t kind[] = {1, 2}, sizes[] = {4, 16};
  fseek(g_file, 0, SEEK_SET);
  fwrite("RIFF", 1, 4, g_file); fwrite(&riff, 4, 1, g_file); fwrite("WAVEfmt ", 1, 8, g_file);
  fwrite(&format, 4, 1, g_file); fwrite(kind, 2, 2, g_file); fwrite(&rate, 4, 1, g_file);
  fwrite(&second, 4, 1, g_file); fwrite(sizes, 2, 2, g_file); fwrite("data", 1, 4, g_file);
  fwrite(&g_bytes, 4, 1, g_file);
  fseek(g_file, 0, SEEK_END);
  fflush(g_file);
}
}  // namespace

bool PlatformAudioOpen() {
  if (const char* path = getenv("COBALT_SOUND")) g_file = fopen(path, "wb");
  if (g_file) WriteHeader();
  return true;
}
void PlatformAudioClose() {
  if (g_file) WriteHeader(), fclose(g_file);
  g_file = nullptr;
  g_ends.clear();
}
bool PlatformAudioPlay(const int16_t* samples) {
  if (g_ends.size() >= static_cast<size_t>(kAudioPeriods)) return false;
  g_last = std::max(g_last, Clock::now()) + kPeriod;
  g_ends.push_back(g_last);
  if (g_file) {
    fwrite(samples, 4, kAudioPeriod, g_file);
    g_bytes += kAudioPeriod * 4;
    if (g_bytes % (kAudioPeriod * 4 * 16) == 0) WriteHeader();
  }
  return true;
}
int PlatformAudioWait() {
  if (g_ends.empty()) return 0;
  std::this_thread::sleep_until(g_ends.front());
  int count = 0;
  for (const auto now = Clock::now(); !g_ends.empty() && g_ends.front() <= now; ++count) g_ends.pop_front();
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
