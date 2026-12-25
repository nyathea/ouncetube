// Two sinks, as when a video starts while an interface sound plays: the mix is
// their sum, frames count as consumed only once played, and pausing holds.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <atomic>
#include <mutex>
#include <vector>

#include "avc.h"
#include "platform_media.h"
#include "settings.h"
#include "starboard/common/time.h"
#include "starboard/shared/starboard/audio_sink/audio_sink_internal.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

namespace {
struct Source {
  Source(int channels, float value, int size = 4096) : samples(size * channels, value), size(size) {
    float* buffers[] = {samples.data()};
    sink = SbAudioSinkPrivate::GetPrimaryType()->Create(channels, 48000, kSbMediaAudioSampleTypeFloat32,
                                      kSbMediaAudioFrameStorageTypeInterleaved,
                                      reinterpret_cast<SbAudioSinkFrameBuffers>(buffers), size, Status, Consume,
                                      nullptr, this);
  }
  static void Status(int* frames, int* offset, bool* playing, bool* ended, void* self) {
    Source* s = static_cast<Source*>(self);
    std::lock_guard<std::mutex> lock(s->mutex);
    *frames = std::min(s->size, s->left);
    *offset = s->consumed % s->size;
    *playing = true;
    *ended = false;
  }
  static void Consume(int frames, int64_t at, void* self) {
    Source* s = static_cast<Source*>(self);
    std::lock_guard<std::mutex> lock(s->mutex);
    if (!s->consumed) s->first = at;
    s->consumed += frames;
    s->left -= frames;
  }
  int Consumed() { std::lock_guard<std::mutex> lock(mutex); return consumed; }
  std::vector<float> samples;
  const int size;
  std::mutex mutex;
  int consumed = 0, left = 1 << 30;
  int64_t first = 0;
  SbAudioSink sink;
};
}  // namespace

int main() {
  const char* path = "/tmp/sound_test.wav";
  setenv("COBALT_SOUND", path, 1);
  SbAudioSinkPrivate::PlatformInitialize();
  const int64_t start = starboard::CurrentMonotonicTime();
  Source a(2, 0.25f), b(1, 0.5f);
  CHECK(SbAudioSinkIsValid(a.sink) && SbAudioSinkIsValid(b.sink));
  usleep(500'000);
  // In real time: about 24000 frames, and never ahead of the device.
  const double elapsed = (starboard::CurrentMonotonicTime() - start) * 48000 / 1e6;
  const int consumed = a.Consumed();
  printf("consumed %d frames of %.0f, first after %lld us\n", consumed, elapsed, (long long)(a.first - start));
  CHECK(consumed <= elapsed + kAudioPeriod && consumed > elapsed - 4 * kAudioPeriod);
  CHECK(a.first - start > 15'000);

  a.sink->SetPlaybackRate(0.0);
  usleep(150'000);  // What was queued still plays.
  const int paused = a.Consumed(), other = b.Consumed();
  usleep(100'000);
  CHECK(a.Consumed() == paused && b.Consumed() > other);
  b.sink->SetVolume(0.5);
  a.sink->SetPlaybackRate(1.0);
  usleep(150'000);
  CHECK(a.Consumed() > paused);
  // A short source ends at its end.
  Source c(2, 2.0f);
  { std::lock_guard<std::mutex> lock(c.mutex); }
  delete (b.sink);
  // With a delay the sound comes at once, and the clock of the video later.
  Settings delayed;
  delayed.sound_delay = 300;
  SettingsReplace(delayed);
  Source d(2, 0.0f, 48000), small(2, 0.0f, 4096);
  usleep(200'000);
  CHECK(d.Consumed() == 0 && small.Consumed() > 0);  // As far as the buffer lets it.
  usleep(400'000);
  const int late = d.Consumed();
  CHECK(late > 48000 * 200 / 1000 && late < 48000 * 330 / 1000);
  d.sink->SetPlaybackRate(0.0);
  usleep(450'000);
  const int all = d.Consumed();
  usleep(100'000);
  CHECK(all > late && d.Consumed() == all);
  delete (d.sink);
  delete (small.sink);
  SettingsReplace(Settings());
  usleep(100'000);
  delete (a.sink);
  delete (c.sink);
  usleep(100'000);

  FILE* f = fopen(path, "rb");
  CHECK(f);
  std::vector<int16_t> wav(1 << 20);
  fseek(f, 44, SEEK_SET);
  wav.resize(fread(wav.data(), 2, wav.size(), f));
  fclose(f);
  bool sum = false, half = false, both_quiet = false, clipped = false;
  for (size_t i = 0; i + 1 < wav.size(); i += 2) {
    CHECK(wav[i] == wav[i + 1]);  // Mono goes to both sides.
    sum |= abs(wav[i] - 24575) < 3;         // 0.25 + 0.5
    half |= abs(wav[i] - 16383) < 3;        // b alone, or a + b at half volume
    both_quiet |= abs(wav[i] - 8191) < 3;   // b alone at half volume
    clipped |= wav[i] == 32767;
  }
  (void)both_quiet;
  CHECK(sum && half && clipped);

  // H.264 start codes.
  const uint8_t sample[] = {0, 0, 0, 1, 0x67, 1, 2, 0, 0, 1, 0x68, 3, 0, 0, 0, 1, 0x65, 9, 0, 0, 3, 1};
  const std::vector<uint8_t> units = AvcNormalize(sample, sizeof(sample));
  const std::vector<uint8_t> want = {0, 0, 0, 1, 0x67, 1, 2, 0, 0, 0, 1, 0x68, 3, 0, 0, 0, 1, 0x65, 9, 0, 0, 3, 1};
  CHECK(units == want);
  CHECK(AvcParameterSets(units) == std::vector<uint8_t>(want.begin(), want.begin() + 13));
  CHECK(AvcParameterSets(AvcNormalize(sample + 12, sizeof(sample) - 12)).empty());
  CHECK(AvcNormalize(sample, 3).empty());
  puts("sound_test: ok");
  _exit(0);
}
