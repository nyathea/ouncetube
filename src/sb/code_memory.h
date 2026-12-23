// Memory for V8's JIT. V8 keeps a heap and its code in one window of 4 GiB, and
// makes blocks of code writable and executable in turn, at the same address.
#pragma once
#include <stddef.h>
#include <stdint.h>

// Finds out whether the platform can do it. Call once, before V8 starts.
bool CodeMemoryStart();
bool CodeMemoryEnabled();

// Address space for a window, or nullptr when the size is not a window's.
void* CodeMemoryReserve(uint64_t size);
bool CodeMemoryContains(uint64_t address);
// The flags are SbMemoryMapFlags. Pages get memory, zeroed, when they first
// become accessible, and keep it until the window is released.
bool CodeMemoryProtect(uint64_t address, uint64_t size, int flags);
bool CodeMemoryRelease(uint64_t address, uint64_t size);

// What each platform provides. Memory is mapped at its address either writable
// or executable; Permit changes the access of pages of a writable mapping.
bool PlatformCodeWindows(uint64_t* begin, uint64_t* end);  // Multiples of 4 GiB.
void* PlatformCodeAllocate(uint64_t size);                 // Zeroed.
void PlatformCodeFree(void* memory, uint64_t size);
bool PlatformCodeMap(uint64_t address, void* memory, uint64_t size, bool executable);
bool PlatformCodeUnmap(uint64_t address, void* memory, uint64_t size);
bool PlatformCodePermit(uint64_t address, uint64_t size, int flags);
