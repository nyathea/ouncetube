// Which context a thread uses. Cobalt binds and releases its context twice
// for every new texture. A release makes the driver send its work to the GPU
// and drop the window's buffers, so a row of thumbnails cost several frames.
// Here the thread that draws keeps the context after a release, until it
// needs another surface, destroys something or ends.
#pragma once
#include <EGL/egl.h>

EGLBoolean EglMakeCurrent(EGLDisplay display, EGLSurface draw, EGLSurface read, EGLContext context);
EGLContext EglGetCurrentContext();
EGLDisplay EglGetCurrentDisplay();
EGLSurface EglGetCurrentSurface(EGLint which);
void EglContextCreated();
void EglThreadDraws();       // This thread shows frames: it may keep the context.
void EglReleaseForReal();    // If Cobalt released it. Also when a thread ends.
