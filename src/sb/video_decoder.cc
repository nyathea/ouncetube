#include "video_decoder.h"

#include <string.h>
#ifdef __SWITCH__
#include <switch.h>
#else
#include <switch2/video/decoder.h>
#endif

#include <chrono>
#include <vector>

#include "avc.h"
#include "platform_media.h"
#include "player_thread.h"
#include "starboard/common/log.h"
#include "starboard/common/string.h"
#include "starboard/common/time.h"

namespace {
constexpr size_t kMaxInputs = 8;
constexpr u32 kImages = 6;
constexpr u64 kWait = 5'000'000;                // ns
constexpr int64_t kStuck = 3'000'000;           // us
constexpr int64_t kLastFrameTimeout = 500'000;  // us
constexpr int kMaxErrors = 10;

std::string Describe(Result rc) { return starboard::FormatString("%04d-%04d", 2000 + R_MODULE(rc), R_DESCRIPTION(rc)); }
}  // namespace

// The hardware decoder for one size of picture.
class HardwareVideoDecoder::Session {
 public:
  ~Session() { Close(); }

  Result Open(SbMediaVideoCodec codec, int width, int height, const std::vector<uint8_t>& parameters) {
    Close();
    const int64_t start = starboard::CurrentMonotonicTime();
    VideoDecoderConfig config = {};
    config.codec = codec == kSbMediaVideoCodecH264 ? ViddecCodec_H264 : ViddecCodec_Vp9;
    config.width = width;
    config.height = height;
    config.image_count = kImages;
    config.tiling = ViddecTilingMode_PitchLinear;
    config.codec_config = parameters.data();
    config.codec_config_size = parameters.size();
    Result rc = videoDecoderCreate(&decoder_, &config);
    if (R_FAILED(rc)) {
      SB_LOG(WARNING) << "Video decoder with " << kImages << " images: " << Describe(rc);
      config.image_count = 4;
      rc = videoDecoderCreate(&decoder_, &config);
    }
    SB_LOG(INFO) << "Video decoder " << (config.codec == ViddecCodec_H264 ? "H.264 " : "VP9 ") << width << "x" << height
                 << ": " << (R_SUCCEEDED(rc) ? "ok" : Describe(rc)) << ", "
                 << (starboard::CurrentMonotonicTime() - start) / 1000 << " ms";
    if (R_FAILED(rc)) return rc;
    open_ = true;
    progress_ = starboard::CurrentMonotonicTime();
    pending_ = 0;
    ended_ = false;
    return rc;
  }
  void Close() {
    if (open_) videoDecoderClose(&decoder_);
    open_ = false;
  }

  Result Submit(const void* data, size_t size, int64_t timestamp, bool last) {
    const Result rc = videoDecoderSubmit(&decoder_, data, size, timestamp * 1000, last, 0);
    if (R_SUCCEEDED(rc)) {
      progress_ = starboard::CurrentMonotonicTime();
      ++pending_;
    }
    return rc;
  }

  // The next picture, copied, or null.
  starboard::scoped_refptr<Nv12Frame> Get(u64 wait) {
    ::VideoFrame frame;  // libounce's; Starboard has the same name.
    const Result rc = videoDecoderGetFrame(&decoder_, &frame, wait);
    if (R_FAILED(rc)) {
      if (rc != KERNELRESULT(TimedOut)) {
        ++errors_;
        SB_LOG(ERROR) << "Video frame: " << Describe(rc);
        svcSleepThread(1'000'000);
      }
      return nullptr;
    }
    errors_ = 0;
    if (pending_) --pending_;
    progress_ = starboard::CurrentMonotonicTime();
    ended_ = frame.end_of_stream;
    starboard::scoped_refptr<Nv12Frame> copy;
    if (frame.width && frame.height && frame.planes[0] && frame.planes[1]) {
      copy = new Nv12Frame(frame.timestamp_ns / 1000, frame.width, frame.height);
      for (int row = 0; row < copy->height; ++row)
        memcpy(copy->y() + row * copy->stride, frame.planes[0] + row * frame.pitches[0], copy->width);
      for (int row = 0; row < (copy->height + 1) / 2; ++row)
        memcpy(copy->uv() + row * copy->stride, frame.planes[1] + row * frame.pitches[1], copy->stride);
    }
    videoDecoderReleaseFrame(&decoder_, &frame);
    return copy;
  }

  bool open() const { return open_; }
  bool ended() const { return ended_; }
  int pending() const { return pending_; }
  int errors() const { return errors_; }
  // Time without input, as in a pause, is not the hardware's fault.
  void Touch() { progress_ = starboard::CurrentMonotonicTime(); }
  int64_t idle() const { return starboard::CurrentMonotonicTime() - progress_; }

 private:
  ::VideoDecoder decoder_;
  bool open_ = false, ended_ = false;
  int pending_ = 0, errors_ = 0;
  int64_t progress_ = 0;
};

HardwareVideoDecoder::HardwareVideoDecoder(SbMediaVideoCodec codec, SbDecodeTargetGraphicsContextProvider* provider)
    : codec_(codec), provider_(provider) {}

HardwareVideoDecoder::~HardwareVideoDecoder() {
  Reset();
  if (SbDecodeTargetIsValid(target_)) SbDecodeTargetReleaseInGlesContext(provider_, target_);
}

void HardwareVideoDecoder::Initialize(const DecoderStatusCB& status, const ErrorCB& error) {
  status_ = status;
  error_ = error;
}

void HardwareVideoDecoder::WriteInputBuffers(const InputBuffers& buffers) {
  StartThread();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (ended_) return;
    inputs_.insert(inputs_.end(), buffers.begin(), buffers.end());
  }
  changed_.notify_one();
  SendStatus(nullptr);
}

void HardwareVideoDecoder::WriteEndOfStream() {
  StartThread();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    ended_ = true;
  }
  changed_.notify_one();
}

void HardwareVideoDecoder::Reset() {
  StopThread();
  CancelPendingJobs();
  inputs_.clear();
  ended_ = false;
  // The last picture stays in target_ until the next one.
  std::lock_guard<std::mutex> lock(frames_mutex_);
  frames_.clear();
  shown_ = nullptr;
}

void HardwareVideoDecoder::StartThread() {
  if (running_) return;
  stop_ = false;
  running_ = !PlayerThreadCreate(&thread_, nullptr,
                             [](void* self) -> void* {
                               pthread_setname_np(pthread_self(), "video_decoder");
                               static_cast<HardwareVideoDecoder*>(self)->Run();
                               return nullptr;
                             },
                             this);
  if (!running_) Fail("Cannot start the video decoder's thread");
}

void HardwareVideoDecoder::StopThread() {
  if (!running_) return;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stop_ = true;
  }
  changed_.notify_one();
  pthread_join(thread_, nullptr);
  running_ = false;
}

bool HardwareVideoDecoder::Stopping() {
  std::lock_guard<std::mutex> lock(mutex_);
  return stop_;
}

void HardwareVideoDecoder::Fail(const std::string& message) {
  SB_LOG(ERROR) << message;
  Schedule([this, message] { error_(kSbPlayerErrorDecode, message); });
}

// Whether there is room is looked up when the player's thread gets the status.
// Only that thread adds input, so the answer holds.
void HardwareVideoDecoder::SendStatus(const starboard::scoped_refptr<VideoFrame>& frame) {
  Schedule([this, frame] {
    bool full;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      full = ended_ || inputs_.size() >= kMaxInputs;
    }
    status_(full ? kBufferFull : kNeedMoreInput, frame);
  });
}

void HardwareVideoDecoder::Deliver(Session* session) {
  while (const auto frame = session->Get(0)) {
    {
      std::lock_guard<std::mutex> lock(frames_mutex_);
      frames_.push_back(frame);
    }
    SendStatus(frame);
  }
}

bool HardwareVideoDecoder::Decode(Session* session, const Input& input, bool last) {
  const uint8_t* data = input->data();
  size_t size = input->size();
  std::vector<uint8_t> units;
  if (codec_ == kSbMediaVideoCodecH264) {
    units = AvcNormalize(data, size);
    data = units.data();
    size = units.size();
  }
  if (!session->open()) {
    std::vector<uint8_t> parameters;
    if (codec_ == kSbMediaVideoCodecH264) {
      parameters = AvcParameterSets(units);
      if (parameters.empty()) {
        Fail("The H.264 stream starts without its parameters");
        return false;
      }
    }
    const auto& info = input->video_stream_info();
    const Result rc = session->Open(codec_, info.frame_width, info.frame_height, parameters);
    if (R_FAILED(rc)) {
      Fail("Cannot open the video decoder: " + Describe(rc));
      return false;
    }
  }
  session->Touch();
  for (;;) {
    if (Stopping()) return false;
    const Result rc = session->Submit(data, size, input->timestamp(), last);
    if (R_SUCCEEDED(rc)) break;
    if (rc != KERNELRESULT(TimedOut)) {
      Fail("Cannot decode video: " + Describe(rc));
      return false;
    }
    Deliver(session);
    if (session->idle() > kStuck || session->errors() > kMaxErrors) {
      Fail("The video decoder is stuck");
      return false;
    }
    svcSleepThread(1'000'000);
  }
  Deliver(session);
  if (!last) return true;
  // The rest of this stream, or of this size.
  while (!session->ended() && session->idle() < kLastFrameTimeout && session->errors() <= kMaxErrors) {
    if (Stopping()) return false;
    Deliver(session);
    if (!session->ended()) svcSleepThread(1'000'000);
  }
  session->Close();
  return true;
}

// The hardware must know which sample is the last one, so each waits for the
// next. A change of size ends one hardware stream and starts another.
void HardwareVideoDecoder::Run() {
  Session session;
  for (;;) {
    Input input;
    bool last = false, done = false;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      const auto ready = [this] { return stop_ || inputs_.size() > 1 || ended_; };
      if (!ready()) {
        if (session.open() && session.pending()) {
          changed_.wait_for(lock, std::chrono::nanoseconds(kWait), ready);
        } else {
          changed_.wait(lock, ready);
        }
      }
      if (stop_) return;
      if (ready()) {
        if (inputs_.empty()) {
          done = true;
        } else {
          input = inputs_.front();
          inputs_.pop_front();
          if (inputs_.empty()) {
            last = true;
          } else {
            const auto& now = input->video_stream_info();
            const auto& next = inputs_.front()->video_stream_info();
            last = now.frame_width != next.frame_width || now.frame_height != next.frame_height;
          }
        }
      }
    }
    if (done) {
      SendStatus(VideoFrame::CreateEOSFrame());
      return;
    }
    if (!input) {
      Deliver(&session);
      continue;
    }
    SendStatus(nullptr);
    if (!Decode(&session, input, last)) return;
  }
}

SbDecodeTarget HardwareVideoDecoder::GetCurrentDecodeTarget() {
  std::lock_guard<std::mutex> lock(frames_mutex_);
  // The renderer drops its references to frames that it is done with.
  while (frames_.size() > 1 && frames_.front()->HasOneRef()) {
    frames_.pop_front();
    shown_ = nullptr;
  }
  if (!frames_.empty() && frames_.front().get() != shown_) {
    shown_ = frames_.front().get();
    target_ = DecodeTargetUpdate(provider_, *shown_, target_);
  }
  return SbDecodeTargetIsValid(target_) ? DecodeTargetCopy(target_) : kSbDecodeTargetInvalid;
}
