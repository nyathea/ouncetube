#include "video_decoder.h"

#include <string.h>
#ifdef __SWITCH__
#include <switch.h>
#else
#include <switch2/video/decoder.h>
#endif

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

#include "avc.h"
#include "platform.h"
#include "platform_media.h"
#include "player_thread.h"
#include "starboard/common/log.h"
#include "starboard/common/string.h"
#include "starboard/common/time.h"
#include "starboard/shared/starboard/player/filter/video_render_algorithm_impl.h"

namespace {
constexpr size_t kMaxInputs = 8;
constexpr u32 kImages = 6;
constexpr u64 kWait = 5'000'000;                // ns
constexpr int64_t kStuck = 3'000'000;           // us
constexpr int64_t kLastFrameTimeout = 500'000;  // us
constexpr int kMaxErrors = 10;
constexpr int64_t kSuspended = 250'000;     // us, without a question from the screen.
constexpr int64_t kWaitsAtMost = 2'000'000;  // For the sound. Then a picture that is wrong is better than none.
constexpr int64_t kLateAtMost = 700'000;     // For the pictures themselves after that.
constexpr int64_t kInTime = 60'000;
constexpr int64_t kTurnsAbove = 300'000;     // Of the video. Less is not noticed.
constexpr int64_t kTurns = 220'000, kTurnStep = 15'000;

std::string Describe(Result rc) { return starboard::FormatString("%04d-%04d", 2000 + R_MODULE(rc), R_DESCRIPTION(rc)); }

// How to ask for pictures. Large VP9 ones in rows give 2111-2003 on the first
// and no more, as all AV1 does; the hardware writes those in the GPU's blocks.
struct Way {
  const char* name;
  ViddecTilingMode tiling;
  u64 max_sample_size;  // 0: libounce chooses.
};
constexpr Way kSmallWays[] = {{"rows", ViddecTilingMode_PitchLinear, 0}, {"blocks", ViddecTilingMode_BlockLinear, 0}};
constexpr Way kLargeWays[] = {{"blocks", ViddecTilingMode_BlockLinear, 0},
                              {"blocks, 4 MB samples", ViddecTilingMode_BlockLinear, 4 << 20},
                              {"rows, 4 MB samples", ViddecTilingMode_PitchLinear, 4 << 20}};
std::atomic<size_t> g_small_way, g_large_way;  // The last one that worked, or the first.
}  // namespace

// The hardware decoder for one size of picture. If it fails before the first
// picture, there can be another way to ask for them.
class HardwareVideoDecoder::Session {
 public:
  ~Session() { Close(); }

  Result Open(SbMediaVideoCodec codec, int width, int height, const std::vector<uint8_t>& parameters) {
    Close();
    large_ = width > 1920 || height > 1920 || (width > 1080 && height > 1080);
    const Way& way = large_ ? kLargeWays[WayIndex()] : kSmallWays[WayIndex()];
    const int64_t start = starboard::CurrentMonotonicTime();
    VideoDecoderConfig config = {};
    config.codec = codec == kSbMediaVideoCodecH264 ? ViddecCodec_H264 : ViddecCodec_Vp9;
    config.width = width;
    config.height = height;
    config.image_count = kImages;
    config.tiling = way.tiling;
    config.max_sample_size = way.max_sample_size;
    config.codec_config = parameters.data();
    config.codec_config_size = parameters.size();
    Result rc = videoDecoderCreate(&decoder_, &config);
    if (R_FAILED(rc)) {
      SB_LOG(WARNING) << "Video decoder with " << kImages << " images: " << Describe(rc);
      config.image_count = 4;
      rc = videoDecoderCreate(&decoder_, &config);
    }
    SB_LOG(INFO) << "Video decoder " << (config.codec == ViddecCodec_H264 ? "H.264 " : "VP9 ") << width << "x" << height
                 << " in " << way.name << ": " << (R_SUCCEEDED(rc) ? "ok" : Describe(rc)) << ", "
                 << (starboard::CurrentMonotonicTime() - start) / 1000 << " ms";
    if (R_FAILED(rc)) return rc;
    open_ = true;
    progress_ = starboard::CurrentMonotonicTime();
    pending_ = errors_ = pictures_ = 0;
    copy_time_ = 0;
    ended_ = false;
    return rc;
  }
  // Another way for the next Open(), or false if all were tried.
  bool NextWay() {
    const size_t count = large_ ? std::size(kLargeWays) : std::size(kSmallWays);
    if (++failed_ways_ >= count) return false;
    std::atomic<size_t>& way = large_ ? g_large_way : g_small_way;
    way = (way + 1) % count;
    return true;
  }
  bool large() const { return large_; }
  void Close() {
    if (open_) videoDecoderClose(&decoder_);
    if (open_ && pictures_)
      SB_LOG(INFO) << "Video decoder closed after " << pictures_ << " pictures, copied in " << copy_time_ / pictures_ << " us each";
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
    if (pending_) --pending_;
    progress_ = starboard::CurrentMonotonicTime();
    ended_ = frame.end_of_stream;
    starboard::scoped_refptr<Nv12Frame> copy;
    const int64_t start = progress_;
    if (frame.width && frame.height && frame.tiling == ViddecTilingMode_BlockLinear) {
      copy = new Nv12Frame(frame.timestamp_ns / 1000, frame.width, frame.height);
      const Result copied = videoDecoderCopyFrame(&decoder_, &frame, copy->y(), copy->stride, copy->uv(), copy->stride);
      if (R_FAILED(copied)) {
        ++errors_;
        SB_LOG(ERROR) << "Video picture " << frame.width << "x" << frame.height << ": " << Describe(copied);
        copy = nullptr;
      }
    } else if (frame.width && frame.height && frame.planes[0] && frame.planes[1]) {
      copy = new Nv12Frame(frame.timestamp_ns / 1000, frame.width, frame.height);
      for (int row = 0; row < copy->height; ++row)
        memcpy(copy->y() + row * copy->stride, frame.planes[0] + row * frame.pitches[0], copy->width);
      for (int row = 0; row < (copy->height + 1) / 2; ++row)
        memcpy(copy->uv() + row * copy->stride, frame.planes[1] + row * frame.pitches[1], copy->stride);
    }
    videoDecoderReleaseFrame(&decoder_, &frame);
    if (copy) {
      errors_ = 0;
      failed_ways_ = 0;
      copy_time_ += starboard::CurrentMonotonicTime() - start;
      if (++pictures_ == 1) SB_LOG(INFO) << "First video picture: " << copy->width << "x" << copy->height;
    }
    return copy;
  }

  bool open() const { return open_; }
  bool ended() const { return ended_; }
  int pending() const { return pending_; }
  int errors() const { return errors_; }
  bool works() const { return pictures_ > 0; }
  // Nothing follows an error on the first picture.
  bool broken() const { return !works() && errors_ > 0; }
  // Time without input, as in a pause, is not the hardware's fault.
  void Touch() { progress_ = starboard::CurrentMonotonicTime(); }
  int64_t idle() const { return starboard::CurrentMonotonicTime() - progress_; }

 private:
  size_t WayIndex() const { return large_ ? g_large_way : g_small_way; }

  ::VideoDecoder decoder_;
  bool large_ = false;
  size_t failed_ways_ = 0;
  int pictures_ = 0;
  int64_t copy_time_ = 0;
  bool open_ = false, ended_ = false;
  int pending_ = 0, errors_ = 0;
  int64_t progress_ = 0;
};

OutputAway (*HardwareVideoDecoder::away)(int64_t) = AudioOutputAway;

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
  std::lock_guard<std::mutex> lock(picked_mutex_);
  picked_ = nullptr;
  shown_ = -1;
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
  while (const auto frame = session->Get(0)) SendStatus(frame);
}

HardwareVideoDecoder::Outcome HardwareVideoDecoder::Submit(Session* session, const Input& input, bool last) {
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
        return kStop;
      }
    }
    const auto& info = input->video_stream_info();
    const Result rc = session->Open(codec_, info.frame_width, info.frame_height, parameters);
    if (R_FAILED(rc)) return Broken(session, "Cannot open the video decoder: " + Describe(rc));
  }
  session->Touch();
  for (;;) {
    if (Stopping()) return kStop;
    const Result rc = session->Submit(data, size, input->timestamp(), last);
    if (R_SUCCEEDED(rc)) break;
    if (rc != KERNELRESULT(TimedOut)) return Broken(session, "Cannot decode video: " + Describe(rc));
    Deliver(session);
    if (session->broken() || session->idle() > kStuck || session->errors() > kMaxErrors)
      return Broken(session, "The video decoder is stuck");
    svcSleepThread(1'000'000);
  }
  Deliver(session);
  if (session->broken()) return Broken(session, "The video decoder gives no pictures");
  if (!last) return kDone;
  // The rest of this stream, or of this size.
  while (!session->ended() && session->idle() < kLastFrameTimeout && session->errors() <= kMaxErrors) {
    if (Stopping()) return kStop;
    Deliver(session);
    if (session->broken()) return Broken(session, "The video decoder gives no pictures");
    if (!session->ended()) svcSleepThread(1'000'000);
  }
  session->Close();
  return kDone;
}

HardwareVideoDecoder::Outcome HardwareVideoDecoder::Broken(Session* session, const std::string& message) {
  if (!session->works()) {
    session->Close();
    if (session->NextWay()) {
      SB_LOG(WARNING) << message << ". Trying another way";
      return kAgain;
    }
    if (session->large()) VideoLargeFailed();
  }
  Fail(message);
  return kStop;
}

bool HardwareVideoDecoder::Decode(Session* session, const Input& input, bool last) {
  if (!session->open()) first_.clear();
  if (!session->works()) first_.push_back(input);
  Outcome outcome = Submit(session, input, last);
  if (outcome == kAgain) return Again(session, last);
  if (session->works()) first_.clear();
  return outcome == kDone;
}

// From the first sample, which is a key frame.
bool HardwareVideoDecoder::Again(Session* session, bool last) {
  Outcome outcome;
  do {
    outcome = kDone;
    for (size_t i = 0; i < first_.size() && outcome == kDone; ++i)
      outcome = Submit(session, first_[i], last && i + 1 == first_.size());
  } while (outcome == kAgain);
  if (session->works()) first_.clear();
  return outcome == kDone;
}

// The hardware must know which sample is the last one, so each waits for the
// next. A change of size ends one hardware stream and starts another.
void HardwareVideoDecoder::Run() {
  Session session;
  first_.clear();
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
      if (session.works()) first_.clear();
      if (session.broken()) {
        const Outcome outcome = Broken(&session, "The video decoder gives no pictures");
        if (outcome == kStop || !Again(&session, false)) return;
      }
      continue;
    }
    SendStatus(nullptr);
    if (!Decode(&session, input, last)) return;
  }
}

SbDecodeTarget HardwareVideoDecoder::GetCurrentDecodeTarget() {
  std::lock_guard<std::mutex> lock(picked_mutex_);
  LookWhoPlays();
  const int64_t now = starboard::CurrentMonotonicTime();
  const bool is_new = picked_ != nullptr;
  if (is_new) {
    const bool was_away = away_since_ && now - away_until_ < kWaitsAtMost;
    if (away(resumed_at_) != OutputAway::kYes) away_since_ = 0;  // Else it goes on without waiting.
    if (was_away && (!last_ || std::abs(picked_->timestamp() - last_->timestamp()) > kTurnsAbove)) {
      const auto& next = static_cast<const Nv12Frame&>(*picked_);
      const auto* const last = static_cast<const Nv12Frame*>(last_.get());
      if (!last || (last->width == next.width && last->height == next.height)) {
        from_ = last_;
        mixed_ = new Nv12Frame(next.timestamp(), next.width, next.height);
        turns_since_ = now;
      }
    }
    if (shown_at_ && now - shown_at_ > 100'000)
      SB_LOG(INFO) << "The picture stood still for " << (now - shown_at_) / 1000 << " ms, then " << (picked_->timestamp() - last_->timestamp()) / 1000
                   << " ms later in the video" << (was_away ? ", where the background player was" : "");
    shown_at_ = now;
    shown_ = picked_->timestamp();
    last_ = picked_;
    picked_ = nullptr;
  }
  if (mixed_ && now - turns_since_ >= kTurns) {
    mixed_ = nullptr;
    from_ = nullptr;
    target_ = DecodeTargetUpdate(provider_, static_cast<const Nv12Frame&>(*last_), target_);
  } else if (mixed_ && (is_new || now - mixed_at_ >= kTurnStep)) {
    mixed_at_ = now;
    Nv12Mix(static_cast<const Nv12Frame*>(from_.get()), static_cast<const Nv12Frame&>(*last_), static_cast<int>((now - turns_since_) * 256 / kTurns), mixed_.get());
    target_ = DecodeTargetUpdate(provider_, *mixed_, target_);
  } else if (is_new) {
    target_ = DecodeTargetUpdate(provider_, static_cast<const Nv12Frame&>(*last_), target_);
  }
  return SbDecodeTargetIsValid(target_) ? DecodeTargetCopy(target_) : kSbDecodeTargetInvalid;
}

// With picked_mutex_, whenever the screen asks.
void HardwareVideoDecoder::LookWhoPlays() {
  const int64_t now = starboard::CurrentMonotonicTime();
  if (asked_at_ && now - asked_at_ > kSuspended) resumed_at_ = now;
  asked_at_ = now;
  if (away(resumed_at_) != OutputAway::kYes) return;
  if (!away_since_) away_since_ = now;
  away_until_ = now;
}

// With picked_mutex_. Whether `next` must not be seen yet.
bool HardwareVideoDecoder::Waits(const VideoFrame& next, starboard::shared::starboard::player::filter::MediaTimeProvider* time) {
  const int64_t now = starboard::CurrentMonotonicTime();
  const OutputAway is_away = away(resumed_at_);
  if (is_away == OutputAway::kUnknown) return true;
  if (is_away == OutputAway::kYes) return now - away_since_ < kWaitsAtMost;
  if (!away_since_ || now - away_until_ > kLateAtMost) return false;
  bool playing, ended, underflow;
  double rate;
  return next.timestamp() < time->GetCurrentMediaTime(&playing, &ended, &underflow, &rate) - kInTime;
}

// Cobalt's choice, told to the decoder. The decoder cannot choose: after a seek
// it starts at a key frame, and only the renderer knows which pictures come
// before the position and must not be seen.
class HardwareVideoDecoder::Algorithm : public starboard::shared::starboard::player::filter::VideoRenderAlgorithm {
 public:
  explicit Algorithm(HardwareVideoDecoder* decoder) : decoder_(decoder) {}
  // There is no sink, so nobody else wants to draw.
  void Render(MediaTimeProvider* time, std::list<starboard::scoped_refptr<VideoFrame>>* frames,
              VideoRendererSink::DrawFrameCB) override {
    {
      std::lock_guard<std::mutex> lock(decoder_->picked_mutex_);
      decoder_->LookWhoPlays();
    }
    cobalt_.Render(time, frames, [this, time](const starboard::scoped_refptr<VideoFrame>& frame, int64_t) {
      std::lock_guard<std::mutex> lock(decoder_->picked_mutex_);
      if (frame->timestamp() != decoder_->shown_ && !decoder_->Waits(*frame, time)) decoder_->picked_ = frame;
      return VideoRendererSink::kNotReleased;
    });
  }
  void Seek(int64_t to) override { cobalt_.Seek(to); }
  int GetDroppedFrames() override { return cobalt_.GetDroppedFrames(); }

 private:
  HardwareVideoDecoder* const decoder_;
  starboard::shared::starboard::player::filter::VideoRenderAlgorithmImpl cobalt_{[] { return static_cast<double>(PlatformRefreshRate()); }};
};

std::unique_ptr<starboard::shared::starboard::player::filter::VideoRenderAlgorithm>
HardwareVideoDecoder::CreateAlgorithm() {
  return std::unique_ptr<starboard::shared::starboard::player::filter::VideoRenderAlgorithm>(new Algorithm(this));
}
