// The test bed's SbMemoryMap.
#include <sys/mman.h>

#include "code_memory.h"
#include "starboard/memory.h"

namespace {
int Protection(int flags) {
  return (flags & kSbMemoryMapProtectRead ? PROT_READ : 0) | (flags & kSbMemoryMapProtectWrite ? PROT_WRITE : 0) |
         (flags & kSbMemoryMapProtectExec ? PROT_EXEC : 0);
}
}  // namespace

void* SbMemoryMap(int64_t size, int flags, const char*) {
  if (size <= 0) return SB_MEMORY_MAP_FAILED;
  if (flags == kSbMemoryMapProtectReserved)
    if (void* window = CodeMemoryReserve(size)) return window;
  return mmap(nullptr, size, Protection(flags), MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
}
bool SbMemoryUnmap(void* address, int64_t size) {
  const uint64_t at = reinterpret_cast<uint64_t>(address);
  return CodeMemoryContains(at) ? CodeMemoryRelease(at, size) : !munmap(address, size);
}
bool SbMemoryProtect(void* address, int64_t size, int flags) {
  const uint64_t at = reinterpret_cast<uint64_t>(address);
  return CodeMemoryContains(at) ? CodeMemoryProtect(at, size, flags) : !mprotect(address, size, Protection(flags));
}
