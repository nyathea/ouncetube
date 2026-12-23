// Threads that sleep in each of Starboard's waits, as Cobalt leaves them: all
// end, and one that never waits is counted.
#include <arpa/inet.h>
#include <dirent.h>
#include <stdio.h>
#include <unistd.h>

#include <atomic>

#include "leave.h"
#include "starboard/common/time.h"
#include "starboard/condition_variable.h"
#include "starboard/mutex.h"
#include "starboard/socket.h"
#include "starboard/socket_waiter.h"
#include "starboard/thread.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); fflush(stdout); _exit(1); } } while (0)

namespace {
std::atomic<int> g_ready, g_returned;
std::atomic<bool> g_spin{true};
int Threads() {
  int count = -2;  // . and ..
  DIR* tasks = opendir("/proc/self/task");
  while (readdir(tasks)) ++count;
  closedir(tasks);
  return count;
}
void* Forever(void*) {
  SbMutex mutex;
  SbConditionVariable condition;
  SbMutexCreate(&mutex);
  SbConditionVariableCreate(&condition, &mutex);
  SbMutexAcquire(&mutex);
  ++g_ready;
  for (;;) SbConditionVariableWait(&condition, &mutex), ++g_returned;
}
void* Timed(void*) {
  SbMutex mutex;
  SbConditionVariable condition;
  SbMutexCreate(&mutex);
  SbConditionVariableCreate(&condition, &mutex);
  SbMutexAcquire(&mutex);
  ++g_ready;
  for (;;) SbConditionVariableWaitTimed(&condition, &mutex, kSbInt64Max), ++g_returned;
}
void* Waiter(void* with_socket) {
  SbSocketWaiter waiter = SbSocketWaiterCreate();
  if (with_socket) {
    SbSocket socket = SbSocketCreate(kSbSocketAddressTypeIpv4, kSbSocketProtocolUdp);
    CHECK(SbSocketWaiterAdd(waiter, socket, nullptr, [](SbSocketWaiter, SbSocket, void*, int) {},
                            kSbSocketWaiterInterestRead, true));
  }
  ++g_ready;
  for (;;) SbSocketWaiterWait(waiter), ++g_returned;
}
void* Busy(void*) {
  ++g_ready;
  while (g_spin) usleep(1000);
  return nullptr;
}
void* Done(void*) { return nullptr; }
SbThread Start(SbThreadEntryPoint entry, void* context = nullptr) {
  const SbThread thread = SbThreadCreate(0, kSbThreadNoPriority, kSbThreadNoAffinity, true, "test", entry, context);
  CHECK(SbThreadIsValid(thread));
  return thread;
}
}  // namespace

int main() {
  SbThreadJoin(Start(Done), nullptr);
  for (int i = 0; i < 5; ++i) Start(Forever), Start(Timed), Start(Waiter), Start(Waiter, &g_ready);
  const SbThread busy = Start(Busy);
  while (g_ready < 21) usleep(1000);
  CHECK(Threads() == 22 && !g_returned);
  const int64_t start = starboard::CurrentMonotonicTime();
  CHECK(LeaveEndThreads(300'000) == 1 && !g_returned);
  CHECK(starboard::CurrentMonotonicTime() - start < 600'000);
  g_spin = false;
  SbThreadJoin(busy, nullptr);
  CHECK(LeaveEndThreads(300'000) == 0);
  for (int i = 0; i < 100 && Threads() > 1; ++i) usleep(1000);
  CHECK(Threads() == 1);
  puts("leave_test: ok");
  fflush(stdout);
  _exit(0);
}
