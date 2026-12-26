#include "audio_output.h"

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <utility>

#include "../background/protocol.h"
#include "../loader/background.h"
#include "platform_media.h"
#include "starboard/common/log.h"
#include "starboard/common/time.h"

namespace {
enum { kNone, kOwn, kBackground } g_output;
int g_queued;
uint32_t g_finished;  // Of the background player.
uint32_t g_wait_us;
bool g_refused;  // The last period. It takes that later.
std::atomic<bool> g_shared, g_away;  // For AudioOutputAway(): the output is the background player's, and that plays by itself.
std::atomic<int64_t> g_asked_at;
static_assert(kBackgroundPeriod == kAudioPeriod);

bool Ask(const int16_t* samples, BackgroundSoundKind kind, BackgroundSoundState* state) {
  const int64_t now = starboard::CurrentMonotonicTime();
  if (BackgroundSound(samples, kind, state) && !state->broken) {
    g_wait_us = state->wait_us;
    g_away = state->away;
    g_asked_at = now;
    return true;
  }
  SB_LOG(ERROR) << "Audio output: the background player " << (state->broken ? "has none" : "is gone");
  BackgroundSoundFailed();
  g_output = kNone;
  g_shared = false;
  return false;
}
}  // namespace

bool AudioOutputOpen() {
  AudioOutputClose();
  g_queued = 0;
  BackgroundSoundState state = {};
  if (BackgroundHasSound() && Ask(nullptr, kSoundEnds, &state)) {
    g_output = kBackground;
    g_finished = state.finished;
  } else if (PlatformAudioOpen()) {
    g_output = kOwn;
  }
  g_shared = g_output == kBackground;
  SB_LOG(INFO) << "Audio output: " << (g_output == kBackground ? "the background player's" : g_output == kOwn ? "ok" : "FAILED");
  return g_output != kNone;
}

void AudioOutputClose() {
  if (g_output == kOwn) PlatformAudioClose();
  g_output = kNone;
  g_shared = false;
}

OutputAway AudioOutputAway(int64_t since) {
  if (!g_shared) return OutputAway::kNo;
  if (g_asked_at >= since) return g_away ? OutputAway::kYes : OutputAway::kNo;
  return starboard::CurrentMonotonicTime() - since < 200'000 ? OutputAway::kUnknown : OutputAway::kNo;
}

bool AudioOutputPlay(const int16_t* samples, bool sounds, bool runs_short) {
  if (g_output == kNone || (g_output == kBackground) != BackgroundHasSound()) {
    if (g_queued || !AudioOutputOpen()) return false;  // First what is queued.
  }
  BackgroundSoundState state = {};
  g_refused = g_output == kOwn ? !PlatformAudioPlay(samples) : !Ask(samples, !sounds ? kSoundSilent : runs_short ? kSoundRunsShort : kSoundPlays, &state) || !state.accepted;
  if (g_refused) return false;
  ++g_queued;
  return true;
}

// The background player needs a while to notice that the app stands still.
int AudioOutputPeriods() { return g_output == kBackground ? 5 : kAudioPeriods; }

int AudioOutputWait() {
  int count = 0;
  if (g_output == kOwn) {
    count = PlatformAudioWait();
  } else if (g_output == kNone || !g_queued) {  // Refused.
    usleep(5000);
    return std::exchange(g_queued, 0);
  } else {
    BackgroundSoundState state = {};
    for (const int64_t end = starboard::CurrentMonotonicTime() + (g_refused ? 10'000 : 100'000); !count && starboard::CurrentMonotonicTime() < end;) {
      usleep(std::clamp<uint32_t>(g_wait_us, 1000, 20000));
      if (!Ask(nullptr, kSoundPlays, &state)) return std::exchange(g_queued, 0);
      count = static_cast<int>(state.finished - g_finished);
      g_finished = state.finished;
    }
  }
  count = std::min(count, g_queued);
  g_queued -= count;
  return count;
}

void AudioOutputRest() {
  BackgroundSoundState state = {};
  if (g_output == kBackground) Ask(nullptr, kSoundEnds, &state);
  // So that there are never two, as the background player opens one of its own.
  if (g_output == kOwn && BackgroundHasSound()) AudioOutputClose();
}
