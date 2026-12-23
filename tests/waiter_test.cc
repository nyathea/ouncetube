// The socket waiter: wake-ups, time-outs, sockets, and changes in callbacks.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <atomic>
#include <thread>
#include <vector>
#include "starboard/common/time.h"
#include "starboard/event.h"
#include "starboard/socket_waiter.h"
void SbEventHandle(const SbEvent*) {}
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static SbSocketAddress Local() { SbSocketAddress a = {}; a.type = kSbSocketAddressTypeIpv4; a.address[0] = 127; a.address[3] = 1; return a; }
static SbSocket Udp(SbSocketAddress* at) {
  SbSocket s = SbSocketCreate(kSbSocketAddressTypeIpv4, kSbSocketProtocolUdp);
  *at = Local(); CHECK(SbSocketBind(s, at) == kSbSocketOk && SbSocketGetLocalAddress(s, at)); return s;
}
struct State { int calls = 0; SbSocket other = nullptr; };
static void Read(SbSocketWaiter, SbSocket s, void* c, int ready) {
  char b[16]; CHECK(ready == kSbSocketWaiterInterestRead && SbSocketReceiveFrom(s, b, 16, nullptr) == 1); ++static_cast<State*>(c)->calls;
}
static void RemoveOther(SbSocketWaiter w, SbSocket s, void* c, int r) {
  auto* st = static_cast<State*>(c); Read(w, s, c, r); if (st->other) { SbSocketWaiterRemove(w, st->other == s ? s : st->other); st->other = nullptr; }
}
int main() {
  SbSocketWaiter w = SbSocketWaiterCreate(); CHECK(SbSocketWaiterIsValid(w));
  int64_t t = starboard::CurrentMonotonicTime();
  CHECK(SbSocketWaiterWaitTimed(w, 30000) == kSbSocketWaiterResultTimedOut);
  t = starboard::CurrentMonotonicTime() - t; CHECK(t >= 30000 && t < 300000);
  CHECK(SbSocketWaiterWaitTimed(w, 0) == kSbSocketWaiterResultTimedOut);
  SbSocketWaiterWakeUp(w); SbSocketWaiterWakeUp(w);  // Each counts once.
  CHECK(SbSocketWaiterWaitTimed(w, 1000000) == kSbSocketWaiterResultWokenUp);
  CHECK(SbSocketWaiterWaitTimed(w, 1000000) == kSbSocketWaiterResultWokenUp);
  CHECK(SbSocketWaiterWaitTimed(w, 0) == kSbSocketWaiterResultTimedOut);
  SbSocketAddress a, b, c; SbSocket s = Udp(&a), s2 = Udp(&b), out = Udp(&c);
  for (int with_socket = 0; with_socket < 2; ++with_socket) {
    if (with_socket) { static State idle; CHECK(SbSocketWaiterAdd(w, s, &idle, Read, kSbSocketWaiterInterestRead, true)); CHECK(!SbSocketWaiterAdd(w, s, &idle, Read, 1, true)); }
    constexpr int kThreads = 4, kEach = 5000;
    std::vector<std::thread> threads;
    for (int i = 0; i < kThreads; ++i) threads.emplace_back([&] { for (int j = 0; j < kEach; ++j) SbSocketWaiterWakeUp(w); });
    for (int i = 0; i < kThreads * kEach; ++i) CHECK(SbSocketWaiterWaitTimed(w, 5000000) == kSbSocketWaiterResultWokenUp);
    for (auto& x : threads) x.join();
    CHECK(SbSocketWaiterWaitTimed(w, 1000) == kSbSocketWaiterResultTimedOut);
    std::thread late([&] { usleep(20000); SbSocketWaiterWakeUp(w); });
    SbSocketWaiterWait(w); late.join();
  }
  CHECK(SbSocketWaiterRemove(w, s) && !SbSocketWaiterRemove(w, s));
  State once; CHECK(SbSocketWaiterAdd(w, s, &once, Read, kSbSocketWaiterInterestRead, false));
  SbSocketSendTo(out, "x", 1, &a); SbSocketWaiterWaitTimed(w, 50000); CHECK(once.calls == 1);
  SbSocketSendTo(out, "x", 1, &a); SbSocketWaiterWaitTimed(w, 20000); CHECK(once.calls == 1);
  char byte; SbSocketReceiveFrom(s, &byte, 1, nullptr);
  State both; both.other = s2; State both2; both2.other = s;
  SbSocketWaiterAdd(w, s, &both, RemoveOther, 1, true); SbSocketWaiterAdd(w, s2, &both2, RemoveOther, 1, true);
  SbSocketSendTo(out, "x", 1, &a); SbSocketSendTo(out, "x", 1, &b); SbSocketWaiterWaitTimed(w, 50000);
  CHECK(both.calls + both2.calls == 1);  // The first removed the second.
  CHECK(SbSocketWaiterDestroy(w));
  puts("waiter: ok");
}
