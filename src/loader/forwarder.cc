#include "forwarder.h"

#include <string.h>
#include <strings.h>

namespace {
// In loader/patch_hbloader.py there.
struct Forwarder {
  char magic[8];
  char path[512];
  char arguments[2048];
  unsigned char opens_menu;
};
constexpr size_t kAlignment = 16;
}  // namespace

bool ForwarderEnds(const void* data, size_t size, const std::string& app) {
  const char* const bytes = static_cast<const char*>(data);
  for (size_t at = 0; at + sizeof(Forwarder) <= size; at += kAlignment) {
    if (memcmp(bytes + at, "SW2FWD01", 8)) continue;
    const auto* it = reinterpret_cast<const Forwarder*>(bytes + at);
    if (!memchr(it->path, 0, sizeof(it->path))) continue;
    const char* path = it->path;
    if (!strncasecmp(path, "sdmc:", 5)) path += 5;
    if (!app.empty() && !strcasecmp(path, app.c_str())) return !it->opens_menu;
  }
  return false;
}
