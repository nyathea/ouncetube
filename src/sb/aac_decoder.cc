#include "aac_decoder.h"

#include <string.h>

#include "starboard/common/log.h"
#include "starboard/common/string.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/mem.h>
}

namespace {
constexpr int kMaxBad = 10;
constexpr int kFramesPerSample = 1024;

std::string Describe(int error) {
  char text[AV_ERROR_MAX_STRING_SIZE] = "";
  av_strerror(error, text, sizeof(text));
  return text;
}
}  // namespace

AacDecoder::AacDecoder(const starboard::shared::starboard::media::AudioStreamInfo& info)
    : info_(info), packet_(av_packet_alloc()), frame_(av_frame_alloc()), rate_(info.samples_per_second) {}

AacDecoder::~AacDecoder() {
  avcodec_free_context(&codec_);
  av_packet_free(&packet_);
  av_frame_free(&frame_);
}

void AacDecoder::Initialize(const OutputCB& output, const ErrorCB& error) {
  output_ = output;
  error_ = error;
}

bool AacDecoder::Open(const InputBuffer& first) {
  const AVCodec* decoder = avcodec_find_decoder(AV_CODEC_ID_AAC);
  codec_ = decoder ? avcodec_alloc_context3(decoder) : nullptr;
  if (!codec_) return false;
  codec_->sample_rate = info_.samples_per_second;
  codec_->thread_count = 1;
  av_channel_layout_default(&codec_->ch_layout, info_.number_of_channels);
  // Cobalt puts an ADTS header, which says it all, before each sample. Samples
  // without one need the stream's configuration.
  const bool adts = first.size() > 2 && first.data()[0] == 0xFF && (first.data()[1] & 0xF6) == 0xF0;
  const std::vector<uint8_t>& config = info_.audio_specific_config;
  if (!adts && !config.empty()) {
    codec_->extradata = static_cast<uint8_t*>(av_mallocz(config.size() + AV_INPUT_BUFFER_PADDING_SIZE));
    if (!codec_->extradata) return false;
    memcpy(codec_->extradata, config.data(), config.size());
    codec_->extradata_size = static_cast<int>(config.size());
  }
  const int result = avcodec_open2(codec_, decoder, nullptr);
  SB_LOG(INFO) << "AAC decoder, " << info_.samples_per_second << " Hz, " << info_.number_of_channels << " channels, "
               << (adts ? "ADTS" : "raw") << ": " << (result < 0 ? Describe(result) : "ok");
  return result >= 0;
}

void AacDecoder::Output(const starboard::scoped_refptr<DecodedAudio>& audio) {
  decoded_.push(audio);
  Schedule(output_);
}

void AacDecoder::Decode(const InputBuffers& buffers, const ConsumedCB& consumed) {
  Schedule(consumed);
  for (const auto& input : buffers) {
    if (ended_ || (!codec_ && !Open(*input))) {
      error_(kSbPlayerErrorDecode, "Cannot open the AAC decoder");
      return;
    }
    // A copy, as FFmpeg reads some bytes past the end.
    int result = av_new_packet(packet_, input->size());
    if (!result) {
      memcpy(packet_->data, input->data(), input->size());
      result = avcodec_send_packet(codec_, packet_);
      av_packet_unref(packet_);
    }
    const auto deliver = [&](int channels, int frames, uint8_t* const* planes) {
      starboard::scoped_refptr<DecodedAudio> audio =
          new DecodedAudio(channels, kSbMediaAudioSampleTypeFloat32, kSbMediaAudioFrameStorageTypeInterleaved,
                           input->timestamp(), channels * frames * static_cast<int>(sizeof(float)));
      float* out = audio->data_as_float32();
      for (int c = 0; c < channels; ++c) {
        const float* in = planes ? reinterpret_cast<const float*>(planes[c]) : nullptr;
        for (int i = 0; i < frames; ++i) out[i * channels + c] = in ? in[i] : 0.0f;
      }
      const auto& sample = input->audio_sample_info();
      audio->AdjustForDiscardedDurations(rate_, sample.discarded_duration_from_front,
                                         sample.discarded_duration_from_back);
      Output(audio);
    };
    while (result >= 0 && (result = avcodec_receive_frame(codec_, frame_)) >= 0) {
      bad_ = 0;
      if (frame_->format == AV_SAMPLE_FMT_FLTP && frame_->nb_samples > 0) {
        rate_ = frame_->sample_rate;
        deliver(frame_->ch_layout.nb_channels, frame_->nb_samples, frame_->extended_data);
      }
      av_frame_unref(frame_);
    }
    if (result == AVERROR(EAGAIN)) continue;
    // A damaged sample becomes silence, so that the video stays in time.
    SB_LOG(WARNING) << "AAC sample: " << Describe(result);
    if (++bad_ > kMaxBad) {
      error_(kSbPlayerErrorDecode, "Cannot decode AAC: " + Describe(result));
      return;
    }
    deliver(info_.number_of_channels, kFramesPerSample, nullptr);
  }
}

void AacDecoder::WriteEndOfStream() {
  ended_ = true;
  Output(new DecodedAudio);
}

starboard::scoped_refptr<AacDecoder::DecodedAudio> AacDecoder::Read(int* samples_per_second) {
  *samples_per_second = rate_;
  if (decoded_.empty()) return nullptr;
  const starboard::scoped_refptr<DecodedAudio> audio = decoded_.front();
  decoded_.pop();
  return audio;
}

void AacDecoder::Reset() {
  CancelPendingJobs();
  if (codec_) avcodec_flush_buffers(codec_);
  decoded_ = {};
  ended_ = false;
  bad_ = 0;
}
