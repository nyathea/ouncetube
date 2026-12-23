#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <iostream>
#include <iterator>

#include "redact.h"

int main(int argc, char**) {
  if (argc > 1) {  // As a filter, to try it on a log.
    const std::string all{std::istreambuf_iterator<char>(std::cin), {}};
    std::cout << RedactAddresses(all.c_str());
    return 0;
  }
  static const struct { const char *in, *out; } kCases[] = {
      {"", ""},
      {"v/playback?expire=1&ip=203.0.113.7&id=o-A", "v/playback?expire=1&ip=[IP]&id=o-A"},
      {"?ip=203.0.113.7", "?ip=[IP]"},
      {"/ei/x/ip/203.0.113.7/id/y", "/ei/x/ip/[IP]/id/y"},
      {"&ip=2001%3Adb8%3A1%3A2%3A3%3A4%3A5%3A6&id=1", "&ip=[IP]&id=1"},
      {"/ip/2001:db8::7/id", "/ip/[IP]/id"},
      {"&ip=2001%253Adb8%253A%253A7&x", "&ip=[IP]&x"},
      {"url%3D%26ip%3D203.0.113.7%26id", "url%3D%26ip%3D[IP]%26id"},
      {"url%26ip%3D2001%253Adb8%253A%253A7%26id", "url%26ip%3D[IP]%26id"},
      {"address: 142.250.1.2:443 with", "address: [IP]:443 with"},
      {"address: [2001:db8:1:2:3:4:5:6]:443 with", "address: [[IP]]:443 with"},
      {"at 2001:db8::7: failed, 203.0.113.7.\n", "at [IP]: failed, [IP].\n"},
      {"::ffff:203.0.113.7", "[IP]"},
      {"203.0.113.7 203.0.113.8", "[IP] [IP]"},
      // These are not addresses.
      {"[cobalt/6:1223/101044.674902(UTC):INFO:image.cc(129)] Mapped at 0xffffa7e45000", nullptr},
      {"v8/8.8.278.17-jitless Cobalt/25.lts.60 version 1.2.3.4.5 5.60.2", nullptr},
      {"at 12:34:56, 1:2:3, std::vector a::b() Class::Add ::add", nullptr},
      {"libcobalt+0x1c36980 https://www.youtube.com/tv#/watch?v=dQw4w9WgXcQ&zip=1", nullptr},
      {"3cd6ae3ed081dda5:00 key=ab:cd:ef", nullptr},
      {"&ip=", nullptr}, {"%", nullptr}, {"%3", nullptr}, {":", nullptr}, {"1.2.3.", nullptr}, {"/ip", nullptr},
  };
  int failed = 0;
  for (const auto& c : kCases) {
    const std::string out = RedactAddresses(c.in);
    if (out != (c.out ? c.out : c.in)) printf("FAILED %s\n    -> %s\n", c.in, out.c_str()), ++failed;
  }
  puts(failed ? "redact: failed" : "redact: ok");
  return failed != 0;
}
