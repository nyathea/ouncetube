// Loads the image that tools/make_image.py makes from libcobalt.so.
#pragma once
#include <cstddef>
#include <cstdint>

struct CobaltImage {
  uint8_t* base = nullptr;
  size_t text_size = 0;
  size_t size = 0;  // With BSS.
  uint64_t dynamic = 0;
};

// Reads the file, maps it, relocates it against the Starboard functions of
// this program, and runs its constructors. Logs the reason on failure.
bool CobaltImageLoad(const char* path, CobaltImage* image);
void* CobaltImageFind(const CobaltImage& image, const char* name);

// Platform: takes over |memory| (page-aligned; |file_size| bytes of image,
// then BSS) and returns where the image runs, or nullptr.
uint8_t* PlatformMapImage(uint8_t* memory, size_t file_size, size_t bss_size, size_t text_size);
void* PlatformAllocateImage(size_t size);

struct ImportedSymbol {
  const char* name;
  const void* address;
};
extern const ImportedSymbol kImportedSymbols[];
extern const size_t kImportedSymbolCount;
