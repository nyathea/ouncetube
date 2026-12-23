#include <pthread.h>
#include <string.h>

#include "egl_current.h"
#include "leave.h"
#include "platform.h"
#include "starboard/common/log.h"
#include "starboard/common/string.h"
#include "starboard/shared/pthread/types_internal.h"
#include "starboard/thread.h"

namespace {
struct Start {
  SbThreadEntryPoint entry;
  void* context;
  SbThreadPriority priority;
  char name[32];
};

void* Run(void* argument) {
  const Start start = *static_cast<Start*>(argument);
  delete static_cast<Start*>(argument);
  if (start.name[0]) SbThreadSetName(start.name);
  PlatformThreadStarted(start.priority);
  LeaveThread leave;
  void* const result = start.entry(start.context);
  EglReleaseForReal();
  return result;
}
}  // namespace

SbThread SbThreadCreate(int64_t stack_size, SbThreadPriority priority, SbThreadAffinity, bool joinable,
                        const char* name, SbThreadEntryPoint entry, void* context) {
  if (stack_size < 0 || !entry) return kSbThreadInvalid;
  // The console's default stack, 128 KiB, is too small for Cobalt, and the
  // GPU driver compiles shaders on the thread that draws.
  if (stack_size < 4 * 1024 * 1024) stack_size = 4 * 1024 * 1024;
  auto* start = new Start{entry, context, priority, {}};
  if (name) starboard::strlcpy(start->name, name, sizeof(start->name));
  pthread_attr_t attributes;
  pthread_attr_init(&attributes);
  pthread_attr_setdetachstate(&attributes, joinable ? PTHREAD_CREATE_JOINABLE : PTHREAD_CREATE_DETACHED);
  pthread_attr_setstacksize(&attributes, (stack_size + 0xFFF) & ~0xFFFLL);
  SbThread thread = kSbThreadInvalid;
  const int result = pthread_create(SB_PTHREAD_INTERNAL_THREAD_PTR(thread), &attributes, Run, start);
  pthread_attr_destroy(&attributes);
  if (!result) return thread;
  SB_LOG(ERROR) << "Cannot start thread " << start->name << ": " << strerror(result);
  delete start;
  return kSbThreadInvalid;
}
