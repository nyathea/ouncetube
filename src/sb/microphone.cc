// The microphone for voice search. The platform gives 48 kHz, one channel.
#include <algorithm>
#include <vector>

#include "platform_media.h"
#include "starboard/common/log.h"
#include "starboard/common/string.h"
#include "starboard/shared/starboard/microphone/microphone_internal.h"

namespace {
const SbMicrophoneId kId = reinterpret_cast<SbMicrophoneId>(1);
SbMicrophone g_microphone = kSbMicrophoneInvalid;

class Microphone : public SbMicrophonePrivate {
 public:
  explicit Microphone(int rate) : step_(kAudioRate / rate) {}
  ~Microphone() override { Close(); }

  bool Open() override {
    Close();
    rest_.clear();
    frames_ = peak_ = 0;
    open_ = PlatformMicrophoneOpen();
    return open_;
  }

  bool Close() override {
    if (!open_) return true;
    PlatformMicrophoneClose();
    open_ = false;
    // Only how loud it was, as nothing of what is said belongs in a log.
    SB_LOG(INFO) << "Microphone: " << frames_ / (kAudioRate / 1000) << " ms, loudest " << peak_ * 100 / 32768 << "%";
    return true;
  }

  int Read(void* out, int size) override {
    if (!open_ || !out || size < 0) return -1;
    const size_t most = size / sizeof(int16_t);
    int16_t samples[kAudioPeriod];
    while (rest_.size() < most * step_) {
      const int count = PlatformMicrophoneRead(samples, kAudioPeriod);
      if (count < 0) return -1;
      if (!count) break;
      for (int i = 0; i < count; ++i) peak_ = std::max(peak_, std::abs(static_cast<int>(samples[i])));
      frames_ += count;
      rest_.insert(rest_.end(), samples, samples + count);
    }
    const size_t count = std::min(most, rest_.size() / step_);
    int16_t* const to = static_cast<int16_t*>(out);
    for (size_t i = 0; i < count; ++i) {
      int sum = 0;
      for (int j = 0; j < step_; ++j) sum += rest_[i * step_ + j];
      to[i] = static_cast<int16_t>(sum / step_);
    }
    rest_.erase(rest_.begin(), rest_.begin() + count * step_);
    return static_cast<int>(count * sizeof(int16_t));
  }

 private:
  const int step_;  // Samples of the platform for each of Cobalt's.
  bool open_ = false;
  std::vector<int16_t> rest_;
  int64_t frames_ = 0;
  int peak_ = 0;
};
}  // namespace

int SbMicrophonePrivate::GetAvailableMicrophones(SbMicrophoneInfo* out, int size) {
  if (!PlatformMicrophoneAvailable()) return 0;
  if (out && size > 0) {
    out->id = kId;
    out->type = kSbMicrophoneUnknown;
    out->max_sample_rate_hz = kAudioRate;
    out->min_read_size = sizeof(int16_t);
    starboard::strlcpy(out->label, "Microphone", sizeof(out->label));
  }
  return 1;
}

bool SbMicrophonePrivate::IsMicrophoneSampleRateSupported(SbMicrophoneId id, int rate) {
  return id == kId && rate >= 8000 && rate <= kAudioRate && kAudioRate % rate == 0;
}

SbMicrophone SbMicrophonePrivate::CreateMicrophone(SbMicrophoneId id, int rate, int buffer_size) {
  if (g_microphone != kSbMicrophoneInvalid || buffer_size <= 0 || !IsMicrophoneSampleRateSupported(id, rate)) return kSbMicrophoneInvalid;
  return g_microphone = new Microphone(rate);
}

void SbMicrophonePrivate::DestroyMicrophone(SbMicrophone microphone) {
  if (microphone == kSbMicrophoneInvalid || microphone != g_microphone) return;
  delete microphone;
  g_microphone = kSbMicrophoneInvalid;
}
