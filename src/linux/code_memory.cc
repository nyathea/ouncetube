// The test bed's memory for the JIT. It behaves as on the console: a block of
// code is gone while it changes, for $COBALT_JIT_GAP microseconds.
#include <fcntl.h>
#include <linux/falloc.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <atomic>

#include "code_memory.h"
#include "starboard/memory.h"

namespace {
// All memory is in one file, so that it can be mapped again. A pointer to it
// is its offset.
int g_file = -1;
std::atomic<uint64_t> g_next{0x1000};
long g_gap_us;
}  // namespace

bool PlatformCodeWindows(uint64_t* begin, uint64_t* end) {
  constexpr uint64_t kSize = 64ULL << 30, kAlign = 1ULL << 32;
  if (!getenv("COBALT_JIT")) return false;
  if (const char* us = getenv("COBALT_JIT_GAP")) g_gap_us = atol(us);
  g_file = memfd_create("code", 0);
  if (g_file < 0 || ftruncate(g_file, 1LL << 40)) return false;
  void* p = mmap(nullptr, kSize + kAlign, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (p == MAP_FAILED) return false;
  *begin = (reinterpret_cast<uint64_t>(p) + kAlign - 1) & ~(kAlign - 1);
  *end = *begin + kSize;
  return true;
}
void* PlatformCodeAllocate(uint64_t size) { return reinterpret_cast<void*>(g_next.fetch_add(size)); }
void PlatformCodeFree(void* memory, uint64_t size) {
  fallocate(g_file, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, reinterpret_cast<off_t>(memory), size);
}
bool PlatformCodeMap(uint64_t address, void* memory, uint64_t size, bool executable) {
  timespec start, now;
  clock_gettime(CLOCK_MONOTONIC, &start);
  do clock_gettime(CLOCK_MONOTONIC, &now);
  while ((now.tv_sec - start.tv_sec) * 1000000 + (now.tv_nsec - start.tv_nsec) / 1000 < g_gap_us);
  return mmap(reinterpret_cast<void*>(address), size, PROT_READ | (executable ? PROT_EXEC : PROT_WRITE),
              MAP_SHARED | MAP_FIXED, g_file, reinterpret_cast<off_t>(memory)) != MAP_FAILED;
}
bool PlatformCodeUnmap(uint64_t address, void*, uint64_t size) {
  return mmap(reinterpret_cast<void*>(address), size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED,
              -1, 0) != MAP_FAILED;
}
bool PlatformCodePermit(uint64_t address, uint64_t size, int flags) {
  return !mprotect(reinterpret_cast<void*>(address), size, (flags & kSbMemoryMapProtectRead ? PROT_READ : 0) | (flags & kSbMemoryMapProtectWrite ? PROT_WRITE : 0));
}
