#include <stdio.h>
#include <stdlib.h>
#include "find_root.h"
int main() {
  if (system("rm -rf /tmp/r && mkdir -p /tmp/r/a /tmp/r/b/content/ssl/certs && touch /tmp/r/a/x.nro /tmp/r/b/libcobalt.img")) return 1;
  if (FindRoot({"/tmp/r/a", "/tmp/r/none", "/tmp/r/b"}) != "/tmp/r/b" || FindRoot({"/tmp/r/a"}) != "") { puts("FAILED root"); return 1; }
  // What is saved moves once, and never over something newer.
  if (system("cd /tmp/r && mkdir -p a/storage a/cache b/cache && echo old > a/storage/x && echo old > a/cache/x && echo new > b/cache/x")) return 1;
  MoveSavedData("/tmp/r/a", "/tmp/r/b");
  MoveSavedData("/tmp/r/b", "/tmp/r/b");
  MoveSavedData("/tmp/r/none", "/tmp/r/b");
  if (system("cd /tmp/r && grep -q old b/storage/x && test ! -e a/storage && grep -q new b/cache/x && grep -q old a/cache/x")) { puts("FAILED move"); return 1; }
  puts("root: ok");
}
