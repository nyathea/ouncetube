// + closes the app, but asks first if the page can. The question is
// mods/ui/exitPrompt.js in OunceTube Injector.
#pragma once
#include <stdint.h>

#include <string>

enum class ExitStep { kNothing, kAsk, kClose };

class ExitState {
 public:
  // Call it often. `can_ask` is whether a page listens, `shown` whether it has
  // shown the question since the last kAsk.
  ExitStep Update(bool held, int64_t now, bool can_ask, bool shown);

 private:
  bool held_ = true;  // A press that began before the window does not count.
  bool asked_ = false;
  int64_t since_ = 0;
};

constexpr char kExitService[] = "com.nyathea.ouncetube.Exit";
void ExitPageOpened();
void ExitPageClosed();
// "shown", or "exit" when the user chose it.
std::string ExitMessage(const std::string& message);

bool ExitCanAsk();
bool ExitShown();
void ExitAsking();  // Before the page gets the key.
