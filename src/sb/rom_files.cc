// The files inside the NRO. Cobalt wants paths that start with a slash, so it
// knows them as /romfs/..., and the functions that open files find them here.
#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include <string.h>
#include <sys/stat.h>

#include <string>

#include "platform.h"

static std::string RealPath(const char* path) {
  constexpr size_t kLength = sizeof(ROM_FILES) - 1;
  if (strncmp(path, ROM_FILES, kLength) || (path[kLength] && path[kLength] != '/')) return path;
  return PlatformRomFiles() + std::string(path[kLength] ? path + kLength : "/");
}

extern "C" {
int __real_open(const char* path, int flags, ...);
int __real_stat(const char* path, struct stat* info);
DIR* __real_opendir(const char* path);

int __wrap_open(const char* path, int flags, ...) {
  int mode = 0;
  if (flags & O_CREAT) {
    va_list arguments;
    va_start(arguments, flags);
    mode = va_arg(arguments, int);
    va_end(arguments);
  }
  return __real_open(RealPath(path).c_str(), flags, mode);
}
int __wrap_stat(const char* path, struct stat* info) {
  // Cobalt looks whether its library is there, to tell YouTube in the user agent.
  if (!strcmp(path, ROM_FILES "/lib/libcobalt.so")) return __real_stat((std::string(PlatformRoot()) + "/libcobalt.img").c_str(), info);
  return __real_stat(RealPath(path).c_str(), info);
}
DIR* __wrap_opendir(const char* path) { return __real_opendir(RealPath(path).c_str()); }
}
