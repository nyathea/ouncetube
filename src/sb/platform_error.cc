// Cobalt could not load YouTube's page, and asks what to do. The answer is to try
// again, as soon as the console is online. Until then the splash screen stays, and
// src/loader/offline.js says why.
//
// Not the console's own error window: it keeps a report of each error.
#include <algorithm>

#include "starboard/common/log.h"
#include "starboard/common/time.h"
#include "starboard/event.h"
#include "starboard/system.h"

namespace {
constexpr int64_t kInterval = 500'000;  // us
// If the console says that it is offline and is wrong. It doubles, as Cobalt
// waits 1 s, 2 s, 4 s and so on itself between two tries, and we notice a new
// connection sooner than that.
constexpr int64_t kTryAnyway = 30'000'000;
int g_errors;

struct Error {
  SbSystemPlatformErrorCallback callback;
  void* user_data;
  int64_t try_anyway;
};

// On Cobalt's main thread, so never after Cobalt has stopped.
void Check(void* context) {
  Error* const error = static_cast<Error*>(context);
  const bool offline = SbSystemNetworkIsDisconnected();
  if (offline && starboard::CurrentMonotonicTime() < error->try_anyway) {
    SbEventSchedule(&Check, error, kInterval);
    return;
  }
  SB_LOG(INFO) << "Trying again, " << (offline ? "though offline" : "online");
  error->callback(kSbSystemPlatformErrorResponsePositive, error->user_data);
  delete error;
}
}  // namespace

bool SbSystemRaisePlatformError(SbSystemPlatformErrorType type, SbSystemPlatformErrorCallback callback, void* user_data) {
  if (type != kSbSystemPlatformErrorTypeConnectionError || !callback) return false;
  const int64_t wait = kTryAnyway << std::min(g_errors++, 5);
  SB_LOG(WARNING) << "YouTube's page did not load, " << (SbSystemNetworkIsDisconnected() ? "offline" : "online");
  // Not right here: Cobalt has not finished with the error yet.
  SbEventSchedule(&Check, new Error{callback, user_data, starboard::CurrentMonotonicTime() + wait}, 0);
  return true;
}
