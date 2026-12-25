#pragma once
bool PlatformInitialize();
// After Cobalt has stopped.
void PlatformFinish();
// The directory with libcobalt.img and what is saved, without a trailing slash.
const char* PlatformRoot();
// Where the files inside the NRO are, which all others know as ROM_FILES (see
// src/sb/rom_files.cc). Without a trailing slash.
#define ROM_FILES "/romfs"
const char* PlatformRomFiles();
void PlatformLog(const char* text);
void PlatformThreadStarted(int starboard_priority);
// Ends this thread at once: no destructors, and nothing is unlocked.
[[noreturn]] void PlatformThreadEnd();
// Around eglCreateContext: the threads that it starts work for this one.
void PlatformCreatingContext(bool creating);

// Gives the screen to Cobalt and returns the native window for EGL, or
// nullptr. The size is the picture's.
void* PlatformOpenWindow(int* width, int* height);
// The platform calls this when the screen has another size, or any time.
void WindowResized(int width, int height, bool docked);
// Before each frame is shown, on the drawing thread. The test bed keeps some as
// pictures.
void PlatformFrameDone();
// Of the screen now, in Hz: 60, or 120 with HighRefreshRate() where it is possible.
int PlatformRefreshRate();
