// SbMemoryMap for Horizon: address space from the alias region, which needs no
// memory until SbMemoryProtect makes pages accessible.
#include <switch.h>

#include <algorithm>
#include <iterator>
#include <map>
#include <mutex>

#include "code_memory.h"
#include "memory.h"
#include "starboard/common/log.h"
#include "starboard/memory.h"

namespace {
constexpr u64 kPage = 0x1000;
std::mutex g_mutex;
std::map<u64, u64> g_free;  // Start to end, never adjacent.
u64 g_arena, g_arena_end;

u64 Info(InfoType type) {
  u64 value = 0;
  return R_SUCCEEDED(svcGetInfo(&value, type, CUR_PROCESS_HANDLE, 0)) ? value : 0;
}

// Takes one large unused range. Nothing else in the process maps there.
void CreateArena() {
  const u64 region = Info(InfoType_AliasRegionAddress), region_end = region + Info(InfoType_AliasRegionSize);
  constexpr u64 kAlign = 0x200000, kMost = 64ULL << 30;
  for (u64 at = region; at < region_end;) {
    MemoryInfo m;
    u32 page;
    if (R_FAILED(svcQueryMemory(&m, &page, at)) || m.addr + m.size <= at) break;
    const u64 begin = (std::max(m.addr, region) + kAlign - 1) & ~(kAlign - 1);
    const u64 end = std::min(m.addr + m.size, region_end) & ~(kAlign - 1);
    if (m.type == MemType_Unmapped && end > begin && end - begin > g_arena_end - g_arena) {
      g_arena = begin;
      g_arena_end = std::min(end, begin + kMost);
    }
    at = m.addr + m.size;
  }
  if (g_arena_end > g_arena) g_free[g_arena] = g_arena_end;
  SB_LOG(INFO) << "Address space for Cobalt: " << ((g_arena_end - g_arena) >> 30) << " GiB";
}

bool InArena(u64 address, u64 size) {
  return !(address & (kPage - 1)) && address >= g_arena && size <= g_arena_end - g_arena &&
         address <= g_arena_end - size;
}

u32 Permission(int flags) {
  if (flags & kSbMemoryMapProtectWrite) return Perm_Rw;
  return flags & kSbMemoryMapProtectRead ? Perm_R : Perm_None;
}

bool Protect(u64 address, u64 size, int flags) {
  const u32 permission = Permission(flags);
  if (permission != Perm_None) {
    // Skips pages that already have memory; new ones are zeroed.
    const Result rc = svcMapPhysicalMemory(reinterpret_cast<void*>(address), size);
    if (R_FAILED(rc)) {
      SB_LOG(ERROR) << "svcMapPhysicalMemory(" << size << "): " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
      return false;
    }
  }
  // Each call must cover pages of one state and permission.
  for (u64 at = address, end = address + size; at < end;) {
    MemoryInfo m;
    u32 page;
    if (R_FAILED(svcQueryMemory(&m, &page, at))) return false;
    const u64 next = std::min(end, m.addr + m.size);
    if (m.type != MemType_Unmapped && m.perm != permission) {
      const Result rc = svcSetMemoryPermission(reinterpret_cast<void*>(at), next - at, permission);
      if (R_FAILED(rc)) {
        SB_LOG(ERROR) << "svcSetMemoryPermission: " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
        return false;
      }
    }
    at = next;
  }
  return true;
}

void Release(u64 begin, u64 end) {
  auto next = g_free.lower_bound(begin);
  if (next != g_free.end() && next->first == end) {
    end = next->second;
    next = g_free.erase(next);
  }
  if (next != g_free.begin() && std::prev(next)->second == begin) {
    std::prev(next)->second = end;
  } else {
    g_free[begin] = end;
  }
}
}  // namespace

// Returns all that Cobalt did not, for the next program.
void MemoryReleaseAll() {
  std::lock_guard<std::mutex> lock(g_mutex);
  u64 at = g_arena;
  const auto release = [](u64 begin, u64 end) {
    if (begin >= end) return;
    const Result rc = svcUnmapPhysicalMemory(reinterpret_cast<void*>(begin), end - begin);
    if (R_FAILED(rc)) SB_LOG(ERROR) << "Memory left: " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
  };
  for (const auto& [begin, end] : g_free) {
    release(at, begin);
    at = end;
  }
  release(at, g_arena_end);
  g_free.clear();
  g_arena = g_arena_end = 0;
}

void* SbMemoryMap(int64_t size_bytes, int flags, const char*) {
  if (size_bytes <= 0 || flags & kSbMemoryMapProtectExec) return SB_MEMORY_MAP_FAILED;
  if (flags == kSbMemoryMapProtectReserved)
    if (void* window = CodeMemoryReserve(size_bytes)) return window;
  const u64 size = (size_bytes + kPage - 1) & ~(kPage - 1);
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_arena) CreateArena();
  for (auto it = g_free.begin(); it != g_free.end(); ++it) {
    const u64 begin = it->first, end = it->second;
    if (end - begin < size) continue;
    g_free.erase(it);
    if (begin + size < end) g_free[begin + size] = end;
    if (flags == kSbMemoryMapProtectReserved || Protect(begin, size, flags)) return reinterpret_cast<void*>(begin);
    svcUnmapPhysicalMemory(reinterpret_cast<void*>(begin), size);
    Release(begin, begin + size);
    break;
  }
  return SB_MEMORY_MAP_FAILED;
}

bool SbMemoryUnmap(void* pointer, int64_t size_bytes) {
  const u64 address = reinterpret_cast<u64>(pointer);
  if (size_bytes <= 0) return false;
  if (CodeMemoryContains(address)) return CodeMemoryRelease(address, size_bytes);
  const u64 size = (size_bytes + kPage - 1) & ~(kPage - 1);
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!InArena(address, size)) return false;
  const Result rc = svcUnmapPhysicalMemory(pointer, size);
  if (R_FAILED(rc)) {
    SB_LOG(ERROR) << "svcUnmapPhysicalMemory: " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
    return false;
  }
  Release(address, address + size);
  return true;
}

bool SbMemoryProtect(void* pointer, int64_t size_bytes, int flags) {
  if (size_bytes <= 0) return false;
  if (CodeMemoryContains(reinterpret_cast<u64>(pointer)))
    return CodeMemoryProtect(reinterpret_cast<u64>(pointer), size_bytes, flags);
  if (flags & kSbMemoryMapProtectExec) return false;
  const u64 size = (size_bytes + kPage - 1) & ~(kPage - 1);
  std::lock_guard<std::mutex> lock(g_mutex);
  return InArena(reinterpret_cast<u64>(pointer), size) && Protect(reinterpret_cast<u64>(pointer), size, flags);
}
