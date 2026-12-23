// Cobalt's one window, the whole screen.
#include "starboard/window.h"

#include <atomic>

#include "platform.h"
#include "platform_window.h"
#include "starboard/common/log.h"
#include "starboard/shared/starboard/media/key_system_supportability_cache.h"
#include "starboard/shared/starboard/media/mime_supportability_cache.h"

struct SbWindowPrivate {
  void* native;
  std::atomic<uint64_t> size;  // Width, then height in the low half.
};

namespace {
std::atomic<SbWindow> g_window{kSbWindowInvalid};
}

SbWindow CurrentWindow() { return g_window; }

bool WindowSize(int* width, int* height) {
  const SbWindow window = g_window;
  if (!SbWindowIsValid(window)) return false;
  const uint64_t size = window->size;
  *width = static_cast<int>(size >> 32);
  *height = static_cast<int>(size & 0xFFFFFFFF);
  return true;
}

bool WindowSetSize(int width, int height) {
  const SbWindow window = g_window;
  const uint64_t size = static_cast<uint64_t>(width) << 32 | static_cast<uint32_t>(height);
  if (!SbWindowIsValid(window) || window->size.exchange(size) == size) return false;
  SB_LOG(INFO) << "Window: " << width << "x" << height;
  // Which videos fit depends on the size.
  using namespace starboard::shared::starboard::media;
  MimeSupportabilityCache::GetInstance()->ClearCachedMimeSupportabilities();
  KeySystemSupportabilityCache::GetInstance()->ClearCache();
  return true;
}

SbWindow SbWindowCreate(const SbWindowOptions*) {
  static SbWindowPrivate window;  // The size that the options ask for is only a wish.
  int width = 0, height = 0;
  window.native = PlatformOpenWindow(&width, &height);
  if (!window.native) return kSbWindowInvalid;
  window.size = 0;
  g_window = &window;
  WindowSetSize(width, height);
  return &window;
}

bool SbWindowDestroy(SbWindow window) {
  g_window = kSbWindowInvalid;
  return SbWindowIsValid(window);
}

bool SbWindowGetSize(SbWindow window, SbWindowSize* size) {
  int width, height;
  if (!SbWindowIsValid(window) || !WindowSize(&width, &height)) return false;
  *size = {width, height, 1.0f};
  return true;
}

void* SbWindowGetPlatformHandle(SbWindow window) { return SbWindowIsValid(window) ? window->native : nullptr; }
float SbWindowGetDiagonalSizeInInches(SbWindow) { return 0.0f; }  // Unknown: often a TV.
