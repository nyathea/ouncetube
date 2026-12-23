// With the SD card's rules from src/linux/files.cc.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string>
#include "starboard/common/storage.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static std::string Read(const char* name) {
  SbStorageRecord r = SbStorageOpenRecord(SbUserGetCurrent(), name);
  if (!SbStorageIsValidRecord(r)) return "invalid";
  std::string s(SbStorageGetRecordSize(r), 0);
  if (SbStorageReadRecord(r, &s[0], s.size()) != static_cast<int64_t>(s.size())) s = "short";
  SbStorageCloseRecord(r);
  return s;
}
int main() {
  if (system("rm -rf /tmp/storage")) return 1;
  // The rules themselves.
  FILE* f = fopen("/tmp/rule-a", "w");
  CHECK(f && rename("/tmp/rule-a", "/tmp/rule-b") && errno == EBUSY && unlink("/tmp/rule-a") && errno == EBUSY);
  fclose(f);
  CHECK(!rename("/tmp/rule-a", "/tmp/rule-b") && !unlink("/tmp/rule-b"));

  for (const char* name : {static_cast<const char*>(nullptr), "abc="}) {
    CHECK(Read(name) == "");
    SbStorageRecord r = SbStorageOpenRecord(SbUserGetCurrent(), name);
    CHECK(SbStorageWriteRecord(r, "first, longer", 13) && SbStorageWriteRecord(r, "second", 6));
    char text[16] = {};
    CHECK(SbStorageReadRecord(r, text, 16) == 6 && std::string(text) == "second");
    CHECK(SbStorageCloseRecord(r) && Read(name) == "second");
  }
  // Closed between the delete and the rename.
  CHECK(!rename("/tmp/storage/.starboard.storage", "/tmp/storage/.starboard.storage.temp") && Read(nullptr) == "second");
  // Closed while it wrote the new file: the old data counts.
  CHECK(!system("printf half > /tmp/storage/.starboard.storage.temp") && Read(nullptr) == "second");
  puts("storage: ok");
}
