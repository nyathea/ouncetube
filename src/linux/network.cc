// The test bed is online when it has an address besides its own.
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>

#include "starboard/system.h"

bool SbSystemNetworkIsDisconnected() {
  ifaddrs* all = nullptr;
  if (getifaddrs(&all)) return true;
  bool found = false;
  for (const ifaddrs* it = all; it; it = it->ifa_next)
    if (it->ifa_addr && it->ifa_addr->sa_family == AF_INET && !(it->ifa_flags & IFF_LOOPBACK)) found = true;
  freeifaddrs(all);
  return !found;
}
