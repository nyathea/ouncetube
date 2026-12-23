// Linux test bed: runs the same image and Starboard code as the console.
#include "platform.h"

#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "crash.h"
#include "image.h"
#include "keys.h"

bool PlatformInitialize() {
  signal(SIGPIPE, SIG_IGN);
  StartKeys();
  return true;
}
void PlatformFinish() {}
void PlatformThreadStarted(int) {}
void PlatformCreatingContext(bool) {}
const char* PlatformRoot() {
  const char* root = getenv("COBALT_ROOT");
  return root ? root : "/cobalt";
}
void PlatformLog(const char* text) {
  if (write(2, text, strlen(text)) < 0) return;
}
void* PlatformAllocateImage(size_t size) {
  void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  return p == MAP_FAILED ? nullptr : p;
}
uint8_t* PlatformMapImage(uint8_t* memory, size_t file_size, size_t bss_size, size_t text_size) {
  const size_t size = file_size + bss_size;
  if (mprotect(memory, text_size, PROT_READ | PROT_EXEC)) return nullptr;
  InstallCrashReport(memory, size);
  __builtin___clear_cache(reinterpret_cast<char*>(memory), reinterpret_cast<char*>(memory + text_size));
  return memory;
}

int CobaltMain(int argc, char** argv);
int main(int argc, char** argv) { return CobaltMain(argc, argv); }
