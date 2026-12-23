#pragma once
#include <EGL/egl.h>
EGLDisplay PlatformEglDisplay();
EGLSurface PlatformEglSurface(EGLDisplay display, EGLConfig config, void* window, const EGLint* attributes);
EGLBoolean PlatformEglChooseConfig(EGLDisplay display, const EGLint* attributes, EGLConfig* configs, EGLint size,
                                   EGLint* count);
