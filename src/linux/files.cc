// The SD card's rules, which are stricter than Linux's: an open file cannot be
// renamed or deleted, and a rename does not replace. Cobalt gets these too.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <string>

namespace {
bool IsOpen(const char* path) {
  char wanted[PATH_MAX];
  if (!realpath(path, wanted)) return false;
  DIR* directory = opendir("/proc/self/fd");
  if (!directory) return false;
  bool found = false;
  while (dirent* entry = readdir(directory)) {
    char target[PATH_MAX];
    const ssize_t size = readlinkat(dirfd(directory), entry->d_name, target, sizeof(target) - 1);
    if (size <= 0) continue;
    target[size] = 0;
    if (!strcmp(target, wanted)) found = true;
  }
  closedir(directory);
  return found;
}

int Refuse(const char* what, const char* path, int error) {
  fprintf(stderr, "SD CARD RULE: %s %s: %s\n", what, path, strerror(error));
  errno = error;
  return -1;
}
}  // namespace

extern "C" int rename(const char* from, const char* to) noexcept {
  struct stat info;
  if (IsOpen(from)) return Refuse("rename of open", from, EBUSY);
  if (!lstat(from, &info) && !lstat(to, &info)) return Refuse("rename onto", to, EEXIST);
  return syscall(SYS_renameat2, AT_FDCWD, from, AT_FDCWD, to, 0);
}

extern "C" int unlink(const char* path) noexcept {
  if (IsOpen(path)) return Refuse("delete of open", path, EBUSY);
  return syscall(SYS_unlinkat, AT_FDCWD, path, 0);
}
