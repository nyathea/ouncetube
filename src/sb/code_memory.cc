#include "code_memory.h"

#include <time.h>

#include <algorithm>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include "starboard/common/log.h"
#include "starboard/memory.h"

namespace {
constexpr uint64_t kPage = 0x1000, kWindow = 1ULL << 32;
// V8 asks for its data 256 KiB at a time. Mappings are limited in number, so
// each one takes the pages up to the next multiple of this as well.
constexpr uint64_t kChunk = 0x40000, kGroup = 0x200000;
constexpr int kReadWrite = kSbMemoryMapProtectReadWrite;

struct Mapping {
  uint64_t size;
  std::shared_ptr<void> memory;  // Of this mapping and those split from it.
  uint64_t offset;               // Into the memory.
  bool executable;
  std::vector<uint8_t> access;   // Of each page, while writable.
  char* source() const { return static_cast<char*>(memory.get()) + offset; }
};
typedef std::map<uint64_t, Mapping> Mappings;

std::mutex g_mutex;
bool g_enabled;
uint64_t g_begin, g_end;
std::map<uint64_t, uint64_t> g_windows;  // Start to size.
Mappings g_mappings;
unsigned g_swaps;
uint64_t g_swap_ns, g_longest_ns;

uint64_t Now() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000000000ULL + t.tv_nsec;
}

// Changes the access of pages [from, to) of a writable mapping.
bool Permit(uint64_t at, Mapping* m, uint64_t from, uint64_t to, int flags) {
  for (uint64_t i = from; i < to;) {
    uint64_t next = i + 1;
    while (next < to && m->access[next] == m->access[i]) ++next;
    if (m->access[i] != flags) {
      if (!PlatformCodePermit(at + i * kPage, (next - i) * kPage, flags)) return false;
      std::fill(m->access.begin() + i, m->access.begin() + next, static_cast<uint8_t>(flags));
    }
    i = next;
  }
  return true;
}

// A new mapping is writable everywhere. Gives its pages the access they had.
bool Restore(uint64_t at, Mapping* m) {
  std::vector<uint8_t> want(m->size / kPage, kReadWrite);
  want.swap(m->access);
  for (uint64_t i = 0; i < want.size();) {
    uint64_t next = i + 1;
    while (next < want.size() && want[next] == want[i]) ++next;
    if (!Permit(at, m, i, next, want[i])) return false;
    i = next;
  }
  return true;
}

bool Unmap(uint64_t at, Mapping* m) {
  return (m->executable || Permit(at, m, 0, m->access.size(), kReadWrite)) &&
         PlatformCodeUnmap(at, m->source(), m->size);
}

// Makes a mapping start at the address, which is inside or outside of one.
bool SplitAt(uint64_t address) {
  auto it = g_mappings.upper_bound(address);
  if (it == g_mappings.begin()) return true;
  --it;
  Mapping& low = it->second;
  const uint64_t at = it->first, part = address - at;
  if (!part || part >= low.size) return true;
  const std::vector<uint8_t> access = low.access;
  if (!Unmap(at, &low)) return false;
  Mapping high = {low.size - part, low.memory, low.offset + part, low.executable, {}};
  low.size = part;
  if (!low.executable) {
    low.access.assign(access.begin(), access.begin() + part / kPage);
    high.access.assign(access.begin() + part / kPage, access.end());
  }
  Mapping& added = g_mappings.emplace(address, high).first->second;
  return PlatformCodeMap(at, low.source(), low.size, low.executable) &&
         PlatformCodeMap(address, added.source(), added.size, added.executable) &&
         (low.executable || (Restore(at, &low) && Restore(address, &added)));
}

bool Swap(uint64_t at, Mapping* m) {
  const uint64_t start = Now();
  if (!Unmap(at, m) || !PlatformCodeMap(at, m->source(), m->size, !m->executable)) return false;
  m->executable = !m->executable;
  m->access.assign(m->executable ? 0 : m->size / kPage, kReadWrite);
  const uint64_t ns = Now() - start;
  g_swap_ns += ns;
  g_longest_ns = std::max(g_longest_ns, ns);
  if (++g_swaps % 500 == 0)
    SB_LOG(INFO) << "JIT: " << g_swaps << " changes of code blocks, " << g_swap_ns / g_swaps / 1000 << " us each, longest "
                 << g_longest_ns / 1000 << " us, " << g_mappings.size() << " mappings";
  return true;
}

bool Add(uint64_t at, uint64_t size) {
  void* memory = PlatformCodeAllocate(size);
  if (!memory) return false;
  Mapping m = {size, std::shared_ptr<void>(memory, [size](void* p) { PlatformCodeFree(p, size); }), 0, false,
               std::vector<uint8_t>(size / kPage, kReadWrite)};
  if (!PlatformCodeMap(at, memory, size, false)) return false;
  g_mappings.emplace(at, std::move(m));
  return true;
}

bool Protect(uint64_t at, uint64_t end, int flags) {
  const bool executable = flags & kSbMemoryMapProtectExec;
  while (at < end) {
    auto next = g_mappings.upper_bound(at);
    auto it = next == g_mappings.begin() ? g_mappings.end() : std::prev(next);
    if (it == g_mappings.end() || it->first + it->second.size <= at) {
      const uint64_t gap = next == g_mappings.end() ? g_end : next->first;
      uint64_t stop = std::min(end, gap);
      if (flags != kSbMemoryMapProtectReserved) {
        uint64_t most = stop;
        if (stop - at == kChunk && !(at & (kChunk - 1)))
          most = std::max(stop, std::min(gap, (at + kGroup) & ~(kGroup - 1)));
        if (!Add(at, most - at)) return false;
        Mapping& m = g_mappings[at];
        if (!Permit(at, &m, (stop - at) / kPage, m.access.size(), kSbMemoryMapProtectReserved)) return false;
        continue;  // It has a mapping now.
      }
      at = stop;
      continue;
    }
    const uint64_t stop = std::min(end, it->first + it->second.size);
    if (it->second.executable != executable) {
      if (!SplitAt(at) || !SplitAt(stop)) return false;
      it = g_mappings.find(at);
      if (!Swap(at, &it->second)) return false;
    }
    if (!executable && !Permit(it->first, &it->second, (at - it->first) / kPage, (stop - it->first) / kPage, flags))
      return false;
    at = stop;
  }
  return true;
}
}  // namespace

bool CodeMemoryStart() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_enabled) return true;
  // Try all of it once: a system without a part of this gets no JIT.
  if (!PlatformCodeWindows(&g_begin, &g_end)) return false;
  const uint32_t code[] = {0x52800540, 0xD65F03C0};  // Returns 42.
  bool works = Protect(g_begin, g_begin + 2 * kPage, kReadWrite);
  if (works) {
    uint32_t* const start = reinterpret_cast<uint32_t*>(g_begin);
    std::copy(code, code + 2, start);
    __builtin___clear_cache(reinterpret_cast<char*>(start), reinterpret_cast<char*>(start + 2));
    works = Protect(g_begin, g_begin + kPage, kSbMemoryMapProtectRead | kSbMemoryMapProtectExec) &&
            reinterpret_cast<int (*)()>(start)() == 42 &&
            Protect(g_begin, g_begin + kPage, kReadWrite) && start[0] == code[0];
  }
  for (auto it = g_mappings.begin(); it != g_mappings.end(); it = g_mappings.erase(it))
    works = Unmap(it->first, &it->second) && works;
  g_enabled = works;
  return works;
}

bool CodeMemoryEnabled() { return g_enabled; }

void* CodeMemoryReserve(uint64_t size) {
  if (!g_enabled || (size != kWindow && size != 2 * kWindow)) return nullptr;
  std::lock_guard<std::mutex> lock(g_mutex);
  uint64_t at = g_begin;
  for (const auto& window : g_windows) {
    if (window.first - at >= size) break;
    at = window.first + window.second;
  }
  if (g_end - at < size) return nullptr;
  g_windows[at] = size;
  return reinterpret_cast<void*>(at);
}

bool CodeMemoryContains(uint64_t address) { return g_enabled && address >= g_begin && address < g_end; }

bool CodeMemoryProtect(uint64_t address, uint64_t size, int flags) {
  const int both = kSbMemoryMapProtectWrite | kSbMemoryMapProtectExec;
  if (address & (kPage - 1) || (flags & both) == both || size > g_end - address) return false;
  if (flags & kSbMemoryMapProtectWrite) flags = kReadWrite;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (Protect(address, address + ((size + kPage - 1) & ~(kPage - 1)), flags)) return true;
  SB_LOG(ERROR) << "JIT: cannot change " << size << " bytes to " << flags << ", " << g_mappings.size() << " mappings";
  return false;
}

bool CodeMemoryRelease(uint64_t address, uint64_t size) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto window = g_windows.find(address);
  if (window == g_windows.end() || window->second != size) return false;  // V8 releases whole windows.
  bool ok = true;
  auto it = g_mappings.lower_bound(address);
  while (it != g_mappings.end() && it->first < address + size) {
    if (Unmap(it->first, &it->second)) {
      it = g_mappings.erase(it);
    } else {
      ok = false;
      ++it;
    }
  }
  if (ok) g_windows.erase(window);
  return ok;
}
