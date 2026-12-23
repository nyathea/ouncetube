#include "egl_current.h"

#include <stdlib.h>

#include <atomic>

#include "frame_time.h"

namespace {
struct Binding {
  EGLDisplay display;
  EGLSurface draw, read;
  EGLContext context;  // What the driver has. Null: nothing.
  bool released;       // Cobalt gave it back.
  bool draws;
};
thread_local Binding t_binding;
// Another context could need the flush of a release to see shared textures.
std::atomic<int> g_contexts;

EGLBoolean Bind(EGLDisplay display, EGLSurface draw, EGLSurface read, EGLContext context) {
  FrameTimer timer(&g_frame_time.binds);
  ++g_frame_time.bind_count;
  const EGLBoolean ok = eglMakeCurrent(display, draw, read, context);
  if (ok) {
    Binding& b = t_binding;
    b.display = display;
    b.draw = draw;
    b.read = read;
    b.context = context;
    b.released = false;
  }
  return ok;
}
}  // namespace

EGLBoolean EglMakeCurrent(EGLDisplay display, EGLSurface draw, EGLSurface read, EGLContext context) {
  Binding& b = t_binding;
  if (b.context != EGL_NO_CONTEXT) {
    if (context == EGL_NO_CONTEXT && b.draws && g_contexts == 1) {
      b.released = true;
      ++g_frame_time.saved_binds;
      return EGL_TRUE;
    }
    if (context == b.context && display == b.display && draw == b.draw && read == b.read) {
      b.released = false;
      ++g_frame_time.saved_binds;
      return EGL_TRUE;
    }
  }
  return Bind(display, draw, read, context);
}

EGLContext EglGetCurrentContext() { return t_binding.released ? EGL_NO_CONTEXT : eglGetCurrentContext(); }
EGLDisplay EglGetCurrentDisplay() { return t_binding.released ? EGL_NO_DISPLAY : eglGetCurrentDisplay(); }
EGLSurface EglGetCurrentSurface(EGLint which) {
  return t_binding.released ? EGL_NO_SURFACE : eglGetCurrentSurface(which);
}
void EglContextCreated() { ++g_contexts; }
void EglThreadDraws() {
  static const bool keep = !getenv("COBALT_RELEASE");  // To compare in the test bed.
  t_binding.draws = keep;
}
void EglReleaseForReal() {
  if (t_binding.released) Bind(t_binding.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}
