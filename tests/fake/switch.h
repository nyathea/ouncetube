// A model of the Horizon memory calls that src/switch/memory.cc uses.
#pragma once
#include <stdint.h>
typedef uint64_t u64; typedef uint32_t u32; typedef u32 Result;
enum { Perm_None = 0, Perm_R = 1, Perm_Rw = 3 };
enum { MemType_Unmapped = 0, MemType_Normal = 10 };
enum InfoType { InfoType_AliasRegionAddress, InfoType_AliasRegionSize };
struct MemoryInfo { u64 addr, size; u32 type, attr, perm; };
#define CUR_PROCESS_HANDLE 0
#define R_FAILED(r) ((r) != 0)
#define R_SUCCEEDED(r) ((r) == 0)
#define R_MODULE(r) ((r) & 0x1FF)
#define R_DESCRIPTION(r) (((r) >> 9) & 0x1FFF)
Result svcGetInfo(u64*, u32, u32, u64);
Result svcQueryMemory(MemoryInfo*, u32*, u64);
Result svcMapPhysicalMemory(void*, u64);
Result svcUnmapPhysicalMemory(void*, u64);
Result svcSetMemoryPermission(void*, u64, u32);
