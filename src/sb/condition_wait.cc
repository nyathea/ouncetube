// The console converts a wait's end to nanoseconds, which overflows for the
// longest waits. A century is as good as forever.
#include <algorithm>

#include "starboard/condition_variable.h"

extern "C" SbConditionVariableResult RawConditionVariableWaitTimed(SbConditionVariable*, SbMutex*, int64_t);

SbConditionVariableResult SbConditionVariableWaitTimed(SbConditionVariable* condition, SbMutex* mutex,
                                                       int64_t timeout) {
  return RawConditionVariableWaitTimed(condition, mutex, std::min<int64_t>(timeout, 3'000'000'000'000'000));
}
