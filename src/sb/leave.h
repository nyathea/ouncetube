// Ends the threads that Cobalt still has when it stops. It leaves some to the
// end of the process, but on the console the process goes on: with the
// homebrew menu. They all sleep in Starboard's waits, so they end there.
#pragma once
#include <stdint.h>

// Around a thread's work, in SbThreadCreate.
class LeaveThread {
 public:
  LeaveThread();
  ~LeaveThread();
};

// Around a wait. `wake` ends the wait of `object`, from another thread.
class LeaveWait {
 public:
  LeaveWait(void (*wake)(void*), void* object);
  ~LeaveWait();

 private:
  void (*outer_wake_)(void*) = nullptr;  // A socket waiter's callback can wait too.
  void* outer_object_ = nullptr;
};

// Returns how many threads did not end within the time. No thread may start
// Starboard's work afterwards.
int LeaveEndThreads(int64_t timeout_us);
