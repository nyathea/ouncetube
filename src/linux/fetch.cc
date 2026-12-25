// Downloads in the test bed, with the curl command. A folder COBALT_UPDATE
// stands in for GitHub: the last part of each address is a file in it. COBALT_RATE
// is the most KB/s.
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#include "platform.h"
#include "update.h"

std::string PlatformFetch(const std::string& url, const std::function<bool(const char*, size_t)>& write) {
  const char* const folder = getenv("COBALT_UPDATE");
  const int rate = getenv("COBALT_RATE") ? atoi(getenv("COBALT_RATE")) : 0;
  const std::string from = folder ? std::string("file://") + folder + url.substr(url.rfind('/')) : url;
  FILE* const pipe = popen(("LD_LIBRARY_PATH= exec curl -fsSL --connect-timeout 10 -A OunceTube '" + from + "'").c_str(), "r");
  if (!pipe) return "No connection";
  char part[16384];
  bool wanted = true;
  while (const size_t size = wanted ? fread(part, 1, sizeof(part), pipe) : 0) {
    wanted = write(part, size);
    if (rate) usleep(size * 1000000 / 1024 / rate);
  }
  const int result = pclose(pipe);
  if (!wanted) return "Cancelled";
  return result ? "No connection to GitHub (" + std::to_string(WEXITSTATUS(result)) + ")" : "";
}
std::string PlatformAppFile() { return std::string(PlatformRoot()) + "/ouncetube.nro"; }
