// Starboard functions that need Horizon services.
#include <errno.h>
#include <malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>
#include <unistd.h>

#include "starboard/common/string.h"
#include "starboard/cpu_features.h"
#include "starboard/file.h"
#include "starboard/socket.h"
#include "starboard/system.h"
#include "starboard/thread.h"
#include "starboard/time_zone.h"

namespace {
u64 Info(u32 type, Handle handle, u64 sub) {
  u64 value = 0;
  return R_SUCCEEDED(svcGetInfo(&value, type, handle, sub)) ? value : 0;
}
thread_local char g_thread_name[32];
}  // namespace

bool SbCPUFeaturesGet(SbCPUFeatures* features) {
  memset(features, 0, sizeof(*features));
  features->architecture = kSbCPUFeaturesArchitectureArm64;
  features->icache_line_size = features->dcache_line_size = 64;
  auto& arm = features->arm;
  arm.implementer = arm.variant = arm.revision = arm.architecture_generation = arm.part = -1;
  arm.architecture_generation = 8;
  arm.has_neon = arm.has_vfp = arm.has_vfp3 = arm.has_vfp3_d32 = arm.has_idiva = true;
  arm.has_aes = arm.has_crc32 = arm.has_sha1 = arm.has_sha2 = arm.has_pmull = true;
  features->x86.signature = -1;
  return true;
}

void SbSystemGetRandomData(void* out, int size) { randomGet(out, size); }
int64_t SbSystemGetTotalCPUMemory() { return Info(InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0); }
int64_t SbSystemGetUsedCPUMemory() {
  // The process owns the whole heap; count what malloc gave out.
  const struct mallinfo heap = mallinfo();
  const int64_t used = Info(InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
  extern char *fake_heap_start, *fake_heap_end;
  return used - (fake_heap_end - fake_heap_start) + static_cast<int64_t>(heap.uordblks);
}
int SbSystemGetNumberOfProcessors() { return __builtin_popcountll(Info(InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)); }
bool SbSystemIsDebuggerAttached() { return false; }
int SbSystemGetStack(void**, int) { return 0; }
bool SbSystemSymbolize(const void*, char*, int) { return false; }
bool SbSystemNetworkIsDisconnected() {
  NifmInternetConnectionStatus status;
  return R_FAILED(nifmGetInternetConnectionStatus(nullptr, nullptr, &status)) ||
         status != NifmInternetConnectionStatus_Connected;
}
const char* SbSystemGetLocaleId() {
  static char locale[16] = "";
  if (locale[0]) return locale;
  u64 code = 0;
  if (R_SUCCEEDED(setInitialize())) {
    if (R_FAILED(setGetSystemLanguage(&code))) code = 0;
    setExit();
  }
  char text[9] = {};
  memcpy(text, &code, 8);
  // "zh-Hans" and "zh-Hant" name a script; Cobalt wants a region.
  if (!strncmp(text, "zh-Hans", 7)) strcpy(text, "zh-CN");
  if (!strncmp(text, "zh-Hant", 7)) strcpy(text, "zh-TW");
  starboard::strlcpy(locale, text[0] ? text : "en-US", sizeof(locale));
  return locale;
}
void SbSystemBreakIntoDebugger() { __builtin_trap(); }

SbThreadId SbThreadGetId() {
  u64 id = 0;
  svcGetThreadId(&id, CUR_THREAD_HANDLE);
  return static_cast<SbThreadId>(id);
}
void SbThreadSetName(const char* name) { starboard::strlcpy(g_thread_name, name, sizeof(g_thread_name)); }
void SbThreadGetName(char* out, int size) { starboard::strlcpy(out, g_thread_name, size); }

int64_t SbTimeGetMonotonicThreadNow() {
  // The console refuses at least one way to ask.
  u64 ticks = Info(InfoType_ThreadTickCount, CUR_THREAD_HANDLE, TickCountInfo_Total);
  if (!ticks) ticks = Info(InfoType_ThreadTickCountDeprecated, CUR_THREAD_HANDLE, TickCountInfo_Total);
  u64 sum = 0;
  for (u64 core = 0; !ticks && core < 8; ++core) sum += Info(InfoType_ThreadTickCount, CUR_THREAD_HANDLE, core);
  return armTicksToNs(ticks + sum) / 1000;
}
SbTimeZone SbTimeZoneGetCurrent() {
  u64 now = 0;
  TimeCalendarTime calendar;
  TimeCalendarAdditionalInfo zone;
  if (R_FAILED(timeGetCurrentTime(TimeType_Default, &now)) ||
      R_FAILED(timeToCalendarTimeWithMyRule(now, &calendar, &zone)))
    return 0;
  return -zone.offset / 60;  // Minutes west of Greenwich.
}
const char* SbTimeZoneGetName() {
  static TimeLocationName name = {};
  if (!name.name[0] && R_FAILED(timeGetDeviceLocationName(&name))) return "UTC";
  return name.name;
}

bool SbFileAtomicReplace(const char* path, const char* data, int64_t size) {
  // The SD card's rename does not replace, so there is a moment without it.
  if ((size > 0 && !data) || size < 0) return false;
  char temporary[FS_MAX_PATH];
  if (snprintf(temporary, sizeof(temporary), "%s.tmp", path) >= static_cast<int>(sizeof(temporary))) return false;
  FILE* file = fopen(temporary, "wb");
  if (!file) return false;
  bool ok = fwrite(data, 1, size, file) == static_cast<size_t>(size) && !fflush(file) && !fsync(fileno(file));
  ok = !fclose(file) && ok;
  if (ok && unlink(path) && errno != ENOENT) ok = false;
  return ok && !rename(temporary, path);
}

bool SbSocketIsIpv6Supported() { return false; }
bool SbSocketGetInterfaceAddress(const SbSocketAddress* destination, SbSocketAddress* source, SbSocketAddress* mask) {
  if (!source || (destination && destination->type != kSbSocketAddressTypeIpv4)) return false;
  u32 address = 0, netmask = 0, gateway, dns1, dns2;
  if (R_FAILED(nifmGetCurrentIpConfigInfo(&address, &netmask, &gateway, &dns1, &dns2)) || !address) return false;
  memset(source, 0, sizeof(*source));
  source->type = kSbSocketAddressTypeIpv4;
  memcpy(source->address, &address, 4);
  if (mask) {
    memset(mask, 0, sizeof(*mask));
    mask->type = kSbSocketAddressTypeIpv4;
    memcpy(mask->address, &netmask, 4);
  }
  return true;
}

// What newlib lacks.
extern "C" int fdatasync(int fd) { return fsync(fd); }
extern "C" int pthread_getname_np(pthread_t, char* out, size_t size) {
  starboard::strlcpy(out, g_thread_name, size);
  return 0;
}
