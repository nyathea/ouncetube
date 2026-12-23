// The clock that the video follows, with 44.1 kHz AAC through the whole sound
// path in real time. It has to advance as fast as the sound plays, also after
// a seek. (Counting 48 kHz frames as 44.1 kHz ones made it 8.8% fast.)
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <memory>
#include <vector>

#include "application.h"
#include "starboard/common/time.h"
#include "starboard/shared/starboard/player/filter/player_components.h"
#include "starboard/shared/starboard/player/job_queue.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); fflush(stdout); _exit(1); } } while (0)

using starboard::shared::starboard::media::AudioStreamInfo;
using starboard::shared::starboard::player::InputBuffer;
using starboard::shared::starboard::player::InputBuffers;
using starboard::shared::starboard::player::filter::PlayerComponents;
using starboard::shared::starboard::player::JobQueue;

namespace {
std::vector<std::vector<uint8_t>> Samples(const char* path) {
  FILE* f = fopen(path, "rb");
  CHECK(f);
  std::vector<uint8_t> all(1 << 20);
  all.resize(fread(all.data(), 1, all.size(), f));
  fclose(f);
  std::vector<std::vector<uint8_t>> out;
  for (size_t at = 0; at + 7 < all.size();) {
    const size_t size = (all[at + 3] & 3) << 11 | all[at + 4] << 3 | all[at + 5] >> 5;
    CHECK(all[at] == 0xFF && size > 7 && at + size <= all.size());
    out.emplace_back(all.begin() + at, all.begin() + at + size);
    at += size;
  }
  return out;
}
starboard::scoped_refptr<InputBuffer> Input(const std::vector<uint8_t>& data, int64_t time) {
  SbPlayerSampleInfo info = {};
  info.type = kSbMediaTypeAudio;
  info.buffer = data.data();
  info.buffer_size = data.size();
  info.timestamp = time;
  info.audio_sample_info.stream_info.codec = kSbMediaAudioCodecAac;
  info.audio_sample_info.stream_info.mime = "";
  info.audio_sample_info.stream_info.number_of_channels = 2;
  info.audio_sample_info.stream_info.samples_per_second = 44100;
  info.audio_sample_info.stream_info.bits_per_sample = 16;
  return new InputBuffer([](SbPlayer, void*, const void*) {}, nullptr, nullptr, info);
}

void RunTest() {
  JobQueue queue;
  AudioStreamInfo stream;
  stream.codec = kSbMediaAudioCodecAac;
  stream.number_of_channels = 2;
  stream.samples_per_second = 44100;
  stream.bits_per_sample = 16;
  std::string error;
  auto components = PlayerComponents::Factory::Create()->CreateComponents(
      PlayerComponents::Factory::CreationParameters(stream), &error);
  CHECK(components);
  auto* audio = components->GetAudioRenderer();
  auto* clock = components->GetMediaTimeProvider();
  bool prerolled = false, ended = false;
  audio->Initialize([](SbPlayerError, const std::string& message) { printf("error: %s\n", message.c_str()); CHECK(false); },
                    [&] { prerolled = true; }, [&] { ended = true; });
  const auto samples = Samples("tests/data/sine.aac");
  constexpr int64_t kSample = 1024 * 1000000LL / 44100;
  for (int64_t start : {0, 100000000}) {
    prerolled = ended = false;
    clock->SetPlaybackRate(1.0);
    clock->Seek(start);
    clock->Play();
    size_t written = 0;
    const size_t total = samples.size() * 3;  // About 3.2 s.
    int64_t first_real = 0, first_media = 0, last_real = 0, last_media = 0, media = 0;
    const int64_t limit = starboard::CurrentMonotonicTime() + 10000000;
    while (!ended) {
      queue.RunUntilIdle();
      if (written < total && audio->CanAcceptMoreData()) {
        audio->WriteSamples({Input(samples[written % samples.size()], start + written * kSample)});
        if (++written == total) audio->WriteEndOfStream();
      }
      bool playing, eos, underflow;
      double rate;
      media = clock->GetCurrentMediaTime(&playing, &eos, &underflow, &rate) - start;
      const int64_t now = starboard::CurrentMonotonicTime();
      CHECK(now < limit);
      if (!first_real && media > 500000) { first_real = now; first_media = media; }
      if (media < 2700000) { last_real = now; last_media = media; }
      usleep(1000);
    }
    CHECK(prerolled && first_real);
    const double speed = double(last_media - first_media) / (last_real - first_real);
    printf("from %lld s: speed %.4f, length %.3f s\n", (long long)start / 1000000, speed, media / 1e6);
    CHECK(fabs(speed - 1) < 0.01);
    CHECK(fabs(media - double(total * kSample)) < 60000);
  }
}
}  // namespace

int main(int argc, char** argv) {
  CobaltApplication application([](const SbEvent* event) {
    if (event->type != kSbEventTypeStart) return;
    RunTest();
    puts("clock_test: ok");
    fflush(stdout);
    _exit(0);
  });
  return application.Run(argc, argv);
}
