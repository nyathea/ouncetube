// The test bed has no screen: the window is a pbuffer, and frames become PPM
// pictures in $COBALT_FRAMES.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <stdio.h>
#include <stdlib.h>

#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "platform.h"
#include "platform_egl.h"

namespace {
constexpr int kWidth = 1920, kHeight = 1080;
}

void* PlatformOpenWindow(int* width, int* height) {
  *width = kWidth;
  *height = kHeight;
  return const_cast<char*>("window");
}

EGLDisplay PlatformEglDisplay() {
  return eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
}

EGLSurface PlatformEglSurface(EGLDisplay display, EGLConfig config, void*, const EGLint*) {
  const EGLint size[] = {EGL_WIDTH, kWidth, EGL_HEIGHT, kHeight, EGL_NONE};
  return eglCreatePbufferSurface(display, config, size);
}

EGLBoolean PlatformEglChooseConfig(EGLDisplay display, const EGLint* attributes, EGLConfig* configs, EGLint size,
                                   EGLint* count) {
  std::vector<EGLint> all;
  for (; *attributes != EGL_NONE; attributes += 2) {
    all.push_back(attributes[0]);
    all.push_back(attributes[0] == EGL_SURFACE_TYPE ? attributes[1] & ~EGL_WINDOW_BIT : attributes[1]);
  }
  all.push_back(EGL_NONE);
  return eglChooseConfig(display, all.data(), configs, size, count);
}

void PlatformFrameDone() {
  // Cobalt draws only when something changes. Keep the latest frame; a thread
  // writes it each second, if it is new, with the time in its name.
  static std::mutex mutex;
  static std::vector<unsigned char> latest;
  static const char* directory = getenv("COBALT_FRAMES");
  if (!directory) return;
  std::vector<unsigned char> pixels(kWidth * kHeight * 4);
  GLint binding = 0;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &binding);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glReadPixels(0, 0, kWidth, kHeight, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
  glBindFramebuffer(GL_FRAMEBUFFER, binding);
  {
    std::lock_guard<std::mutex> lock(mutex);
    latest.swap(pixels);
  }
  static const int wait = getenv("COBALT_FRAME_MS") ? atoi(getenv("COBALT_FRAME_MS")) : 1000;
  static const bool started = (std::thread([] {
    for (int second = 1;; ++second) {
      std::this_thread::sleep_for(std::chrono::milliseconds(wait));
      std::vector<unsigned char> frame;
      {
        std::lock_guard<std::mutex> lock(mutex);
        frame.swap(latest);
      }
      if (frame.empty()) continue;
      const std::string name = std::string(directory) + "/frame-" + (second < 10 ? "0" : "") + std::to_string(second);
      FILE* file = fopen((name + ".part").c_str(), "wb");
      if (!file) continue;
      fprintf(file, "P6 %d %d 255\n", kWidth, kHeight);
      std::vector<unsigned char> row(kWidth * 3);
      for (int y = kHeight - 1; y >= 0; --y) {
        for (int x = 0; x < kWidth; ++x)
          for (int c = 0; c < 3; ++c) row[x * 3 + c] = frame[(y * kWidth + x) * 4 + c];
        fwrite(row.data(), 1, row.size(), file);
      }
      fclose(file);
      rename((name + ".part").c_str(), (name + ".ppm").c_str());
    }
  }).detach(), true);
  (void)started;
}
