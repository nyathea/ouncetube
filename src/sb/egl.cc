// Starboard's EGL table, on OunceVK (or Mesa in the test bed), with a log of
// the steps that can fail and of the first frames.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>

#include <atomic>

#include "egl_current.h"
#include "frame_time.h"
#include "platform.h"
#include "platform_egl.h"
#include "starboard/common/log.h"
#include "starboard/egl.h"

namespace {
const char* Text(const char* text) { return text ? text : "(none)"; }

EGLBoolean CopyBuffers(EGLDisplay display, EGLSurface surface, SbEglNativePixmapType target) {
  return eglCopyBuffers(display, surface, (EGLNativePixmapType)target);
}
EGLSurface CreatePixmapSurface(EGLDisplay display, EGLConfig config, SbEglNativePixmapType pixmap,
                               const EGLint* attributes) {
  return eglCreatePixmapSurface(display, config, (EGLNativePixmapType)pixmap, attributes);
}
EGLDisplay GetDisplay(SbEglNativeDisplayType) { return PlatformEglDisplay(); }

EGLBoolean Initialize(EGLDisplay display, EGLint* major, EGLint* minor) {
  SB_LOG(INFO) << "Opening the GPU...";
  const EGLBoolean ok = eglInitialize(display, major, minor);
  if (!ok) {
    SB_LOG(ERROR) << "eglInitialize failed";  // Cobalt reads the error code.
    return ok;
  }
  SB_LOG(INFO) << "EGL " << Text(eglQueryString(display, EGL_VERSION)) << ", "
               << Text(eglQueryString(display, EGL_VENDOR));
  return ok;
}

EGLSurface CreateWindowSurface(EGLDisplay display, EGLConfig config, SbEglNativeWindowType window,
                               const EGLint* attributes) {
  const EGLSurface surface = PlatformEglSurface(display, config, (void*)window, attributes);
  SB_LOG(INFO) << "Window surface: " << (surface == EGL_NO_SURFACE ? "failed" : "ok");
  return surface;
}

EGLContext CreateContext(EGLDisplay display, EGLConfig config, EGLContext share, const EGLint* attributes) {
  PlatformCreatingContext(true);
  const EGLContext context = eglCreateContext(display, config, share, attributes);
  PlatformCreatingContext(false);
  if (context != EGL_NO_CONTEXT) EglContextCreated();
  SB_LOG(INFO) << "Context: " << (context == EGL_NO_CONTEXT ? "failed" : "ok");
  return context;
}

EGLBoolean SwapBuffers(EGLDisplay display, EGLSurface surface) {
  static std::atomic<unsigned> count;
  const unsigned frame = ++count;
  if (frame == 1) {
    SB_LOG(INFO) << "GPU: " << Text(reinterpret_cast<const char*>(glGetString(GL_RENDERER))) << ", "
                 << Text(reinterpret_cast<const char*>(glGetString(GL_VERSION)));
  }
  EglThreadDraws();
  PlatformFrameDone();
  FrameTimeSwap();
  const EGLBoolean ok = eglSwapBuffers(display, surface);
  FrameTimeSwapped();
  if (!ok) SB_LOG(ERROR) << "eglSwapBuffers failed at frame " << frame;
  if (frame <= 3) SB_LOG(INFO) << "Frame " << frame;
  if (frame % 600 == 0) SB_LOG(INFO) << "Frame " << frame << ", usually every " << FrameTimeUsual() << " ms";
  return ok;
}

EGLBoolean DestroyContext(EGLDisplay display, EGLContext context) {
  EglReleaseForReal();
  return eglDestroyContext(display, context);
}
EGLBoolean DestroySurface(EGLDisplay display, EGLSurface surface) {
  EglReleaseForReal();
  return eglDestroySurface(display, surface);
}
EGLBoolean Terminate(EGLDisplay display) {
  EglReleaseForReal();
  return eglTerminate(display);
}

const SbEglInterface kInterface = {
    &PlatformEglChooseConfig,
    &CopyBuffers,
    &CreateContext,
    &eglCreatePbufferSurface,
    &CreatePixmapSurface,
    &CreateWindowSurface,
    &DestroyContext,
    &DestroySurface,
    &eglGetConfigAttrib,
    &eglGetConfigs,
    &EglGetCurrentDisplay,
    &EglGetCurrentSurface,
    &GetDisplay,
    &eglGetError,
    &eglGetProcAddress,
    &Initialize,
    &EglMakeCurrent,
    &eglQueryContext,
    &eglQueryString,
    &eglQuerySurface,
    &SwapBuffers,
    &Terminate,
    &eglWaitGL,
    &eglWaitNative,
    &eglBindTexImage,
    &eglReleaseTexImage,
    &eglSurfaceAttrib,
    &eglSwapInterval,
    &eglBindAPI,
    &eglQueryAPI,
    &eglCreatePbufferFromClientBuffer,
    &eglReleaseThread,
    &eglWaitClient,
    &EglGetCurrentContext,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
};
}  // namespace

const SbEglInterface* SbGetEglInterface() { return &kInterface; }
