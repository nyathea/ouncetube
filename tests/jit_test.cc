// Random changes to two windows, checked page by page against a model, and
// code that runs after each change.
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

#include <map>
#include <random>

#include "code_memory.h"
#include "starboard/memory.h"

#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static sigjmp_buf g_jump;
static void Fault(int) { siglongjmp(g_jump, 1); }
static bool Reads(uint64_t at) {
  if (sigsetjmp(g_jump, 1)) return false;
  (void)*reinterpret_cast<volatile uint32_t*>(at);
  return true;
}
static bool Writes(uint64_t at) {
  if (sigsetjmp(g_jump, 1)) return false;
  volatile uint32_t* p = reinterpret_cast<volatile uint32_t*>(at);
  *p = *p;
  return true;
}
static int Runs(uint64_t at) {
  if (sigsetjmp(g_jump, 1)) return -1;
  return reinterpret_cast<int (*)()>(at)();
}

int main() {
  CHECK(!CodeMemoryReserve(1ULL << 32) && !CodeMemoryStart());
  setenv("COBALT_JIT", "1", 1);
  CHECK(CodeMemoryStart() && CodeMemoryEnabled());
  signal(SIGSEGV, Fault);
  signal(SIGBUS, Fault);
  constexpr uint64_t kWindow = 1ULL << 32, kPage = 0x1000, kPages = 1024;
  // As V8 does: take twice the size, give it back, and take a window there.
  void* twice = CodeMemoryReserve(2 * kWindow);
  CHECK(twice && !(reinterpret_cast<uint64_t>(twice) % kWindow) && CodeMemoryRelease(reinterpret_cast<uint64_t>(twice), 2 * kWindow));
  uint64_t windows[2];
  for (uint64_t& w : windows) w = reinterpret_cast<uint64_t>(CodeMemoryReserve(kWindow));
  CHECK(windows[0] == reinterpret_cast<uint64_t>(twice) && windows[1] == windows[0] + kWindow);
  CHECK(!CodeMemoryReserve(1 << 20) && !CodeMemoryContains(1));

  const int flags[] = {0, kSbMemoryMapProtectRead, kSbMemoryMapProtectReadWrite, kSbMemoryMapProtectRead | kSbMemoryMapProtectExec};
  struct Page { int flags = 0; uint32_t value = 0; };
  std::map<uint64_t, Page> model;
  std::mt19937 rng(7);
  uint32_t next = 1;
  for (int step = 0; step < 6000; ++step) {
    const uint64_t w = windows[rng() % 2];
    uint64_t from = rng() % kPages, count = 1 + rng() % 80;
    if (rng() % 3 == 0) from &= ~63ULL, count = 64;  // One of V8's chunks.
    const int f = flags[rng() % 4];
    CHECK(CodeMemoryProtect(w + from * kPage, count * kPage, f));
    for (uint64_t i = from; i < from + count; ++i) {
      const uint64_t at = w + i * kPage;
      Page& page = model[at];
      page.flags = f;
      if (f == kSbMemoryMapProtectReadWrite && rng() % 4 == 0) {
        page.value = 0x52800000 | (next++ & 0xFFFF) << 5;  // Returns the number.
        reinterpret_cast<uint32_t*>(at)[0] = page.value;
        reinterpret_cast<uint32_t*>(at)[1] = 0xD65F03C0;
        __builtin___clear_cache(reinterpret_cast<char*>(at), reinterpret_cast<char*>(at + 8));
      }
    }
    for (int i = 0; i < 40; ++i) {
      auto it = model.lower_bound(windows[rng() % 2] + rng() % kPages * kPage);
      if (it == model.end()) continue;
      const uint64_t at = it->first;
      const Page& page = it->second;
      CHECK(Reads(at) == (page.flags != 0));
      CHECK(Writes(at) == (page.flags == kSbMemoryMapProtectReadWrite));
      if (page.flags) CHECK(*reinterpret_cast<uint32_t*>(at) == page.value);
      if (page.flags & kSbMemoryMapProtectExec && page.value) CHECK(Runs(at) == static_cast<int>(page.value >> 5 & 0xFFFF));
    }
  }
  CHECK(!CodeMemoryProtect(windows[0], kPage, kSbMemoryMapProtectWrite | kSbMemoryMapProtectExec));
  CHECK(!CodeMemoryRelease(windows[0], kPage));
  // A window comes back empty.
  CHECK(CodeMemoryRelease(windows[0], kWindow) && !Reads(windows[0]));
  CHECK(reinterpret_cast<uint64_t>(CodeMemoryReserve(kWindow)) == windows[0]);
  CHECK(CodeMemoryProtect(windows[0], 64 * kPage, kSbMemoryMapProtectReadWrite));
  for (uint64_t i = 0; i < 64; ++i) CHECK(!*reinterpret_cast<uint32_t*>(windows[0] + i * kPage));
  CHECK(!Reads(windows[0] + 64 * kPage));
  CHECK(CodeMemoryRelease(windows[0], kWindow) && CodeMemoryRelease(windows[1], kWindow));
  puts("jit: ok");
}
