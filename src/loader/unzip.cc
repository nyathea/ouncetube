#include "unzip.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <zlib.h>

#include <algorithm>
#include <memory>

namespace {
constexpr size_t kChunk = 256 << 10;
constexpr char kDamaged[] = "The download is damaged";
constexpr char kNoSpace[] = "Cannot write to the SD card. Is it full?";

uint32_t Get(const uint8_t* p, int bytes) {
  uint32_t value = 0;
  while (bytes--) value = value << 8 | p[bytes];
  return value;
}

struct Entry {
  std::string name;
  uint32_t method, crc, packed, size, offset;
};

using File = std::unique_ptr<FILE, int (*)(FILE*)>;

bool ReadAt(FILE* file, long offset, void* data, size_t size) {
  return !fseek(file, offset, SEEK_SET) && fread(data, 1, size, file) == size;
}

// Without a comment at the end and without zip64, as tools/make_zip.py makes it.
bool ReadEntries(FILE* file, std::vector<Entry>* entries) {
  uint8_t end[22];
  if (fseek(file, 0, SEEK_END)) return false;
  const long length = ftell(file);
  if (length < 22 || !ReadAt(file, length - 22, end, 22) || Get(end, 4) != 0x06054b50) return false;
  const uint32_t count = Get(end + 10, 2), size = Get(end + 12, 4), start = Get(end + 16, 4);
  if (size > 4 << 20 || uint64_t{start} + size > uint64_t(length)) return false;
  std::vector<uint8_t> list(size);
  if (!ReadAt(file, start, list.data(), size)) return false;
  size_t at = 0;
  for (uint32_t i = 0; i < count; ++i) {
    if (at + 46 > size || Get(&list[at], 4) != 0x02014b50) return false;
    const uint8_t* const p = &list[at];
    const size_t name = Get(p + 28, 2), all = 46 + name + Get(p + 30, 2) + Get(p + 32, 2);
    if (at + all > size) return false;
    entries->push_back({std::string(reinterpret_cast<const char*>(p + 46), name), Get(p + 10, 2), Get(p + 16, 4), Get(p + 20, 4), Get(p + 24, 4), Get(p + 42, 4)});
    at += all;
  }
  return true;
}

// Nothing that leaves the folder.
bool IsSafe(const std::string& name) {
  if (name.empty() || name[0] == '/' || name.find_first_of("\\:\n\t") != std::string::npos || name.find('\0') != std::string::npos) return false;
  const std::string all = "/" + name + "/";
  return all.find("/../") == std::string::npos && all.find("/./") == std::string::npos && all.find("//") == std::string::npos;
}

const char* Extract(FILE* zip, const Entry& entry, const std::string& to, const std::function<bool(uint64_t)>& written) {
  uint8_t header[30];
  if (!ReadAt(zip, entry.offset, header, 30) || Get(header, 4) != 0x04034b50 ||
      fseek(zip, Get(header + 26, 2) + Get(header + 28, 2), SEEK_CUR) || (entry.method != 0 && entry.method != 8))
    return kDamaged;
  File file(fopen(to.c_str(), "wb"), fclose);
  if (!file) return kNoSpace;
  setvbuf(file.get(), nullptr, _IONBF, 0);  // The chunks are large already.
  std::vector<uint8_t> in(kChunk), out(kChunk);
  z_stream stream = {};
  if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) return kDamaged;
  std::unique_ptr<z_stream, int (*)(z_stream*)> end(&stream, inflateEnd);
  uint32_t left = entry.packed, crc = 0;
  uint64_t size = 0;
  for (bool done = false; !done;) {
    if (!stream.avail_in && left) {
      const size_t now = std::min<size_t>(left, kChunk);
      if (fread(in.data(), 1, now, zip) != now) return kDamaged;
      left -= now;
      stream.next_in = in.data();
      stream.avail_in = now;
    }
    const uint8_t* data = out.data();
    size_t ready;
    if (entry.method) {
      stream.next_out = out.data();
      stream.avail_out = kChunk;
      const int result = inflate(&stream, Z_NO_FLUSH);
      ready = kChunk - stream.avail_out;
      done = result == Z_STREAM_END;
      if (!done && (result != Z_OK || (!ready && !stream.avail_in && !left))) return kDamaged;
    } else {
      data = in.data();
      ready = stream.avail_in;
      stream.avail_in = 0;
      done = !left;
    }
    crc = crc32(crc, data, ready);
    size += ready;
    if (size > entry.size) return kDamaged;
    if (fwrite(data, 1, ready, file.get()) != ready) return kNoSpace;
    if (!written(ready)) return "Cancelled";
  }
  if (size != entry.size || crc != entry.crc) return kDamaged;
  return fclose(file.release()) ? kNoSpace : nullptr;
}
}  // namespace

std::vector<std::string> Unzip(const std::string& zip, const std::string& prefix, const std::string& folder,
                               const std::function<bool(int percent)>& progress, std::string* error) {
  const File file(fopen(zip.c_str(), "rb"), fclose);
  std::vector<Entry> entries;
  *error = kDamaged;
  if (!file || !ReadEntries(file.get(), &entries)) return {};
  uint64_t all = 1, done = 0;
  for (const Entry& entry : entries) all += entry.size;
  std::vector<std::string> names;
  for (const Entry& entry : entries) {
    if (entry.name.compare(0, prefix.size(), prefix) || entry.name.back() == '/') continue;
    const std::string name = entry.name.substr(prefix.size());
    if (!IsSafe(name)) return {};
    const char* const failure = Extract(file.get(), entry, folder + "/" + std::to_string(names.size()), [&](uint64_t bytes) {
      done += bytes;
      return progress(done * 100 / all);
    });
    if (failure) {
      *error = failure;
      return {};
    }
    names.push_back(name);
  }
  if (!names.empty()) error->clear();
  return names;
}
