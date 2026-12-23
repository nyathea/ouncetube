#include "image.h"

#include <elf.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "starboard/common/log.h"

namespace {

struct Header {
  uint32_t unused, dynamic;
  uint64_t padding;
  char magic[4];
  uint32_t version, size, flags;
  uint32_t text_offset, text_size, ro_offset, ro_size, data_offset, data_size;
  uint32_t bss_size, reserved;
};

struct Dynamic {
  const Elf64_Sym* symbols = nullptr;
  const char* strings = nullptr;
  const uint32_t* gnu_hash = nullptr;
  const Elf64_Rela* rela = nullptr;
  const Elf64_Rela* plt = nullptr;
  size_t rela_count = 0, plt_count = 0;
  void (**init)(int, char**, char**) = nullptr;
  size_t init_count = 0;
};

Dynamic ReadDynamic(const CobaltImage& image) {
  Dynamic d;
  uint8_t* const base = image.base;
  for (auto* e = reinterpret_cast<const Elf64_Dyn*>(base + image.dynamic); e->d_tag != DT_NULL; ++e) {
    const uint64_t v = e->d_un.d_val;
    switch (e->d_tag) {
      case DT_SYMTAB: d.symbols = reinterpret_cast<const Elf64_Sym*>(base + v); break;
      case DT_STRTAB: d.strings = reinterpret_cast<const char*>(base + v); break;
      case DT_GNU_HASH: d.gnu_hash = reinterpret_cast<const uint32_t*>(base + v); break;
      case DT_RELA: d.rela = reinterpret_cast<const Elf64_Rela*>(base + v); break;
      case DT_RELASZ: d.rela_count = v / sizeof(Elf64_Rela); break;
      case DT_JMPREL: d.plt = reinterpret_cast<const Elf64_Rela*>(base + v); break;
      case DT_PLTRELSZ: d.plt_count = v / sizeof(Elf64_Rela); break;
      case DT_INIT_ARRAY: d.init = reinterpret_cast<void (**)(int, char**, char**)>(base + v); break;
      case DT_INIT_ARRAYSZ: d.init_count = v / sizeof(void*); break;
    }
  }
  return d;
}

const void* FindImport(const char* name) {
  const ImportedSymbol* end = kImportedSymbols + kImportedSymbolCount;
  const ImportedSymbol* s = std::lower_bound(
      kImportedSymbols, end, name, [](const ImportedSymbol& a, const char* b) { return strcmp(a.name, b) < 0; });
  return s != end && !strcmp(s->name, name) ? s->address : nullptr;
}

bool Relocate(const CobaltImage& image, const Dynamic& d, const Elf64_Rela* rela, size_t count) {
  bool ok = true;
  for (size_t i = 0; i < count; ++i) {
    const Elf64_Rela& r = rela[i];
    const uint32_t type = ELF64_R_TYPE(r.r_info);
    if (r.r_offset < image.text_size || r.r_offset + 8 > image.size) {
      SB_LOG(ERROR) << "Relocation outside the writable part: " << r.r_offset;
      return false;
    }
    uint64_t value = reinterpret_cast<uint64_t>(image.base) + r.r_addend;
    if (type == R_AARCH64_ABS64 || type == R_AARCH64_GLOB_DAT || type == R_AARCH64_JUMP_SLOT) {
      const Elf64_Sym& symbol = d.symbols[ELF64_R_SYM(r.r_info)];
      if (symbol.st_shndx != SHN_UNDEF) {
        value += symbol.st_value;
      } else {
        const char* name = d.strings + symbol.st_name;
        const void* address = FindImport(name);
        if (!address && ELF64_ST_BIND(symbol.st_info) != STB_WEAK) {
          SB_LOG(ERROR) << "Missing import: " << name;
          ok = false;
        }
        value = reinterpret_cast<uint64_t>(address) + r.r_addend;
      }
    } else if (type != R_AARCH64_RELATIVE) {
      SB_LOG(ERROR) << "Relocation type " << type << " is not supported";
      return false;
    }
    memcpy(image.base + r.r_offset, &value, sizeof(value));
  }
  return ok;
}

}  // namespace

bool CobaltImageLoad(const char* path, CobaltImage* image) {
  FILE* file = fopen(path, "rb");
  if (!file) {
    SB_LOG(ERROR) << "Cannot open " << path << ": " << strerror(errno);
    return false;
  }
  Header h;
  fseek(file, 0, SEEK_END);
  const long file_size = ftell(file);
  rewind(file);
  bool ok = fread(&h, sizeof(h), 1, file) == 1 && !memcmp(h.magic, "NRO0", 4) && !h.text_offset &&
            h.text_size && h.ro_offset == h.text_size && h.data_offset == h.ro_offset + h.ro_size &&
            h.size == h.data_offset + h.data_size && h.dynamic >= h.data_offset && h.dynamic < h.size;
  if (!ok || file_size != static_cast<long>(h.size)) {
    SB_LOG(ERROR) << path << " is damaged or not complete (" << file_size << " bytes). Copy it again.";
    fclose(file);
    return false;
  }
  const size_t total = ok ? static_cast<size_t>(h.size) + h.bss_size : 0;
  uint8_t* memory = ok ? static_cast<uint8_t*>(PlatformAllocateImage(total)) : nullptr;
  ok = memory && !fseek(file, 0, SEEK_SET) && fread(memory, 1, h.size, file) == h.size;
  fclose(file);
  if (!ok) {
    SB_LOG(ERROR) << "Cannot read " << path << (memory ? ": read error" : ": not enough memory");
    return false;
  }
  memset(memory + h.size, 0, h.bss_size);
  SB_LOG(INFO) << "Read " << path << ", " << (h.size >> 20) << " MiB";

  image->text_size = h.text_size;
  image->size = total;
  image->dynamic = h.dynamic;
  image->base = PlatformMapImage(memory, h.size, h.bss_size, h.text_size);
  if (!image->base) return false;
  SB_LOG(INFO) << "Mapped at " << static_cast<void*>(image->base);

  const Dynamic d = ReadDynamic(*image);
  if (!Relocate(*image, d, d.rela, d.rela_count) || !Relocate(*image, d, d.plt, d.plt_count)) return false;
  SB_LOG(INFO) << "Applied " << d.rela_count + d.plt_count << " relocations";
  for (size_t i = 0; i < d.init_count; ++i) d.init[i](0, nullptr, nullptr);
  SB_LOG(INFO) << "Ran " << d.init_count << " constructors";
  return true;
}

void* CobaltImageFind(const CobaltImage& image, const char* name) {
  const Dynamic d = ReadDynamic(image);
  uint32_t hash = 5381;
  for (const char* c = name; *c; ++c) hash = hash * 33 + static_cast<uint8_t>(*c);
  const uint32_t bucket_count = d.gnu_hash[0], first = d.gnu_hash[1], bloom_size = d.gnu_hash[2];
  const uint32_t* buckets = d.gnu_hash + 4 + bloom_size * 2;
  const uint32_t* chain = buckets + bucket_count;
  uint32_t i = buckets[hash % bucket_count];
  if (i < first) return nullptr;
  for (;; ++i) {
    const uint32_t entry = chain[i - first];
    const Elf64_Sym& s = d.symbols[i];
    if ((entry | 1) == (hash | 1) && !strcmp(d.strings + s.st_name, name)) return image.base + s.st_value;
    if (entry & 1) return nullptr;
  }
}
