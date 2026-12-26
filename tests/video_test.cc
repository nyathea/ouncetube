// The video decoder against hardware that is scripted here: it reports what
// would hang or fail a real one.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch2/video/decoder.h>
#include <unistd.h>

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

#include "starboard/shared/starboard/player/filter/video_renderer_internal_impl.h"
#include "starboard/shared/starboard/player/job_queue.h"
#include "platform_media.h"
#include "video_decoder.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); fflush(stdout); _exit(1); } } while (0)

using starboard::shared::starboard::player::InputBuffer;
using starboard::shared::starboard::player::InputBuffers;
using starboard::shared::starboard::player::JobQueue;
using Frame = starboard::shared::starboard::player::filter::VideoFrame;
using Decoder = starboard::shared::starboard::player::filter::VideoDecoder;

namespace {
// The hardware.
std::mutex g_mutex;
std::deque<std::pair<s64, bool>> g_ready;
std::vector<std::pair<u32, u32>> g_created;
std::vector<int> g_ways;  // The layout of each: 1 rows, 2 blocks.
int g_refuse;  // Bits of layouts that give 2111-2003 on the first picture.
bool g_refused;
int g_open, g_held, g_submitted, g_last;
bool g_ended, g_block, g_fail;
u8 g_pixels[3840 * 2];
}  // namespace

void svcSleepThread(s64 ns) { usleep(ns / 1000); }
Result videoDecoderCreate(VideoDecoder* d, const VideoDecoderConfig* c) {
  std::lock_guard<std::mutex> lock(g_mutex);
  CHECK(!g_open);  // One at a time.
  d->fake = reinterpret_cast<FakeDecoder*>(1);
  g_open = 1;
  g_ended = false;
  g_ready.clear();
  g_created.push_back({c->width, c->height});
  g_ways.push_back(c->tiling);
  g_refused = false;
  return 0;
}
Result videoDecoderSubmit(VideoDecoder*, const void*, size_t size, s64 t, bool last, u64) {
  std::lock_guard<std::mutex> lock(g_mutex);
  CHECK(g_open && size == 3 && !g_ended);  // Nothing may follow the last sample.
  if (g_fail) return MAKERESULT(111, 7);
  if (g_block || g_ready.size() + g_held >= 6) return KERNELRESULT(TimedOut);
  g_ended = last;
  g_last += last;
  ++g_submitted;
  g_ready.push_back({t, last});
  return 0;
}
Result videoDecoderGetFrame(VideoDecoder*, VideoFrame* f, u64) {
  std::lock_guard<std::mutex> lock(g_mutex);
  *f = {};
  if (g_refused) return KERNELRESULT(TimedOut);  // The real one is silent afterwards.
  if (!g_ready.empty() && (g_refuse & g_ways.back())) {
    g_refused = true;
    return MAKERESULT(111, 2003);
  }
  // One frame stays inside until the end, as with real hardware.
  if (g_block || g_ready.empty() || (g_ready.size() < 2 && !g_ended)) return KERNELRESULT(TimedOut);
  *f = {g_created.back().first, g_created.back().second, g_ready.front().first, g_ready.front().second,
        ViddecTilingMode_PitchLinear, {g_pixels, g_pixels + 3840}, {0, 0}, 0};
  if (g_ways.back() == ViddecTilingMode_BlockLinear) {
    f->tiling = ViddecTilingMode_BlockLinear;
    f->planes[0] = f->planes[1] = nullptr;
  }
  g_ready.pop_front();
  ++g_held;
  return 0;
}
Result videoDecoderCopyFrame(VideoDecoder*, const VideoFrame* f, u8* y, size_t y_pitch, u8* uv, size_t uv_pitch) {
  CHECK(f->tiling == ViddecTilingMode_BlockLinear && y_pitch >= f->width && uv_pitch >= f->width);
  y[(f->height - 1) * y_pitch + f->width - 1] = uv[(f->height / 2 - 1) * uv_pitch + f->width - 1] = 1;
  return 0;
}
void videoDecoderReleaseFrame(VideoDecoder*, VideoFrame*) { std::lock_guard<std::mutex> lock(g_mutex); --g_held; }
void videoDecoderClose(VideoDecoder*) { std::lock_guard<std::mutex> lock(g_mutex); CHECK(!g_held); g_open = 0; }

namespace {
JobQueue* g_queue;
bool Large() { return HardwareVideoSupported(kSbMediaVideoCodecVp9, 3840, 2160, 30); }
std::vector<int64_t> g_times;
bool g_eos, g_error, g_need;

void Free(SbPlayer, void*, const void*) {}
starboard::scoped_refptr<InputBuffer> Sample(int64_t time, int width, int height) {
  static const uint8_t data[3] = {1, 2, 3};
  SbPlayerSampleInfo info = {};
  info.type = kSbMediaTypeVideo;
  info.buffer = data;
  info.buffer_size = 3;
  info.timestamp = time;
  info.video_sample_info.stream_info.codec = kSbMediaVideoCodecVp9;
  info.video_sample_info.stream_info.mime = "";
  info.video_sample_info.stream_info.max_video_capabilities = "";
  info.video_sample_info.stream_info.frame_width = width;
  info.video_sample_info.stream_info.frame_height = height;
  return new InputBuffer(Free, nullptr, nullptr, info);
}
bool Wait(const std::function<bool()>& done, int ms = 2000) {
  for (int i = 0; i < ms; ++i) {
    g_queue->RunUntilIdle();
    if (done()) return true;
    usleep(1000);
  }
  return false;
}
// There is no GL here. The context starts with the picture that would be drawn.
std::vector<int64_t> g_drawn;
void Runner(SbDecodeTargetGraphicsContextProvider*, SbDecodeTargetGlesContextRunnerTarget, void* context) {
  const int64_t time = (*static_cast<const Nv12Frame**>(context))->timestamp();
  if (g_drawn.empty() || g_drawn.back() != time) g_drawn.push_back(time);
}

struct Clock : starboard::shared::starboard::player::filter::MediaTimeProvider {
  void Play() override {}
  void Pause() override {}
  void SetPlaybackRate(double) override {}
  void Seek(int64_t to) override { time = to; }
  int64_t GetCurrentMediaTime(bool* playing, bool* eos, bool* underflow, double* rate) override {
    *playing = true;
    *eos = *underflow = false;
    *rate = 1;
    return time;
  }
  int64_t time = 0;
};

// The app comes back, and the background player is the one that is heard. The video races to where that is, and only
// then it is seen again.
OutputAway g_away = OutputAway::kNo;
void Away(SbDecodeTargetGraphicsContextProvider* provider) {
  using namespace starboard::shared::starboard::player::filter;
  constexpr int64_t kFrame = 33'333;
  HardwareVideoDecoder::away = [](int64_t) { return g_away; };
  Clock clock;
  std::unique_ptr<HardwareVideoDecoder> decoder(new HardwareVideoDecoder(kSbMediaVideoCodecVp9, provider));
  auto algorithm = decoder->CreateAlgorithm();
  VideoRendererImpl renderer(std::move(decoder), &clock, std::move(algorithm), nullptr);
  bool prerolled = false;
  renderer.Initialize([](SbPlayerError, const std::string&) { CHECK(false); }, [&] { prerolled = true; }, [] {});
  int written = 0;
  const auto screen = [&](int64_t step) {
    if (renderer.CanAcceptMoreData()) renderer.WriteSamples(InputBuffers{Sample(written++ * kFrame, 64, 64)});
    if (prerolled) clock.time += step;
    renderer.GetCurrentDecodeTarget();
  };
  g_drawn.clear();
  // The app opens at a video that the background player has: nothing is seen before the app has caught up.
  g_away = OutputAway::kYes;
  renderer.Seek(0);
  CHECK(Wait([&] { screen(8'000); return clock.time > 800'000; }));
  CHECK(g_drawn.empty());
  g_away = OutputAway::kNo;
  CHECK(Wait([&] { screen(1'000); return g_drawn.size() > 2; }));
  CHECK(g_drawn[0] > 700'000);
  // The HOME Menu. It is not known at once who plays.
  CHECK(Wait([&] { screen(1'000); return clock.time > 1'500'000; }));
  const size_t before = g_drawn.size();
  const int64_t last = g_drawn.back();
  g_away = OutputAway::kUnknown;
  CHECK(Wait([&] { screen(1'000); return clock.time > last + 100'000; }));
  g_away = OutputAway::kYes;
  CHECK(Wait([&] { screen(8'000); return clock.time > last + 1'000'000; }) && g_drawn.size() == before);
  g_away = OutputAway::kNo;
  CHECK(Wait([&] { screen(1'000); return g_drawn.size() > before + 5; }));
  printf("away: from %lld to %lld ms\n", (long long)(last / 1000), (long long)(g_drawn[before] / 1000));
  CHECK(g_drawn[before] > last + 900'000);
  for (size_t i = before + 1; i < g_drawn.size(); ++i) CHECK(g_drawn[i] - g_drawn[i - 1] <= 2 * kFrame);
  // If it never gets there, it is seen all the same.
  g_away = OutputAway::kYes;
  const size_t count = g_drawn.size();
  CHECK(Wait([&] { screen(1'000); return g_drawn.size() > count; }, 4000));
  CHECK(Wait([&] { screen(1'000); return g_drawn.size() > count + 5; }, 1000));
  g_away = OutputAway::kNo;
}

void Mix() {
  for (const auto& [width, height] : {std::pair{64, 64}, std::pair{33, 17}}) {
    const auto make = [w = width, h = height] { return starboard::scoped_refptr<Nv12Frame>(new Nv12Frame(0, w, h)); };
    const auto from = make(), to = make(), mixed = make();
    const int luma = from->stride * height, size = luma + from->stride * ((height + 1) / 2);
    for (int i = 0; i < size; ++i) from->y()[i] = static_cast<uint8_t>(i * 7), to->y()[i] = static_cast<uint8_t>(255 - i * 3);
    for (const int part : {0, 1, 100, 128, 254, 255}) {
      Nv12Mix(from.get(), *to, part, mixed.get());
      for (int i = 0; i < size; ++i) CHECK(mixed->y()[i] == (from->y()[i] * (255 - part) + to->y()[i] * part + 127) / 255);
    }
    Nv12Mix(nullptr, *to, 0, mixed.get());
    for (int i = 0; i < size; ++i) CHECK(mixed->y()[i] == (i < luma ? 16 : 128));
  }
}

// A video that resumes in the middle: the hardware starts at the key frame, but
// the pictures before the position must not be seen, or they race by.
void Resume(SbDecodeTargetGraphicsContextProvider* provider) {
  using namespace starboard::shared::starboard::player::filter;
  constexpr int64_t kFrame = 33'333;
  constexpr int kFrames = 60;
  Clock clock;
  std::unique_ptr<HardwareVideoDecoder> decoder(new HardwareVideoDecoder(kSbMediaVideoCodecVp9, provider));
  auto algorithm = decoder->CreateAlgorithm();
  VideoRendererImpl renderer(std::move(decoder), &clock, std::move(algorithm), nullptr);
  bool prerolled = false, ended = false;
  renderer.Initialize([](SbPlayerError, const std::string&) { CHECK(false); }, [&] { prerolled = true; },
                      [&] { ended = true; });
  for (const int from : {40, 20, 0}) {
    const int64_t start = from * kFrame;
    prerolled = ended = false;
    renderer.Seek(start);
    clock.Seek(start);
    g_drawn.clear();
    int written = 0;
    // The screen draws all the time, as Cobalt does while a video loads.
    CHECK(Wait([&] {
      if (written < kFrames && renderer.CanAcceptMoreData()) {
        renderer.WriteSamples(InputBuffers{Sample(written++ * kFrame, 64, 64)});
      } else if (written == kFrames && !renderer.IsEndOfStreamWritten()) {
        renderer.WriteEndOfStream();
      }
      if (prerolled) clock.time += 16'667 / 4;
      renderer.GetCurrentDecodeTarget();
      return ended;
    }, 5000));
    printf("from %d: drawn %zu, first %lld\n", from, g_drawn.size(), (long long)(g_drawn[0] / kFrame));
    // All from there on, each once and in order.
    CHECK(g_drawn.size() == static_cast<size_t>(kFrames - from));
    for (size_t i = 0; i < g_drawn.size(); ++i) CHECK(g_drawn[i] == start + static_cast<int64_t>(i) * kFrame);
  }
}
}  // namespace

int main() {
  JobQueue queue;
  g_queue = &queue;
  SbDecodeTargetGraphicsContextProvider provider = {};
  provider.gles_context_runner = Runner;
  {
    HardwareVideoDecoder decoder(kSbMediaVideoCodecVp9, &provider);
    decoder.Initialize(
        [](Decoder::Status status, const starboard::scoped_refptr<Frame>& frame) {
          g_need = status == Decoder::kNeedMoreInput;
          if (frame && frame->is_end_of_stream()) g_eos = true;
          else if (frame) g_times.push_back(frame->timestamp());
        },
        [](SbPlayerError, const std::string& message) { printf("error: %s\n", message.c_str()); g_error = true; });
    const auto write = [&](int64_t time, int width, int height) {
      CHECK(Wait([] { return g_need; }));
      g_need = false;
      decoder.WriteInputBuffers(InputBuffers{Sample(time, width, height)});
    };
    g_need = true;

    // 40 frames with a change of size: all come out, in order, once.
    for (int i = 0; i < 40; ++i) write(i * 1000, i < 20 ? 64 : 32, i < 20 ? 64 : 32);
    decoder.WriteEndOfStream();
    CHECK(Wait([] { return g_eos; }));
    CHECK(g_times.size() == 40 && g_last == 2 && g_created.size() == 2 && g_created[1].first == 32 && !g_open);
    for (int i = 0; i < 40; ++i) CHECK(g_times[i] == i * 1000);

    // A seek in the middle, then playing on.
    decoder.Reset();
    g_eos = false; g_need = true; g_times.clear();
    for (int i = 0; i < 5; ++i) write(i * 1000, 64, 64);
    decoder.Reset();
    CHECK(!g_open);
    g_times.clear(); g_need = true;
    // A pause of more than the time after which the hardware counts as stuck,
    // and hardware that is busy just afterwards.
    for (int i = 0; i < 5; ++i) write(50000 + i * 1000, 64, 64);
    CHECK(Wait([] { return g_times.size() == 3; }));
    usleep(3'300'000);
    g_block = true;
    write(55000, 64, 64);
    usleep(100'000);
    g_block = false;
    decoder.WriteEndOfStream();
    CHECK(Wait([] { return g_eos; }) && !g_error && g_times.size() == 6 && g_times[0] == 50000);

    // End of stream with no samples at all.
    decoder.Reset();
    g_eos = false;
    decoder.WriteEndOfStream();
    CHECK(Wait([] { return g_eos; }));

    // Large pictures come in blocks. If the hardware refuses a way at the first
    // picture, the next one starts from the first sample, and nothing is lost.
    const auto play = [&](int width, int height) {
      decoder.Reset();
      g_eos = false; g_error = false; g_need = true; g_times.clear(); g_ways.clear();
      for (int i = 0; i < 12 && !g_error; ++i) write(i * 1000, width, height);
      decoder.WriteEndOfStream();
      CHECK(Wait([] { return g_eos || g_error; }));
      if (g_error) return;
      CHECK(g_times.size() == 12 && !g_open);
      for (int i = 0; i < 12; ++i) CHECK(g_times[i] == i * 1000);
    };
    play(3840, 2160);
    CHECK(!g_error && g_ways == std::vector<int>({2}));
    play(1920, 1080);
    CHECK(!g_error && g_ways == std::vector<int>({1}));
    g_refuse = 2;
    play(3840, 2160);
    CHECK(!g_error && g_ways == std::vector<int>({2, 2, 1}));
    play(2560, 1440);  // It remembers.
    CHECK(!g_error && g_ways == std::vector<int>({1}) && Large());
    g_refuse = 0;
    play(1920, 1080);
    CHECK(!g_error && g_ways == std::vector<int>({1}));

    // Hardware that stops: an error, not a hang. Then one that refuses.
    decoder.Reset();
    g_need = true; g_block = true;
    write(0, 64, 64); write(1000, 64, 64);
    CHECK(Wait([] { return g_error; }, 9000));
    decoder.Reset();
    g_block = false; g_fail = true; g_error = false; g_need = true;
    write(0, 64, 64); write(1000, 64, 64);
    CHECK(Wait([] { return g_error; }));
    // No way works: a quick error, and no more large videos.
    g_fail = false; g_refuse = 3; g_error = false;
    decoder.Reset();
    g_need = true;
    CHECK(Large());
    write(0, 3840, 2160); write(1000, 3840, 2160);
    CHECK(Wait([] { return g_error; }, 1000) && !Large());
  }
  CHECK(!g_open);
  g_refuse = 0;
  Resume(&provider);
  CHECK(!g_open);
  Away(&provider);
  CHECK(!g_open);
  Mix();
  puts("video_test: ok");
  fflush(stdout);
  _exit(0);
}
