// Cobalt's one window, the whole screen.
#include "starboard/window.h"

#include <atomic>

#include "platform.h"
#include "platform_window.h"
#include "starboard/common/log.h"

struct SbWindowPrivate {
  void* native;
  int width, height;
};

namespace {
std::atomic<SbWindow> g_window{kSbWindowInvalid};
}

SbWindow CurrentWindow() { return g_window; }

SbWindow SbWindowCreate(const SbWindowOptions*) {
  static SbWindowPrivate window;  // The size that the options ask for is only a wish.
  window.native = PlatformOpenWindow(&window.width, &window.height);
  if (!window.native) return kSbWindowInvalid;
  SB_LOG(INFO) << "Window: " << window.width << "x" << window.height;
  g_window = &window;
  return &window;
}

bool SbWindowDestroy(SbWindow window) {
  g_window = kSbWindowInvalid;
  return SbWindowIsValid(window);
}

bool SbWindowGetSize(SbWindow window, SbWindowSize* size) {
  if (!SbWindowIsValid(window)) return false;
  *size = {window->width, window->height, 1.0f};
  return true;
}

void* SbWindowGetPlatformHandle(SbWindow window) { return SbWindowIsValid(window) ? window->native : nullptr; }
float SbWindowGetDiagonalSizeInInches(SbWindow) { return 0.0f; }  // Unknown: often a TV.
