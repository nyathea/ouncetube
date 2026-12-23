// A 440 Hz tone of one second, left twice as loud as right, from macOS's
// encoder (tests/data): plain AAC and HE-AAC, with a seek and damaged samples.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <vector>

#include "aac_decoder.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); exit(1); } } while (0)

using starboard::shared::starboard::media::AudioStreamInfo;
using starboard::shared::starboard::player::InputBuffer;
using starboard::shared::starboard::player::InputBuffers;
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
}  // namespace

int main() {
  JobQueue queue;
  for (const char* path : {"tests/data/sine.aac", "tests/data/sine-he.aac"}) {
    const auto samples = Samples(path);
    AudioStreamInfo stream;
    stream.codec = kSbMediaAudioCodecAac;
    stream.number_of_channels = 2;
    stream.samples_per_second = 44100;
    AacDecoder decoder(stream);
    CHECK(decoder.is_valid());
    int outputs = 0, consumed = 0, errors = 0, rate = 0;
    decoder.Initialize([&] { ++outputs; }, [&](SbPlayerError, const std::string&) { ++errors; });
    std::vector<float> sound;
    bool eos = false;
    const auto play = [&] {
      sound.clear();
      eos = false;
      outputs = consumed = 0;
      for (size_t i = 0; i < samples.size(); ++i) {
        decoder.Decode({Input(samples[i], i * 23220)}, [&] { ++consumed; });
        queue.RunUntilIdle();
      }
      decoder.WriteEndOfStream();
      queue.RunUntilIdle();
      for (; outputs; --outputs) {
        const auto audio = decoder.Read(&rate);
        CHECK(audio && !eos);
        if (audio->is_end_of_stream()) { eos = true; continue; }
        CHECK(audio->channels() == 2);
        sound.insert(sound.end(), audio->data_as_float32(), audio->data_as_float32() + audio->frames() * 2);
      }
      CHECK(eos && !errors && consumed == static_cast<int>(samples.size()));
    };
    for (int pass = 0; pass < 2; ++pass) {
      play();
      // The middle: pitch and loudness.
      const size_t frames = sound.size() / 2, from = frames / 4, to = frames * 3 / 4;
      int crossings = 0;
      float left = 0, right = 0;
      for (size_t i = from; i < to; ++i) {
        crossings += (sound[2 * i] >= 0) != (sound[2 * i - 2] >= 0);
        left = std::max(left, fabsf(sound[2 * i]));
        right = std::max(right, fabsf(sound[2 * i + 1]));
      }
      const double pitch = crossings / 2.0 * rate / (to - from);
      printf("%s: %zu frames, %d Hz, %.1f Hz tone, %.3f/%.3f\n", path, frames, rate, pitch, left, right);
      CHECK(rate == 44100 && frames >= 44100 && frames < 52000 && fabs(pitch - 440) < 5);
      CHECK(fabsf(left - 0.488f) < 0.05f && fabsf(right - 0.244f) < 0.03f);
      decoder.Reset();  // As in a seek.
    }
    // One damaged sample is silence, many are an error.
    std::vector<uint8_t> bad(200, 0x55);
    decoder.Decode({Input(samples[5], 0)}, [] {});
    queue.RunUntilIdle();
    outputs = 0;
    decoder.Decode({Input(bad, 0)}, [] {});
    queue.RunUntilIdle();
    CHECK(outputs == 1 && !errors);
    for (int i = 0; i < 20 && !errors; ++i) decoder.Decode({Input(bad, 0)}, [] {});
    CHECK(errors == 1);
  }
  puts("aac_test: ok");
}
