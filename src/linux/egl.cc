// The test bed has no screen: the window is a pbuffer, and frames become PPM
// pictures in $COBALT_FRAMES.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <stdio.h>
#include <stdlib.h>

#include <chrono>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "platform.h"
#include "platform_egl.h"
#include "platform_media.h"
#include "platform_window.h"

namespace {
// The surface has the largest size, and smaller pictures are in its corner.
constexpr int kMaxWidth = 3840, kMaxHeight = 2160;
}

void* PlatformOpenWindow(int* width, int* height) {
  // $COBALT_SIZES is a list of second:size, for example "0:3840x2160,8:1920x1080".
  // A "d" after it means docked, which larger sizes always are.
  *width = 1920;
  *height = 1080;
  const char* text = getenv("COBALT_SIZES");
  struct Change { double second; int width, height; bool docked; };
  std::vector<Change> changes;
  std::stringstream list(text ? text : "");
  for (std::string item; std::getline(list, item, ',');) {
    Change change;
    change.docked = item.back() == 'd';
    if (sscanf(item.c_str(), "%lf:%dx%d", &change.second, &change.width, &change.height) != 3) continue;
    if (change.width > 1920) change.docked = true;
    if (change.second > 0) {
      changes.push_back(change);
    } else {
      *width = change.width;
      *height = change.height;
      VideoSetDocked(change.docked);
    }
  }
  std::thread([changes] {
    const auto begin = std::chrono::steady_clock::now();
    for (const Change& change : changes) {
      std::this_thread::sleep_until(begin + std::chrono::duration<double>(change.second));
      WindowResized(change.width, change.height, change.docked);
    }
  }).detach();
  return const_cast<char*>("window");
}

EGLDisplay PlatformEglDisplay() {
  return eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
}

EGLSurface PlatformEglSurface(EGLDisplay display, EGLConfig config, void*, const EGLint*) {
  const EGLint size[] = {EGL_WIDTH, kMaxWidth, EGL_HEIGHT, kMaxHeight, EGL_NONE};
  return eglCreatePbufferSurface(display, config, size);
}

bool PlatformSurfaceResize(EGLDisplay, EGLSurface, int*, int*) { return true; }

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

int PlatformRefreshRate() {
  static const int rate = getenv("COBALT_HZ") ? atoi(getenv("COBALT_HZ")) : 60;
  return rate;
}

void PlatformFrameDone() {
  // Cobalt draws only when something changes. Keep the latest frame; a thread
  // writes it each second, if it is new, with the time in its name.
  static std::mutex mutex;
  static std::vector<unsigned char> latest;
  static int latest_width, latest_height;
  static const char* directory = getenv("COBALT_FRAMES");
  int width, height;
  if (!directory || !WindowSize(&width, &height)) return;
  std::vector<unsigned char> pixels(width * height * 4);
  GLint binding = 0;
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &binding);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
  glBindFramebuffer(GL_FRAMEBUFFER, binding);
  {
    std::lock_guard<std::mutex> lock(mutex);
    latest.swap(pixels);
    latest_width = width;
    latest_height = height;
  }
  static const int wait = getenv("COBALT_FRAME_MS") ? atoi(getenv("COBALT_FRAME_MS")) : 1000;
  static const bool started = (std::thread([] {
    for (int second = 1;; ++second) {
      std::this_thread::sleep_for(std::chrono::milliseconds(wait));
      std::vector<unsigned char> frame;
      int width, height;
      {
        std::lock_guard<std::mutex> lock(mutex);
        frame.swap(latest);
        width = latest_width;
        height = latest_height;
      }
      if (frame.empty()) continue;
      const std::string name = std::string(directory) + "/frame-" + (second < 10 ? "0" : "") + std::to_string(second);
      FILE* file = fopen((name + ".part").c_str(), "wb");
      if (!file) continue;
      fprintf(file, "P6 %d %d 255\n", width, height);
      std::vector<unsigned char> row(width * 3);
      for (int y = height - 1; y >= 0; --y) {
        for (int x = 0; x < width; ++x)
          for (int c = 0; c < 3; ++c) row[x * 3 + c] = frame[(y * width + x) * 4 + c];
        fwrite(row.data(), 1, row.size(), file);
      }
      fclose(file);
      rename((name + ".part").c_str(), (name + ".ppm").c_str());
    }
  }).detach(), true);
  (void)started;
}
