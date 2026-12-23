// AAC sound, with FFmpeg's decoder.
#pragma once
#include <queue>

#include "starboard/shared/starboard/media/media_util.h"
#include "starboard/shared/starboard/player/filter/audio_decoder_internal.h"
#include "starboard/shared/starboard/player/job_queue.h"

struct AVCodecContext;
struct AVFrame;
struct AVPacket;

class AacDecoder : public starboard::shared::starboard::player::filter::AudioDecoder,
                   private starboard::shared::starboard::player::JobQueue::JobOwner {
 public:
  explicit AacDecoder(const starboard::shared::starboard::media::AudioStreamInfo& info);
  ~AacDecoder() override;
  bool is_valid() const { return packet_ && frame_; }

  void Initialize(const OutputCB& output, const ErrorCB& error) override;
  void Decode(const InputBuffers& buffers, const ConsumedCB& consumed) override;
  void WriteEndOfStream() override;
  starboard::scoped_refptr<DecodedAudio> Read(int* samples_per_second) override;
  void Reset() override;

 private:
  bool Open(const InputBuffer& first);
  void Output(const starboard::scoped_refptr<DecodedAudio>& audio);

  const starboard::shared::starboard::media::AudioStreamInfo info_;
  OutputCB output_;
  ErrorCB error_;
  AVCodecContext* codec_ = nullptr;
  AVPacket* packet_ = nullptr;
  AVFrame* frame_ = nullptr;
  int rate_;
  int bad_ = 0;  // Samples in a row that did not decode.
  bool ended_ = false;
  std::queue<starboard::scoped_refptr<DecodedAudio>> decoded_;
};
