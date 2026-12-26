#include "aac.h"

#include <math.h>
#include <string.h>

#include <algorithm>
#include <numeric>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
}

namespace {
constexpr int kOutputRate = 48000;
constexpr int kTaps = 32;
constexpr double kPi = 3.14159265358979323846;

double Bessel(double x) {  // For the Kaiser window.
  double sum = 1, term = 1;
  for (int i = 1; i < 30; ++i) sum += term *= x * x / (4.0 * i * i);
  return sum;
}
}  // namespace

void Resampler::Start(int from, int to) {
  from_ = from;
  const int common = std::gcd(from, to);
  up_ = to / common;
  down_ = from / common;
  phase_ = 0;
  samples_.assign((kTaps / 2 - 1) * 2, 0);
  at_ = 0;
  filter_.resize(static_cast<size_t>(up_) * kTaps);
  const double cutoff = std::min(1.0, static_cast<double>(to) / from) * 0.94, beta = 8;
  for (int phase = 0; phase < up_; ++phase) {
    double sum = 0;
    float* const taps = &filter_[static_cast<size_t>(phase) * kTaps];
    for (int i = 0; i < kTaps; ++i) {
      const double x = i - (kTaps / 2 - 1) - static_cast<double>(phase) / up_;
      const double window = x / (kTaps / 2);
      const double value = (fabs(x) < 1e-9 ? 1 : sin(kPi * x * cutoff) / (kPi * x * cutoff)) *
                           (fabs(window) >= 1 ? 0 : Bessel(beta * sqrt(1 - window * window)));
      taps[i] = static_cast<float>(value);
      sum += value;
    }
    for (int i = 0; i < kTaps; ++i) taps[i] = static_cast<float>(taps[i] / sum);
  }
}

void Resampler::Add(const float* left, const float* right, int frames, std::vector<float>* out) {
  if (up_ == down_) {
    for (int i = 0; i < frames; ++i) {
      out->push_back(left[i]);
      out->push_back(right[i]);
    }
    return;
  }
  for (int i = 0; i < frames; ++i) {
    samples_.push_back(left[i]);
    samples_.push_back(right[i]);
  }
  while ((at_ + kTaps) * 2 <= samples_.size()) {
    const float* const in = &samples_[at_ * 2];
    const float* const taps = &filter_[static_cast<size_t>(phase_) * kTaps];
    float l = 0, r = 0;
    for (int i = 0; i < kTaps; ++i) {
      l += in[i * 2] * taps[i];
      r += in[i * 2 + 1] * taps[i];
    }
    out->push_back(l);
    out->push_back(r);
    phase_ += down_;
    at_ += phase_ / up_;
    phase_ %= up_;
  }
  const size_t done = std::min(at_ * 2, samples_.size());
  samples_.erase(samples_.begin(), samples_.begin() + static_cast<ptrdiff_t>(done));
  at_ -= done / 2;
}

AacDecoder48::AacDecoder48() : packet_(av_packet_alloc()), frame_(av_frame_alloc()) {
  const AVCodec* const decoder = avcodec_find_decoder(AV_CODEC_ID_AAC);
  if (!decoder || !packet_ || !frame_) return;
  codec_ = avcodec_alloc_context3(decoder);
  if (!codec_) return;
  codec_->thread_count = 1;
  if (avcodec_open2(codec_, decoder, nullptr) < 0) avcodec_free_context(&codec_);
}

AacDecoder48::~AacDecoder48() {
  avcodec_free_context(&codec_);
  av_packet_free(&packet_);
  av_frame_free(&frame_);
}

void AacDecoder48::Reset() {
  if (codec_) avcodec_flush_buffers(codec_);
  resampler_ = Resampler();
}

bool AacDecoder48::Decode(const uint8_t* data, size_t size, std::vector<float>* out) {
  // A copy, as FFmpeg reads some bytes past the end.
  if (av_new_packet(packet_, static_cast<int>(size)) < 0) return false;
  memcpy(packet_->data, data, size);
  int result = avcodec_send_packet(codec_, packet_);
  av_packet_unref(packet_);
  bool any = false;
  while (result >= 0 && (result = avcodec_receive_frame(codec_, frame_)) >= 0) {
    if (frame_->format == AV_SAMPLE_FMT_FLTP && frame_->nb_samples > 0 && frame_->sample_rate > 0) {
      if (resampler_.from() != frame_->sample_rate) resampler_.Start(frame_->sample_rate, kOutputRate);
      const float* const left = reinterpret_cast<const float*>(frame_->extended_data[0]);
      const float* const right = frame_->ch_layout.nb_channels > 1 ? reinterpret_cast<const float*>(frame_->extended_data[1]) : left;
      resampler_.Add(left, right, frame_->nb_samples, out);
      any = true;
    }
    av_frame_unref(frame_);
  }
  return any || result == AVERROR(EAGAIN);
}

size_t AacFrameSize(const uint8_t* data, size_t size) {
  if (size < 7 || data[0] != 0xFF || (data[1] & 0xF6) != 0xF0) return 0;
  const size_t length = (data[3] & 3u) << 11 | data[4] << 3 | data[5] >> 5;
  return length >= 7 && length <= size ? length : 0;
}

double AacFrameMs(const uint8_t* data) {
  static const int kRates[16] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350, 0, 0, 0};
  const int rate = kRates[data[2] >> 2 & 15];
  return rate ? 1024.0 * 1000 / rate : 0;
}

size_t AacTagSize(const uint8_t* data, size_t size) {
  if (size < 10 || memcmp(data, "ID3", 3)) return 0;
  return std::min<size_t>(size, 10 + ((data[6] & 127u) << 21 | (data[7] & 127u) << 14 | (data[8] & 127u) << 7 | (data[9] & 127u)));
}
