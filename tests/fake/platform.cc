#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <string>

#include "image.h"
#include "platform.h"
#include "starboard/event.h"
void PlatformLog(const char* text) { fputs(text, stderr); }
const char* PlatformRoot() {
  const char* const root = getenv("TEST_ROOT");  // For a test that shares no files with those that run at the same time.
  return root ? root : "/tmp";
}
const char* PlatformRomFiles() {
  static const std::string files = std::string(PlatformRoot()) + "/rom";
  return files.c_str();
}
void PlatformThreadStarted(int) {}
void PlatformThreadEnd() {
  for (;;) syscall(SYS_exit, 0);
}
void PlatformCreatingContext(bool) {}
void* PlatformAllocateImage(size_t) { return nullptr; }
uint8_t* PlatformMapImage(uint8_t*, size_t, size_t, size_t) { return nullptr; }
__attribute__((weak)) void SbEventHandle(const SbEvent*) {}
