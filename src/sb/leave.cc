#include "leave.h"

#include <unistd.h>

#include <atomic>
#include <mutex>
#include <set>

#include "platform.h"
#include "starboard/common/time.h"

namespace {
struct Thread {
  std::mutex mutex;  // Keeps the object of a wait alive while it is woken.
  void (*wake)(void*) = nullptr;
  void* object = nullptr;
};
std::mutex& g_mutex = *new std::mutex;
std::set<Thread*>& g_threads = *new std::set<Thread*>;
std::atomic<bool> g_leaving{false};
thread_local Thread* t_thread;

// Nothing of the thread is cleaned up: its destructors are Cobalt's, which is
// not there any more.
void EndIfLeaving() {
  if (!g_leaving) return;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_threads.erase(t_thread);
  }
  PlatformThreadEnd();
}
}  // namespace

LeaveThread::LeaveThread() {
  t_thread = new Thread;
  std::lock_guard<std::mutex> lock(g_mutex);
  g_threads.insert(t_thread);
}
LeaveThread::~LeaveThread() {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_threads.erase(t_thread);
  }
  delete t_thread;
  t_thread = nullptr;
}

LeaveWait::LeaveWait(void (*wake)(void*), void* object) {
  if (!t_thread) return;
  EndIfLeaving();
  std::lock_guard<std::mutex> lock(t_thread->mutex);
  outer_wake_ = t_thread->wake;
  outer_object_ = t_thread->object;
  t_thread->wake = wake;
  t_thread->object = object;
}
LeaveWait::~LeaveWait() {
  if (!t_thread) return;
  {
    std::lock_guard<std::mutex> lock(t_thread->mutex);
    t_thread->wake = outer_wake_;
    t_thread->object = outer_object_;
  }
  EndIfLeaving();
}

int LeaveEndThreads(int64_t timeout_us) {
  g_leaving = true;
  const int64_t end = starboard::CurrentMonotonicTime() + timeout_us;
  for (;;) {
    {
      std::lock_guard<std::mutex> lock(g_mutex);
      // Again each time, as a thread may be just about to sleep.
      for (Thread* thread : g_threads) {
        std::lock_guard<std::mutex> wait_lock(thread->mutex);
        if (thread->wake) thread->wake(thread->object);
      }
      if (g_threads.empty() || starboard::CurrentMonotonicTime() >= end) return static_cast<int>(g_threads.size());
    }
    usleep(1000);
  }
}
