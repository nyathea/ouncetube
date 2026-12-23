// Cobalt lays its page out again when the window changes size, but asks EGL for
// the size of the picture only once. It gets that size from a virtual function,
// whose entry in the table is replaced here. As in page_script.cc no code changes.
#include "render_size.h"

#include <EGL/egl.h>
#include <stdint.h>
#include <string.h>

#include "platform_egl.h"
#include "platform_window.h"
#include "starboard/common/log.h"

namespace {
// From the symbols of Cobalt 5.60.2, arm64, sbversion 15, qa.
constexpr uint8_t kBuildId[] = {0x3c, 0xd6, 0xae, 0x3e, 0xd0, 0x81, 0xdd, 0xa5};
constexpr size_t kBuildIdOffset = 0x40;      // Of the NRO header.
constexpr size_t kGetSizeEntry = 0x23c80f0;  // In DisplayRenderTargetEGL's table.
constexpr size_t kGetSize = 0x11f04e4;       // GetSize() const
constexpr size_t kSerialCounter = 0x24066b0; // RenderTarget::serial_counter_

struct RenderTarget {  // DisplayRenderTargetEGL
  void* table;
  int32_t references, serial;
  uint8_t state[16];
  EGLDisplay display;
  EGLSurface surface;
  int32_t width, height;
};
static_assert(sizeof(RenderTarget) == 0x38, "Cobalt's layout");

int32_t* g_serial_counter;

// On the drawing thread, first of all when it starts a frame.
const int32_t* GetSize(RenderTarget* target) {
  static int asked_width, asked_height, tries;
  int width, height;
  if (WindowSize(&width, &height) && (width != asked_width || height != asked_height) &&
      eglGetCurrentSurface(EGL_DRAW) == target->surface) {
    const int wanted_width = width, wanted_height = height;
    if (PlatformSurfaceResize(target->display, target->surface, &width, &height) || ++tries == 5) {
      asked_width = wanted_width;
      asked_height = wanted_height;
      tries = 0;
    }
    if (width != wanted_width || height != wanted_height)
      SB_LOG(ERROR) << "The picture did not become " << wanted_width << "x" << wanted_height;
    if (width != target->width || height != target->height) {
      target->width = width;
      target->height = height;
      // Skia keeps its own object, with the size, for each number.
      target->serial = __atomic_add_fetch(g_serial_counter, 1, __ATOMIC_SEQ_CST);
    }
    SB_LOG(INFO) << "Picture: " << width << "x" << height;
  }
  return &target->width;
}
}  // namespace

void RenderSizeInstall(const CobaltImage& image) {
  const uint64_t expected = reinterpret_cast<uint64_t>(image.base + kGetSize);
  if (kSerialCounter + 4 > image.size || memcmp(image.base + kBuildIdOffset, kBuildId, sizeof(kBuildId)) ||
      memcmp(image.base + kGetSizeEntry, &expected, sizeof(expected))) {
    SB_LOG(ERROR) << "Picture size: not for this build of Cobalt";
    return;
  }
  g_serial_counter = reinterpret_cast<int32_t*>(image.base + kSerialCounter);
  const auto function = &GetSize;
  memcpy(image.base + kGetSizeEntry, &function, sizeof(function));
}
