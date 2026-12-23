// Both waits on a condition variable, for leave.h. Also, the console converts a wait's end to nanoseconds, which overflows for the
// longest waits. A century is as good as forever.
#include <algorithm>

#include "leave.h"
#include "starboard/condition_variable.h"

extern "C" SbConditionVariableResult RawConditionVariableWaitTimed(SbConditionVariable*, SbMutex*, int64_t);
extern "C" SbConditionVariableResult RawConditionVariableWait(SbConditionVariable*, SbMutex*);

static void Wake(void* condition) { SbConditionVariableBroadcast(static_cast<SbConditionVariable*>(condition)); }

SbConditionVariableResult SbConditionVariableWait(SbConditionVariable* condition, SbMutex* mutex) {
  LeaveWait wait(Wake, condition);
  return RawConditionVariableWait(condition, mutex);
}

SbConditionVariableResult SbConditionVariableWaitTimed(SbConditionVariable* condition, SbMutex* mutex,
                                                       int64_t timeout) {
  LeaveWait wait(Wake, condition);
  return RawConditionVariableWaitTimed(condition, mutex, std::min<int64_t>(timeout, 3'000'000'000'000'000));
}
