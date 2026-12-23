#include "player_thread.h"

#include "platform_media.h"

namespace {
struct Start {
  void* (*entry)(void*);
  void* context;
};
void* Run(void* context) {
  const Start start = *static_cast<Start*>(context);
  delete static_cast<Start*>(context);
  PlatformThreadUrgent();
  return start.entry(start.context);
}
}  // namespace

int PlayerThreadCreate(pthread_t* thread, const pthread_attr_t*, void* (*entry)(void*), void* context) {
  Start* start = new Start{entry, context};
  pthread_attr_t attributes;
  pthread_attr_init(&attributes);
  pthread_attr_setstacksize(&attributes, 1 << 20);
  const int result = pthread_create(thread, &attributes, &Run, start);
  pthread_attr_destroy(&attributes);
  if (result) delete start;
  return result;
}
