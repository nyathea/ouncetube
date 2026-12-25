// Which forwarders end the process after the app.
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "forwarder.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); return 1; } } while (0)

static std::vector<char> Loader(const char* path, char opens_menu, size_t at = 0x30) {
  std::vector<char> data(0x2000);
  memcpy(&data[at], "SW2FWD01", 8);
  strcpy(&data[at + 8], path);
  data[at + 8 + 512 + 2048] = opens_menu;
  return data;
}

int main() {
  const std::string app = "/switch/ouncetube/ouncetube.nro";
  auto ends = [&](const std::vector<char>& data) { return ForwarderEnds(data.data(), data.size(), app); };
  CHECK(ends(Loader("sdmc:/switch/ouncetube/ouncetube.nro", 0)));
  CHECK(ends(Loader("sdmc:/switch/OunceTube/ouncetube.nro", 0)));  // As the SD card compares names.
  CHECK(!ends(Loader("sdmc:/switch/ouncetube/ouncetube.nro", 1)));  // It opens the menu.
  CHECK(!ends(Loader("sdmc:/hbmenu.nro", 0)));  // Started from the menu of a forwarder.
  CHECK(!ends(std::vector<char>(0x2000)));  // kaiHEN's own loader.
  CHECK(ends(Loader("sdmc:/switch/ouncetube/ouncetube.nro", 0, 0x2000 - 0xa10)));
  CHECK(!ends(Loader("sdmc:/switch/ouncetube/ouncetube.nro", 0, 0x2000 - 0xa00 - 0x10 + 8)));  // Not aligned.
  CHECK(!ForwarderEnds(Loader(app.c_str(), 0).data(), 0x40, app) && !ForwarderEnds(nullptr, 0, app));
  CHECK(!ForwarderEnds(Loader("", 0).data(), 0x2000, ""));
  printf("forwarder ok\n");
  return 0;
}
