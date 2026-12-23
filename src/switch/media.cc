// Sound through audout, and what the video hardware takes.
#include <pthread.h>
#include <switch.h>

#include <algorithm>

#include "platform.h"
#include "platform_media.h"
#include "starboard/common/log.h"

namespace {
alignas(0x1000) int16_t g_samples[kAudioPeriods][kAudioPeriod * 2];
AudioOutBuffer g_buffers[kAudioPeriods];
int g_next, g_queued;
static_assert(sizeof(g_samples[0]) == 0x1000, "audout wants whole pages");
}  // namespace

bool PlatformAudioOpen() {
  Result rc = audoutInitialize();
  if (R_SUCCEEDED(rc)) rc = audoutStartAudioOut();
  if (R_FAILED(rc)) {
    SB_LOG(ERROR) << "audout: " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
    return false;
  }
  if (audoutGetSampleRate() != kAudioRate || audoutGetChannelCount() != 2 || audoutGetPcmFormat() != PcmFormat_Int16) {
    SB_LOG(ERROR) << "audout: " << audoutGetSampleRate() << " Hz, " << audoutGetChannelCount() << " channels, format "
                  << audoutGetPcmFormat();
    return false;
  }
  return true;
}

bool PlatformAudioPlay(const int16_t* samples) {
  if (g_queued == kAudioPeriods) return false;
  AudioOutBuffer& buffer = g_buffers[g_next];
  std::copy(samples, samples + kAudioPeriod * 2, g_samples[g_next]);
  armDCacheFlush(g_samples[g_next], sizeof(g_samples[0]));
  buffer = {nullptr, g_samples[g_next], sizeof(g_samples[0]), sizeof(g_samples[0]), 0};
  if (R_FAILED(audoutAppendAudioOutBuffer(&buffer))) return false;
  g_next = (g_next + 1) % kAudioPeriods;
  ++g_queued;
  return true;
}

int PlatformAudioWait() {
  if (!g_queued) {
    svcSleepThread(5'000'000);  // The device refused; do not spin.
    return 0;
  }
  AudioOutBuffer* released = nullptr;
  u32 count = 0;
  int finished = 0;
  if (R_FAILED(audoutWaitPlayFinish(&released, &count, 100'000'000))) return 0;
  while (count && finished < g_queued) {
    ++finished;
    count = 0;
    if (R_FAILED(audoutGetReleasedAudioOutBuffer(&released, &count))) break;
  }
  g_queued -= finished;
  return finished;
}

// Below 0x3B the kernel lets a thread interrupt the others.
void PlatformThreadUrgent() {
  PlatformThreadStarted(0);
  svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2C);
}

void PlatformVideoPlaying(bool playing) { appletSetMediaPlaybackState(playing); }

bool PlatformVideoSupported(SbMediaVideoCodec codec, int width, int height) {
  if (codec != kSbMediaVideoCodecVp9 && codec != kSbMediaVideoCodecH264) return false;
  // One side can be 0 for "not said". Shorts are upright.
  if (!width || !height) return width <= 1920 && height <= 1080;
  return std::max(width, height) <= 1920 && std::min(width, height) <= 1080;
}

// Cobalt's player names its threads. The console has no names for them.
extern "C" int pthread_setname_np(pthread_t, const char*) { return 0; }
