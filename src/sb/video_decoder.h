// Cobalt's video decoder on libounce's hardware decoder (or, in the test bed,
// on its stand-in with the same interface). One thread owns the hardware.
#pragma once
#include <pthread.h>

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "decode_target.h"
#include "starboard/shared/starboard/player/filter/video_decoder_internal.h"
#include "starboard/shared/starboard/player/filter/video_render_algorithm.h"
#include "starboard/shared/starboard/player/job_queue.h"

class HardwareVideoDecoder : public starboard::shared::starboard::player::filter::VideoDecoder,
                             private starboard::shared::starboard::player::JobQueue::JobOwner {
 public:
  HardwareVideoDecoder(SbMediaVideoCodec codec, SbDecodeTargetGraphicsContextProvider* provider);
  ~HardwareVideoDecoder() override;

  void Initialize(const DecoderStatusCB& status, const ErrorCB& error) override;
  size_t GetPrerollFrameCount() const override { return 4; }
  int64_t GetPrerollTimeout() const override { return kSbInt64Max; }
  size_t GetMaxNumberOfCachedFrames() const override { return 12; }
  void WriteInputBuffers(const InputBuffers& buffers) override;
  void WriteEndOfStream() override;
  void Reset() override;
  SbDecodeTarget GetCurrentDecodeTarget() override;

  // Picks the picture for GetCurrentDecodeTarget(). For the renderer that owns
  // this decoder.
  std::unique_ptr<starboard::shared::starboard::player::filter::VideoRenderAlgorithm> CreateAlgorithm();

 private:
  class Session;
  class Algorithm;
  typedef starboard::scoped_refptr<InputBuffer> Input;

  void StartThread();
  void StopThread();
  void Run();
  bool Stopping();
  enum Outcome { kDone, kStop, kAgain };  // kAgain: from the first sample.
  Outcome Submit(Session* session, const Input& input, bool last);
  Outcome Broken(Session* session, const std::string& message);
  bool Decode(Session* session, const Input& input, bool last);  // False: stop the thread.
  bool Again(Session* session, bool last);                       // The same.
  void Deliver(Session* session);
  void SendStatus(const starboard::scoped_refptr<VideoFrame>& frame);
  void Fail(const std::string& message);

  const SbMediaVideoCodec codec_;
  SbDecodeTargetGraphicsContextProvider* const provider_;
  DecoderStatusCB status_;
  ErrorCB error_;

  pthread_t thread_;
  bool running_ = false;
  std::mutex mutex_;
  std::condition_variable changed_;
  std::deque<Input> inputs_;  // With mutex_, as the next two.
  bool ended_ = false;
  bool stop_ = false;

  std::vector<Input> first_;  // The samples until the first picture. Only for the thread.

  std::mutex picked_mutex_;
  starboard::scoped_refptr<VideoFrame> picked_;  // Until target_ holds it.
  int64_t shown_ = -1;                           // The time of the one that target_ holds.
  SbDecodeTarget target_ = kSbDecodeTargetInvalid;
};
