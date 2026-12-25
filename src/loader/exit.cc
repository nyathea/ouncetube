#include "exit.h"

#include <atomic>

#include "starboard/common/log.h"
#include "starboard/system.h"

namespace {
constexpr int64_t kAnswerTime = 1'500'000;
std::atomic<int> g_pages;
std::atomic<bool> g_shown;
}  // namespace

ExitStep ExitState::Update(bool held, int64_t now, bool can_ask, bool shown) {
  const bool pressed = held && !held_;
  held_ = held;
  if (asked_ && shown) asked_ = false;
  if (asked_ && now - since_ >= kAnswerTime) {
    asked_ = false;
    return ExitStep::kClose;
  }
  if (!pressed || asked_) return ExitStep::kNothing;
  if (!can_ask) return ExitStep::kClose;
  asked_ = true;
  since_ = now;
  return ExitStep::kAsk;
}

void ExitPageOpened() { ++g_pages; }
void ExitPageClosed() { --g_pages; }
bool ExitCanAsk() { return g_pages > 0; }
bool ExitShown() { return g_shown; }
void ExitAsking() { g_shown = false; }

std::string ExitMessage(const std::string& message) {
  if (message == "shown") g_shown = true;
  if (message == "exit") {
    SB_LOG(INFO) << "Closing: the user chose it";
    SbSystemRequestStop(0);
  }
  return "";
}
