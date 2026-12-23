#pragma once
#include <EGL/egl.h>
EGLDisplay PlatformEglDisplay();
EGLSurface PlatformEglSurface(EGLDisplay display, EGLConfig config, void* window, const EGLint* attributes);
EGLBoolean PlatformEglChooseConfig(EGLDisplay display, const EGLint* attributes, EGLConfig* configs, EGLint size,
                                   EGLint* count);
// Makes the window's surface, which is current, as large as the window. Gives
// the size that it has then, and whether that is the wanted one.
bool PlatformSurfaceResize(EGLDisplay display, EGLSurface surface, int* width, int* height);
