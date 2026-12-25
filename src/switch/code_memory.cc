// Memory for V8's JIT through kaiHEN: pages of our heap, mapped writable or
// executable at the address that V8 uses.
#include "code_memory.h"

#include <kaihen.h>
#include <malloc.h>
#include <string.h>
#include <switch.h>
#include <unistd.h>

#include <string>

#include "platform.h"
#include "settings.h"
#include "starboard/common/log.h"
#include "starboard/memory.h"

namespace {
bool Check(const char* what, Result rc) {
  if (R_SUCCEEDED(rc)) return true;
  SB_LOG(ERROR) << "JIT: " << what << ": " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
  return false;
}
u64 Info(InfoType type) {
  u64 value = 0;
  return R_SUCCEEDED(svcGetInfo(&value, type, CUR_PROCESS_HANDLE, 0)) ? value : 0;
}
}  // namespace

bool PlatformCodeWindows(uint64_t* begin, uint64_t* end) {
  // The build says whether to. The settings and empty files on the SD card override it.
  const auto exists = [](const char* name) { return !access((std::string(PlatformRoot()) + name).c_str(), F_OK); };
  const int set = CurrentSettings().jit;
  const bool wanted = !exists("/no_jit") && (exists("/jit") || (set < 0 ? !strcmp(JIT, "on") : set == 1));
  SB_LOG(INFO) << "JIT: " << (wanted ? "wanted" : "off");
  if (!wanted) return false;
  // Code can be anywhere but in these.
  const u64 taken[][2] = {{Info(InfoType_AliasRegionAddress), Info(InfoType_AliasRegionSize)},
                          {Info(InfoType_HeapRegionAddress), Info(InfoType_HeapRegionSize)},
                          {Info(InfoType_StackRegionAddress), Info(InfoType_StackRegionSize)}};
  constexpr u64 kWindow = 1ULL << 32, kMost = 16 * kWindow;
  const u64 last = Info(InfoType_AslrRegionAddress) + Info(InfoType_AslrRegionSize);
  *begin = *end = 0;
  u64 start = 0;
  for (u64 at = kWindow; at + kWindow <= last && *end - *begin < kMost; at += kWindow) {
    MemoryInfo m;
    u32 page;
    bool free = R_SUCCEEDED(svcQueryMemory(&m, &page, at)) && m.type == MemType_Unmapped && m.addr + m.size >= at + kWindow;
    for (const auto& region : taken) free = free && (at + kWindow <= region[0] || at >= region[0] + region[1]);
    if (!free) {
      start = 0;
      continue;
    }
    if (!start) start = at;
    if (at + kWindow - start > *end - *begin) {
      *begin = start;
      *end = at + kWindow;
    }
  }
  if (*end - *begin < 6 * kWindow) return false;  // Three pages, each of which tries with two.
  virtmemLock();
  VirtmemReservation* reservation = virtmemAddReservation(reinterpret_cast<void*>(*begin), *end - *begin);
  virtmemUnlock();
  return reservation != nullptr;
}

void* PlatformCodeAllocate(uint64_t size) {
  void* memory = aligned_alloc(0x1000, size);
  if (!memory) return nullptr;
  memset(memory, 0, size);
  armDCacheFlush(memory, size);
  return memory;
}
void PlatformCodeFree(void* memory, uint64_t) { free(memory); }

bool PlatformCodeMap(uint64_t address, void* memory, uint64_t size, bool executable) {
  KaihenJitImageRange range = {};
  range.size = size;
  range.permission = executable ? Perm_Rx : Perm_Rw;
  // V8 has cleaned the caches for what it wrote.
  return Check("map", kaihenMapJitImage(reinterpret_cast<void*>(address), memory, size, &range, 1));
}
bool PlatformCodeUnmap(uint64_t address, void* memory, uint64_t size) {
  return Check("unmap", kaihenUnmapJitImage(reinterpret_cast<void*>(address), memory, size));
}
bool PlatformCodePermit(uint64_t address, uint64_t size, int flags) {
  const u32 permission = flags & kSbMemoryMapProtectWrite ? Perm_Rw : flags & kSbMemoryMapProtectRead ? Perm_R : Perm_None;
  return Check("permission", svcSetMemoryPermission(reinterpret_cast<void*>(address), size, permission));
}
