// When Cobalt gets its answer after the page did not load. Time, events and the
// connection are the test's.
#include <stdint.h>
#include <stdio.h>

#include <functional>
#include <vector>

#include "starboard/common/log.h"
#include "starboard/common/time.h"
#include "starboard/event.h"
#include "starboard/system.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); return 1; } } while (0)

static int64_t g_now = 1'000'000'000;
static bool g_offline;
struct Event { SbEventCallback callback; void* context; int64_t at; };
static std::vector<Event> g_events;
static SbEventId FakeSchedule(SbEventCallback callback, void* context, int64_t delay) {
  g_events.push_back({callback, context, g_now + delay});
  return 1;
}
static bool FakeOffline() { return g_offline; }
namespace starboard { static int64_t FakeTime() { return g_now; } }

#define SbEventSchedule FakeSchedule
#define SbSystemNetworkIsDisconnected FakeOffline
#define CurrentMonotonicTime FakeTime
#define SbSystemRaisePlatformError Raise
#include "src/sb/platform_error.cc"

static int g_answers;
static void Answer(SbSystemPlatformErrorResponse response, void* user_data) {
  if (response == kSbSystemPlatformErrorResponsePositive && user_data == &g_answers) ++g_answers;
}
static void Pass(double seconds) {
  for (const int64_t end = g_now + static_cast<int64_t>(seconds * 1e6); g_now < end; g_now += 100'000) {
    std::vector<Event> due, later;
    for (const Event& e : g_events) (e.at <= g_now ? due : later).push_back(e);
    g_events = later;
    for (const Event& e : due) e.callback(e.context);
  }
}

int main() {
  const auto type = kSbSystemPlatformErrorTypeConnectionError;
  CHECK(!Raise(type, nullptr, nullptr) && g_events.empty());
  // Online: at once, but not inside the call.
  CHECK(Raise(type, Answer, &g_answers) && g_answers == 0);
  Pass(0.2);
  CHECK(g_answers == 1 && g_events.empty());
  // Offline: soon after the connection is back, and once.
  g_offline = true;
  CHECK(Raise(type, Answer, &g_answers));
  Pass(50);
  CHECK(g_answers == 1 && g_events.size() == 1);
  g_offline = false;
  Pass(0.7);
  CHECK(g_answers == 2 && g_events.empty());
  // The console says offline all the time: anyway, but less and less often.
  g_offline = true;
  CHECK(Raise(type, Answer, &g_answers));
  Pass(119);
  CHECK(g_answers == 2);
  Pass(2);
  CHECK(g_answers == 3);
  for (int i = 0; i < 20; ++i) {
    CHECK(Raise(type, Answer, &g_answers));
    Pass(961);
    CHECK(g_answers == 4 + i && g_events.empty());
  }
  puts("platform_error: ok");
}
