// All of Cobalt's audio sinks (the player's and Web Audio's), mixed into the
// one output. A sink hears that frames are consumed when they have been
// played, not when they are queued: the video follows that clock. With a delay
// in the settings it hears that later.
#include <pthread.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <vector>

#include "platform_media.h"
#include "player_thread.h"
#include "settings.h"
#include "starboard/common/log.h"
#include "starboard/common/time.h"
#include "starboard/shared/starboard/audio_sink/audio_sink_internal.h"

namespace {
class MixerSink;

// Not destroyed at exit, in case the mixer still runs.
std::mutex& g_mutex = *new std::mutex;  // The list, and every call into a sink's owner.
std::condition_variable& g_changed = *new std::condition_variable;
std::vector<MixerSink*>& g_sinks = *new std::vector<MixerSink*>;
bool g_started, g_failed, g_stop;
pthread_t g_thread;

class MixerSink : public SbAudioSinkPrivate {
 public:
  MixerSink(Type* type, int channels, const float* buffer, int size, SbAudioSinkUpdateSourceStatusFunc status,
            ConsumeFramesFunc consume, void* context)
      : type_(type), channels_(channels), buffer_(buffer), size_(size), status_(status), consume_(consume),
        context_(context) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_sinks.push_back(this);
    g_changed.notify_one();
  }
  ~MixerSink() override {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_sinks.erase(std::find(g_sinks.begin(), g_sinks.end(), this));
  }
  bool IsType(Type* type) override { return type == type_; }
  void SetPlaybackRate(double rate) override { paused_ = rate == 0.0; }
  void SetVolume(double volume) override { volume_ = static_cast<float>(volume); }

  // Both with g_mutex, on the mixer's thread.
  void Mix(int64_t period, float* out) {
    if (paused_) return;
    int available = 0, offset = 0;
    bool playing = false, ended = false;
    status_(&available, &offset, &playing, &ended, context_);
    const int frames = std::min(kAudioPeriod, available - queued_frames_);
    if (!playing || frames <= 0) return;
    const float volume = volume_;
    int at = (offset + queued_frames_) % size_;
    for (int i = 0; i < frames; ++i) {
      const float* frame = buffer_ + at * channels_;
      out[2 * i] += frame[0] * volume;
      out[2 * i + 1] += frame[channels_ > 1 ? 1 : 0] * volume;
      if (++at == size_) at = 0;
    }
    queued_.push_back({period, frames});
    queued_frames_ += frames;
  }
  void Played(int64_t period, int64_t now) {
    int frames = 0;
    // Half of the buffer has to stay for what comes next.
    period -= std::min(static_cast<int64_t>(CurrentSettings().sound_delay) * kAudioRate / 1000, int64_t{size_} / 2) / kAudioPeriod;
    while (!queued_.empty() && queued_.front().period <= period) {
      frames += queued_.front().frames;
      queued_.pop_front();
    }
    queued_frames_ -= frames;
    if (frames) consume_(frames, now, context_);
  }

 private:
  struct Queued { int64_t period; int frames; };
  Type* const type_;
  const int channels_;
  const float* const buffer_;
  const int size_;
  const SbAudioSinkUpdateSourceStatusFunc status_;
  const ConsumeFramesFunc consume_;
  void* const context_;
  std::atomic<bool> paused_{false};
  std::atomic<float> volume_{1.0f};
  std::deque<Queued> queued_;
  int queued_frames_ = 0;
};

void* RunMixer(void*) {
  pthread_setname_np(pthread_self(), "audio_mixer");
  int64_t next = 0, played = 0;  // Periods.
  std::vector<float> mix(kAudioPeriod * 2);
  std::vector<int16_t> samples(kAudioPeriod * 2);
  for (;;) {
    if (next == played) {
      std::unique_lock<std::mutex> lock(g_mutex);
      g_changed.wait(lock, [] { return g_stop || !g_sinks.empty(); });
    }
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      if (g_stop) return nullptr;
    }
    while (next - played < kAudioPeriods) {
      std::fill(mix.begin(), mix.end(), 0.0f);
      {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_sinks.empty()) break;
        for (MixerSink* sink : g_sinks) sink->Mix(next, mix.data());
      }
      for (size_t i = 0; i < mix.size(); ++i)
        samples[i] = static_cast<int16_t>(std::max(-1.0f, std::min(1.0f, mix[i])) * 32767.0f);
      if (!PlatformAudioPlay(samples.data())) break;
      ++next;
    }
    const int count = PlatformAudioWait();
    if (count <= 0) continue;
    played = std::min(next, played + count);
    const int64_t now = starboard::CurrentMonotonicTime();
    std::lock_guard<std::mutex> lock(g_mutex);
    for (MixerSink* sink : g_sinks) sink->Played(played - 1, now);
  }
  return nullptr;
}

class MixerType : public SbAudioSinkPrivate::Type {
 public:
  SbAudioSink Create(int channels, int rate, SbMediaAudioSampleType sample, SbMediaAudioFrameStorageType storage,
                     SbAudioSinkFrameBuffers buffers, int size, SbAudioSinkUpdateSourceStatusFunc status,
                     SbAudioSinkPrivate::ConsumeFramesFunc consume, SbAudioSinkPrivate::ErrorFunc, void* context) override {
    if (rate != kAudioRate || sample != kSbMediaAudioSampleTypeFloat32 ||
        storage != kSbMediaAudioFrameStorageTypeInterleaved) {
      SB_LOG(ERROR) << "No audio sink for " << rate << " Hz, sample type " << sample;
      return kSbAudioSinkInvalid;
    }
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      if (!g_started && !g_failed) {
        g_started = PlatformAudioOpen() && !PlayerThreadCreate(&g_thread, nullptr, RunMixer, nullptr);
        g_failed = !g_started;
        SB_LOG(INFO) << "Audio output: " << (g_started ? "ok" : "FAILED");
      }
      if (g_failed) return kSbAudioSinkInvalid;  // The silent stub takes over.
    }
    return new MixerSink(this, channels, static_cast<const float*>(buffers[0]), size, status, consume, context);
  }
  bool IsValid(SbAudioSink sink) override { return sink != kSbAudioSinkInvalid && sink->IsType(this); }
  void Destroy(SbAudioSink sink) override {
    if (sink == kSbAudioSinkInvalid) return;
    if (IsValid(sink)) delete sink;
  }
};
}  // namespace

void SbAudioSinkPrivate::PlatformInitialize() {
  static MixerType type;
  SetPrimaryType(&type);
  EnableFallbackToStub();
}
void SbAudioSinkPrivate::PlatformTearDown() {
  SetPrimaryType(nullptr);
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_started) return;
    g_stop = true;
    g_changed.notify_one();
  }
  pthread_join(g_thread, nullptr);
  PlatformAudioClose();
  g_started = g_stop = false;
}

int SbAudioSinkGetMaxChannels() { return 2; }
int SbAudioSinkGetNearestSupportedSampleFrequency(int) { return kAudioRate; }
