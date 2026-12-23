// The context stays with the drawing thread after a release, but another
// thread can have it once that thread ended, and textures keep their pixels.
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <stdio.h>

#include "frame_time.h"
#include "platform_egl.h"
#include "starboard/egl.h"
#include "starboard/thread.h"

#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); fflush(stdout); _exit(1); } } while (0)
#include <unistd.h>

namespace {
const SbEglInterface* egl = SbGetEglInterface();
void *display, *config, *context, *window, *null;

bool Current(void* surface) { return egl->eglMakeCurrent(display, surface, surface, context); }
bool Release() { return egl->eglMakeCurrent(display, nullptr, nullptr, nullptr); }

void* Draw(void*) {
  // Until its first frame a thread releases at once.
  CHECK(Current(window) && Release());
  CHECK(eglGetCurrentContext() == EGL_NO_CONTEXT);
  CHECK(Current(window));
  egl->eglSwapBuffers(display, window);
  CHECK(Release());
  CHECK(egl->eglGetCurrentContext() == nullptr && egl->eglGetCurrentDisplay() == nullptr);
  CHECK(egl->eglGetCurrentSurface(EGL_DRAW) == nullptr);
  CHECK(eglGetCurrentContext() == context);  // The driver still has it.

  g_frame_time = {};
  GLuint textures[8];
  for (GLuint& texture : textures) {  // As Cobalt does it.
    CHECK(Current(null));
    CHECK(egl->eglGetCurrentContext() == context && egl->eglGetCurrentSurface(EGL_DRAW) == null);
    const unsigned char pixel[4] = {static_cast<unsigned char>(&texture - textures), 2, 3, 255};
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    CHECK(Release() && Current(null) && Release());
  }
  printf("8 textures: %d binds, %d saved\n", g_frame_time.bind_count, g_frame_time.saved_binds);
  CHECK(g_frame_time.bind_count == 1 && g_frame_time.saved_binds == 31);
  CHECK(Current(window) && eglGetCurrentSurface(EGL_DRAW) == window);
  GLuint framebuffer;
  glGenFramebuffers(1, &framebuffer);
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  for (int i = 0; i < 8; ++i) {
    unsigned char pixel[4] = {};
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textures[i], 0);
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    CHECK(pixel[0] == i && pixel[1] == 2);
  }
  CHECK(glGetError() == GL_NO_ERROR && Release());
  return nullptr;
}
}  // namespace

int main() {
  display = egl->eglGetDisplay(0);
  CHECK(egl->eglInitialize(display, nullptr, nullptr));
  const EGLint wanted[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_NONE};
  EGLint count = 0;
  CHECK(egl->eglChooseConfig(display, wanted, &config, 1, &count) && count == 1);
  const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE}, size[] = {EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE};
  context = egl->eglCreateContext(display, config, nullptr, version);
  window = egl->eglCreatePbufferSurface(display, config, size);
  null = egl->eglCreatePbufferSurface(display, config, size);
  CHECK(context && window && null);
  CHECK(Current(null) && Release());  // Cobalt's main thread, before drawing.
  CHECK(eglGetCurrentContext() == EGL_NO_CONTEXT);
  for (int i = 0; i < 2; ++i) {  // And again after a restart of the drawing.
    const SbThread thread = SbThreadCreate(0, kSbThreadNoPriority, kSbThreadNoAffinity, true, "draw", Draw, nullptr);
    CHECK(SbThreadIsValid(thread) && SbThreadJoin(thread, nullptr));
    CHECK(Current(null) && Release());  // Not refused.
    CHECK(eglGetCurrentContext() == EGL_NO_CONTEXT);
  }
  CHECK(egl->eglDestroySurface(display, window) && egl->eglDestroyContext(display, context) && egl->eglTerminate(display));
  puts("egl_test: ok");
  fflush(stdout);
  _exit(0);
}
