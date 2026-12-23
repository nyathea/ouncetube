// Runs on macOS, whose sockets are BSD's too:
//   c++ -std=c++17 -Isrc/switch tests/send_to_test.cc src/switch/send_to.cc -o build/send_to_test
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include "send_to.h"
int main() {
  sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); socklen_t n = sizeof(a);
  int in = socket(AF_INET, SOCK_DGRAM, 0), out = socket(AF_INET, SOCK_DGRAM, 0); auto* p = (sockaddr*)&a; char b[8];
  if (bind(in, p, n) || getsockname(in, p, &n)) return 1;
  if (SendTo(out, "a", 1, 0, p, n) != 1 || recv(in, b, 8, 0) != 1) { puts("FAILED unconnected"); return 1; }
  if (connect(out, p, n)) return 1;
  if (sendto(out, "b", 1, 0, p, n) != -1 || errno != EISCONN) { puts("this system does not have the problem"); return 1; }
  if (SendTo(out, "c", 1, 0, p, n) != 1 || recv(in, b, 8, 0) != 1 || b[0] != 'c') { puts("FAILED connected"); return 1; }
  puts("send_to: ok");
}
