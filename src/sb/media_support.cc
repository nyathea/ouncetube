// What the player can play: Opus, AAC, and what the hardware decodes, in SDR.
#include <stdlib.h>

#include <algorithm>
#include <atomic>

#include "platform_media.h"
#include "platform_window.h"
#include "settings.h"
#include "starboard/shared/media_session/playback_state.h"
#include "starboard/shared/starboard/media/media_support_internal.h"
#include "starboard/shared/starboard/media/media_util.h"
#include "starboard/configuration_constants.h"
#include "starboard/common/log.h"
#include "starboard/player.h"
#include "starboard/shared/starboard/media/key_system_supportability_cache.h"
#include "starboard/shared/starboard/media/mime_supportability_cache.h"

using starboard::shared::starboard::media::MimeType;

bool SbMediaIsAudioSupported(SbMediaAudioCodec codec, const MimeType*, int64_t bitrate) {
  // $COBALT_AAC, in the test bed: only that. YouTube prefers Opus.
  static const bool aac_only = getenv("COBALT_AAC") != nullptr;
  return ((codec == kSbMediaAudioCodecOpus && !aac_only) || codec == kSbMediaAudioCodecAac) &&
         bitrate <= kSbMediaMaxAudioBitrateInBitsPerSecond;
}

void VideoForgetAnswers() {
  starboard::shared::starboard::media::MimeSupportabilityCache::GetInstance()->ClearCachedMimeSupportabilities();
  starboard::shared::starboard::media::KeySystemSupportabilityCache::GetInstance()->ClearCache();
}

static std::atomic<bool> g_large_failed;
void VideoLargeFailed() {
  g_large_failed = true;
  VideoForgetAnswers();
  SB_LOG(ERROR) << "No videos above 1080p until the next start";
}

static std::atomic<bool> g_docked;
void VideoSetDocked(bool docked) {
  if (g_docked.exchange(docked) != docked) VideoForgetAnswers();
}
static int MostLines() { return g_docked ? CurrentSettings().quality_docked : 1080; }
std::string VideoLimit() { return std::to_string(MostLines()) + (CurrentSettings().quality_docked < 1080 ? " 1" : " 0"); }

bool HardwareVideoSupported(SbMediaVideoCodec codec, int width, int height, int fps) {
  if (codec != kSbMediaVideoCodecVp9 && codec != kSbMediaVideoCodecH264) return false;
  if (!width) width = height * 16 / 9;
  if (!height) height = width * 9 / 16;
  if (height > width) return width <= 1080 && height <= 1920;  // Shorts are upright.
  if (codec == kSbMediaVideoCodecH264) return width <= 1920 && height <= 1080;  // YouTube has no larger ones.
  if (g_large_failed && (width > 1920 || height > 1080)) return false;
  // libounce's VIDEO_DECODER_PIXEL_RATE: 3840x2160 at 30, 2560x1440 at 60.
  return width <= 3840 && height <= 2160 && int64_t{width} * height * fps <= 248832000;
}

bool SbMediaIsVideoSupported(SbMediaVideoCodec codec, const MimeType*, int profile, int, int depth,
                             SbMediaPrimaryId primaries, SbMediaTransferId transfer, SbMediaMatrixId matrix, int width,
                             int height, int64_t bitrate, int fps, bool) {
  if (depth != 8 || !starboard::shared::starboard::media::IsSDRVideo(depth, primaries, transfer, matrix)) return false;
  if (codec == kSbMediaVideoCodecVp9 && profile > 0) return false;     // 0 is 8 bits, 4:2:0.
  if (codec == kSbMediaVideoCodecH264 && profile > 100) return false;  // High is 100; above are 10 bits and 4:4:4.
  // Not more than the screen shows: YouTube would play 1440p on a 1080p one.
  int screen_width = 0, screen_height = 0;
  WindowSize(&screen_width, &screen_height);
  if (height <= width && (width > std::max(screen_width, 1920) || height > std::max(screen_height, 1080))) return false;
  // Shorts are upright. Wide videos have the name of a larger size than their lines.
  const int most = MostLines();
  if (std::min(width, height) > most || std::max(width, height) > (most * 16 + 8) / 9) return false;
  // Zero is "not said".
  return PlatformVideoSupported(codec, width, height, fps) && bitrate <= kSbMediaMaxVideoBitrateInBitsPerSecond &&
         fps <= 60;
}

namespace starboard::shared::media_session {
void UpdateActiveSessionPlatformPlaybackState(PlaybackState state) { PlatformVideoPlaying(state == kPlaying); }
}  // namespace starboard::shared::media_session

SbPlayerOutputMode SbPlayerGetPreferredOutputMode(const SbPlayerCreationParam* param) {
  return param ? kSbPlayerOutputModeDecodeToTexture : kSbPlayerOutputModeInvalid;
}
