// AAC sound to what the console plays: 48000 Hz, two channels.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include <vector>

struct AVCodecContext;
struct AVFrame;
struct AVPacket;

// Another sample rate, for two channels.
class Resampler {
 public:
  void Start(int from, int to);
  int from() const { return from_; }
  void Add(const float* left, const float* right, int frames, std::vector<float>* out);

 private:
  int from_ = 0;
  int up_ = 1, down_ = 1;  // The rates have this ratio.
  int phase_ = 0;
  std::vector<float> filter_;   // For each phase.
  std::vector<float> samples_;  // Both channels, that are still needed.
  size_t at_ = 0;
};

class AacDecoder48 {
 public:
  AacDecoder48();
  ~AacDecoder48();
  bool Works() const { return codec_ != nullptr; }
  void Reset();
  // One frame with its header. Adds to `out`. False: it is damaged.
  bool Decode(const uint8_t* data, size_t size, std::vector<float>* out);

 private:
  AVCodecContext* codec_ = nullptr;
  AVPacket* packet_ = nullptr;
  AVFrame* frame_ = nullptr;
  Resampler resampler_;
};

// The size of the frame at the start of these bytes, with its header (ADTS). 0: there is none.
size_t AacFrameSize(const uint8_t* data, size_t size);
// Its length, in ms.
double AacFrameMs(const uint8_t* data);
// Of the tag that a part of a stream starts with (ID3).
size_t AacTagSize(const uint8_t* data, size_t size);
