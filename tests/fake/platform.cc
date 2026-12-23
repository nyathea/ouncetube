#include <stdio.h>
#include "image.h"
#include "platform.h"
#include "starboard/event.h"
void PlatformLog(const char* text) { fputs(text, stderr); }
const char* PlatformRoot() { return "/tmp"; }
void PlatformThreadStarted(int) {}
void PlatformCreatingContext(bool) {}
void* PlatformAllocateImage(size_t) { return nullptr; }
uint8_t* PlatformMapImage(uint8_t*, size_t, size_t, size_t) { return nullptr; }
__attribute__((weak)) void SbEventHandle(const SbEvent*) {}
