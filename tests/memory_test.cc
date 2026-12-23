// Random SbMemory calls against the kernel model, checked page by page.
#include <stdio.h>
#include <stdlib.h>
#include <map>
#include <random>
#include <vector>
#include "starboard/memory.h"
#include "switch.h"

static const u64 kBase = 0x1000000000, kSize = 0x2000000000;  // Alias region.
static std::map<u64, u32> pages;  // Mapped pages and their permission.
static u64 g_fail_after = ~0ULL;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

Result svcGetInfo(u64* out, u32 type, u32, u64) { *out = type == InfoType_AliasRegionAddress ? kBase : kSize; return 0; }
Result svcQueryMemory(MemoryInfo* m, u32*, u64 at) {
  at &= ~0xFFFULL;
  auto it = pages.find(at);
  if (it == pages.end()) {
    auto next = pages.upper_bound(at);
    u64 begin = 0;
    if (next != pages.begin()) begin = std::prev(next)->first + 0x1000;
    *m = {begin, (next == pages.end() ? 1ULL << 39 : next->first) - begin, MemType_Unmapped, 0, 0};
    return 0;
  }
  u64 begin = at, end = at + 0x1000;
  while (pages.count(begin - 0x1000) && pages[begin - 0x1000] == it->second) begin -= 0x1000;
  while (pages.count(end) && pages[end] == it->second) end += 0x1000;
  *m = {begin, end - begin, MemType_Normal, 0, it->second};
  return 0;
}
Result svcMapPhysicalMemory(void* p, u64 size) {
  if (g_fail_after < size) return 0xd001;
  for (u64 a = (u64)p; a < (u64)p + size; a += 0x1000) pages.emplace(a, Perm_Rw);
  return 0;
}
Result svcUnmapPhysicalMemory(void* p, u64 size) {
  for (u64 a = (u64)p; a < (u64)p + size; a += 0x1000) pages.erase(a);
  return 0;
}
Result svcSetMemoryPermission(void* p, u64 size, u32 perm) {
  auto first = pages.find((u64)p);
  if (first == pages.end()) return 0xd401;
  const u32 old = first->second;
  for (u64 a = (u64)p; a < (u64)p + size; a += 0x1000) if (!pages.count(a) || pages[a] != old) return 0xd401;
  for (u64 a = (u64)p; a < (u64)p + size; a += 0x1000) pages[a] = perm;
  return 0;
}

int main() {
  std::mt19937 rng(1);
  std::map<u64, int> model;  // Reserved pages: -1 untouched, else permission.
  struct Range { u64 at, size; };
  std::vector<Range> ranges;
  const int flags[] = {kSbMemoryMapProtectReserved, kSbMemoryMapProtectRead, kSbMemoryMapProtectReadWrite};
  const int perms[] = {Perm_None, Perm_R, Perm_Rw};
  for (int step = 0; step < 60000; ++step) {
    const int op = rng() % 10;
    if (op < 3 && ranges.size() < 60) {
      const u64 size = (1 + rng() % 64) * 0x1000; const int f = rng() % 3;
      void* p = SbMemoryMap(size - rng() % 0x1000, flags[f], "t");
      CHECK(p != SB_MEMORY_MAP_FAILED);
      for (u64 a = (u64)p; a < (u64)p + size; a += 0x1000) { CHECK(!model.count(a)); model[a] = f ? perms[f] : -1; }
      ranges.push_back({(u64)p, size});
    } else if (!ranges.empty()) {
      const size_t i = rng() % ranges.size(); Range r = ranges[i];
      const u64 n = r.size / 0x1000, from = rng() % n, count = 1 + rng() % (n - from);
      const u64 at = r.at + from * 0x1000, size = count * 0x1000;
      if (op < 7) {
        const int f = rng() % 3;
        CHECK(SbMemoryProtect((void*)at, size, flags[f]));
        for (u64 a = at; a < at + size; a += 0x1000) if (f || model[a] != -1) model[a] = perms[f];
      } else {
        CHECK(SbMemoryUnmap((void*)at, size));
        for (u64 a = at; a < at + size; a += 0x1000) model.erase(a);
        ranges.erase(ranges.begin() + i);
        if (at > r.at) ranges.push_back({r.at, at - r.at});
        if (at + size < r.at + r.size) ranges.push_back({at + size, r.at + r.size - at - size});
      }
    }
    if (step % 20) continue;
    size_t mapped = 0;
    for (auto& [a, want] : model) {
      auto it = pages.find(a);
      if (want == -1) CHECK(it == pages.end()); else { CHECK(it != pages.end() && it->second == (u32)want); ++mapped; }
    }
    CHECK(mapped == pages.size());
  }
  for (Range r : ranges) CHECK(SbMemoryUnmap((void*)r.at, r.size));
  CHECK(pages.empty());
  // All space is whole again; big reservations cost nothing; failure is clean.
  void* big = SbMemoryMap(60LL << 30, 0, "big");
  CHECK(big != SB_MEMORY_MAP_FAILED && pages.empty());
  CHECK(SbMemoryUnmap(big, 60LL << 30));
  g_fail_after = 0;
  CHECK(SbMemoryMap(0x4000, kSbMemoryMapProtectReadWrite, "x") == SB_MEMORY_MAP_FAILED);
  CHECK(SbMemoryMap(64LL << 30, 0, "big") != SB_MEMORY_MAP_FAILED);
  CHECK(!SbMemoryProtect(malloc(16), 0x1000, 1) && SbMemoryMap(0x1000, kSbMemoryMapProtectExec, "") == SB_MEMORY_MAP_FAILED);
  puts("memory: ok");
}
