#include <EGL/egl.h>
#include <switch.h>

#include "platform.h"
#include "platform_egl.h"

EGLDisplay PlatformEglDisplay() { return eglGetDisplay(EGL_DEFAULT_DISPLAY); }
EGLSurface PlatformEglSurface(EGLDisplay display, EGLConfig config, void* window, const EGLint* attributes) {
  return eglCreateWindowSurface(display, config, static_cast<NWindow*>(window), attributes);
}
EGLBoolean PlatformEglChooseConfig(EGLDisplay display, const EGLint* attributes, EGLConfig* configs, EGLint size,
                                   EGLint* count) {
  return eglChooseConfig(display, attributes, configs, size, count);
}
void PlatformFrameDone() {}

// OunceVK has this function but does not export its name.
extern "C" void glGetInternalformativ(unsigned target, unsigned format, unsigned name, int count, int* values) {
  using Function = void (*)(unsigned, unsigned, unsigned, int, int*);
  static const auto function = reinterpret_cast<Function>(eglGetProcAddress("glGetInternalformativ"));
  if (function) function(target, format, name, count, values);
}
