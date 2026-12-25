#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <switch.h>

#include <atomic>

#include "platform.h"
#include "platform_egl.h"
#include "settings.h"
#include "starboard/common/log.h"

EGLDisplay PlatformEglDisplay() { return eglGetDisplay(EGL_DEFAULT_DISPLAY); }
EGLSurface PlatformEglSurface(EGLDisplay display, EGLConfig config, void* window, const EGLint* attributes) {
  return eglCreateWindowSurface(display, config, static_cast<NWindow*>(window), attributes);
}
EGLBoolean PlatformEglChooseConfig(EGLDisplay display, const EGLint* attributes, EGLConfig* configs, EGLint size,
                                   EGLint* count) {
  return eglChooseConfig(display, attributes, configs, size, count);
}

static std::atomic<int> g_refresh_rate{60};
int PlatformRefreshRate() { return g_refresh_rate; }

// The console decides about 120 Hz after the first frames, and again when it
// enters or leaves the dock.
void PlatformFrameDone() {
  static int frames = 0;
  static bool told = false;
  if (!HighRefreshRate() || (frames < 10 && ++frames < 10)) return;  // The driver is still opening the screen.
  u16 numerator = 1, denominator = 60;
  if (R_FAILED(nwindowGetPresentInterval(nwindowGetDefault(), &numerator, &denominator)) || !numerator) return;
  const int rate = denominator / numerator;
  if (rate < 30 || (g_refresh_rate.exchange(rate) == rate && told)) return;
  told = true;
  Vi2Display* display = nullptr;
  u32 hz = 0;
  bool vrr = false;
  if (R_SUCCEEDED(nwindowGetVi2Display(nwindowGetDefault(), &display))) vi2QueryDisplayRefreshRate(display, &hz, &vrr);
  SB_LOG(INFO) << "Screen: " << rate << " Hz (" << hz << (vrr ? ", variable)" : ", fixed)");
}

// The driver replaces the pictures of a window that changed only after it has
// shown one, and EGL reports that with the next one drawn. These are black.
bool PlatformSurfaceResize(EGLDisplay display, EGLSurface surface, int* width, int* height) {
  const int wanted_width = *width, wanted_height = *height;
  const auto fits = [&] {
    eglQuerySurface(display, surface, EGL_WIDTH, width);
    eglQuerySurface(display, surface, EGL_HEIGHT, height);
    return *width == wanted_width && *height == wanted_height;
  };
  if (fits()) return true;
  GLint framebuffer = 0;
  GLfloat color[4];
  GLboolean mask[4];
  const GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
  glGetFloatv(GL_COLOR_CLEAR_VALUE, color);
  glGetBooleanv(GL_COLOR_WRITEMASK, mask);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDisable(GL_SCISSOR_TEST);
  glClearColor(0, 0, 0, 1);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  bool ok = false;
  for (int i = 0; i < 8 && !ok; ++i) {
    glClear(GL_COLOR_BUFFER_BIT);
    if (!eglSwapBuffers(display, surface)) break;
    glClear(GL_COLOR_BUFFER_BIT);
    ok = fits();
  }
  glColorMask(mask[0], mask[1], mask[2], mask[3]);
  glClearColor(color[0], color[1], color[2], color[3]);
  if (scissor) glEnable(GL_SCISSOR_TEST);
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  return ok;
}

// OunceVK has this function but does not export its name.
extern "C" void glGetInternalformativ(unsigned target, unsigned format, unsigned name, int count, int* values) {
  using Function = void (*)(unsigned, unsigned, unsigned, int, int*);
  static const auto function = reinterpret_cast<Function>(eglGetProcAddress("glGetInternalformativ"));
  if (function) function(target, format, name, count, values);
}
