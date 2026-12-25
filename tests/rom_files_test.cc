// Paths of the files inside the NRO, and those that only look like it.
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "starboard/directory.h"
#include "starboard/file.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main() {  // tests/fake/platform.cc has them in /tmp/rom.
  CHECK(!system("rm -rf /tmp/rom /romfs2 && mkdir -p /tmp/rom/content /romfs2 && printf inside > /tmp/rom/content/a && printf outside > /romfs2/a"));
  char text[16] = {};
  SbFile file = SbFileOpen("/romfs/content/a", kSbFileOpenOnly | kSbFileRead, nullptr, nullptr);
  CHECK(SbFileIsValid(file) && SbFileRead(file, text, sizeof(text)) == 6 && text[0] == 'i');
  SbFileInfo info;
  CHECK(SbFileGetInfo(file, &info) && info.size == 6 && SbFileClose(file));
  CHECK(SbFileGetPathInfo("/romfs/content/a", &info) && info.size == 6);
  CHECK(SbFileExists("/romfs/content/a") && !SbFileExists("/romfs/content/b"));
  SbDirectory directory = SbDirectoryOpen("/romfs/content", nullptr);
  CHECK(SbDirectoryIsValid(directory) && SbDirectoryClose(directory));
  DIR* top = opendir("/romfs");
  CHECK(top && !closedir(top));
  CHECK(SbFileGetPathInfo("/romfs2/a", &info) && info.size == 7);
  file = SbFileOpen("/tmp/rom/new", kSbFileCreateAlways | kSbFileWrite, nullptr, nullptr);
  struct stat mode;
  CHECK(SbFileIsValid(file) && SbFileClose(file) && !stat("/tmp/rom/new", &mode) && (mode.st_mode & 0600) == 0600);
  // Cobalt's library is outside, under another name.
  CHECK(!setenv("TEST_ROOT", "/tmp/rom_files_test", 1) && !system("rm -rf /tmp/rom_files_test && mkdir /tmp/rom_files_test") && stat("/romfs/lib/libcobalt.so", &mode));
  CHECK(!system("printf library > /tmp/rom_files_test/libcobalt.img") && !stat("/romfs/lib/libcobalt.so", &mode) && mode.st_size == 7);
  CHECK(stat("/romfs/lib/libcobalt.lz4", &mode) && !unlink("/tmp/rom_files_test/libcobalt.img"));
  puts("rom_files: ok");
}
