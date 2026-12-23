// The parts of Cobalt's shared player that this port chooses.
#include "starboard/shared/starboard/player/filter/player_components.h"

#include "aac_decoder.h"
#include "platform_media.h"
#include "starboard/common/log.h"
#include "starboard/shared/opus/opus_audio_decoder.h"
#include "starboard/shared/starboard/player/filter/adaptive_audio_decoder_internal.h"
#include "starboard/shared/starboard/player/filter/audio_renderer_sink_impl.h"
#include "starboard/shared/starboard/player/filter/video_render_algorithm_impl.h"
#include "video_decoder.h"

namespace starboard::shared::starboard::player::filter {
namespace {
class HardwareFactory : public PlayerComponents::Factory {
  bool CreateSubComponents(const CreationParameters& parameters, std::unique_ptr<AudioDecoder>* audio_decoder,
                           std::unique_ptr<AudioRendererSink>* audio_sink, std::unique_ptr<VideoDecoder>* video_decoder,
                           std::unique_ptr<VideoRenderAlgorithm>* algorithm,
                           scoped_refptr<VideoRendererSink>* video_sink, std::string* error) override {
    if (parameters.audio_codec() != kSbMediaAudioCodecNone) {
      const auto create = [](const media::AudioStreamInfo& info, SbDrmSystem) -> std::unique_ptr<AudioDecoder> {
        if (info.codec == kSbMediaAudioCodecAac) {
          std::unique_ptr<AacDecoder> decoder(new AacDecoder(info));
          if (!decoder->is_valid()) return nullptr;
          return decoder;
        }
        if (info.codec != kSbMediaAudioCodecOpus) return nullptr;
        std::unique_ptr<opus::OpusAudioDecoder> decoder(new opus::OpusAudioDecoder(info));
        if (!decoder->is_valid()) return nullptr;
        return decoder;
      };
      // Always at the output's rate. AudioRendererPcm counts frames at that
      // rate, but turns them into time with the decoder's.
      const AdaptiveAudioDecoder::OutputFormatAdjustmentCallback adjust = [](SbMediaAudioSampleType*, SbMediaAudioFrameStorageType*, int* rate, int*) {
        *rate = kAudioRate;
      };
      audio_decoder->reset(
          new AdaptiveAudioDecoder(parameters.audio_stream_info(), parameters.drm_system(), create, adjust));
      audio_sink->reset(new AudioRendererSinkImpl);
    }
    if (parameters.video_codec() != kSbMediaVideoCodecNone) {
      video_decoder->reset(
          new HardwareVideoDecoder(parameters.video_codec(), parameters.decode_target_graphics_context_provider()));
      algorithm->reset(new VideoRenderAlgorithmImpl([] { return 60.0; }));
      *video_sink = nullptr;  // Cobalt draws the pictures itself.
    }
    return true;
  }
};
}  // namespace

std::unique_ptr<PlayerComponents::Factory> PlayerComponents::Factory::Create() {
  return std::unique_ptr<Factory>(new HardwareFactory);
}
bool PlayerComponents::Factory::OutputModeSupported(SbPlayerOutputMode mode, SbMediaVideoCodec, SbDrmSystem) {
  return mode == kSbPlayerOutputModeDecodeToTexture;
}
}  // namespace starboard::shared::starboard::player::filter
