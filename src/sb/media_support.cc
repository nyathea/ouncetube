// What the player can play: Opus, AAC, and what the hardware decodes, in SDR.
#include <stdlib.h>

#include <algorithm>

#include "platform_media.h"
#include "starboard/shared/media_session/playback_state.h"
#include "starboard/shared/starboard/media/media_support_internal.h"
#include "starboard/shared/starboard/media/media_util.h"
#include "starboard/configuration_constants.h"
#include "starboard/player.h"

using starboard::shared::starboard::media::MimeType;

bool SbMediaIsAudioSupported(SbMediaAudioCodec codec, const MimeType*, int64_t bitrate) {
  // $COBALT_AAC, in the test bed: only that. YouTube prefers Opus.
  static const bool aac_only = getenv("COBALT_AAC") != nullptr;
  return ((codec == kSbMediaAudioCodecOpus && !aac_only) || codec == kSbMediaAudioCodecAac) &&
         bitrate <= kSbMediaMaxAudioBitrateInBitsPerSecond;
}

bool SbMediaIsVideoSupported(SbMediaVideoCodec codec, const MimeType*, int profile, int, int depth,
                             SbMediaPrimaryId primaries, SbMediaTransferId transfer, SbMediaMatrixId matrix, int width,
                             int height, int64_t bitrate, int fps, bool) {
  if (depth != 8 || !starboard::shared::starboard::media::IsSDRVideo(depth, primaries, transfer, matrix)) return false;
  if (codec == kSbMediaVideoCodecVp9 && profile > 0) return false;     // 0 is 8 bits, 4:2:0.
  if (codec == kSbMediaVideoCodecH264 && profile > 100) return false;  // High is 100; above are 10 bits and 4:4:4.
  // Zero is "not said".
  return PlatformVideoSupported(codec, width, height) && bitrate <= kSbMediaMaxVideoBitrateInBitsPerSecond &&
         fps <= 60;
}

namespace starboard::shared::media_session {
void UpdateActiveSessionPlatformPlaybackState(PlaybackState state) { PlatformVideoPlaying(state == kPlaying); }
}  // namespace starboard::shared::media_session

SbPlayerOutputMode SbPlayerGetPreferredOutputMode(const SbPlayerCreationParam* param) {
  return param ? kSbPlayerOutputModeDecodeToTexture : kSbPlayerOutputModeInvalid;
}
