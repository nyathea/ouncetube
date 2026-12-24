// The test bed's controller. $COBALT_KEYS is a list of second:button or
// second:button/milliseconds, for example "8:A,10.5:Down/2000". "8:900x500" taps
// the screen, as if it had 1920x1080 pixels.
// $COBALT_KEYBOARD is what is typed each time the keyboard opens, after what is
// there already; an empty one cancels.
#include "keys.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "input.h"
#include "keyboard.h"
#include "starboard/common/log.h"

bool PlatformKeyboardAvailable() { return getenv("COBALT_KEYBOARD"); }

void StartKeys() {
  struct Press { double start, end; uint32_t button; float x, y; };
  static const struct { const char* name; uint32_t button; } kNames[] = {
      {"Up", kInputUp}, {"Down", kInputDown}, {"Left", kInputLeft}, {"Right", kInputRight}, {"A", kInputA},
      {"B", kInputB}, {"X", kInputX}, {"Y", kInputY}, {"L", kInputL}, {"R", kInputR}, {"ZL", kInputZL},
      {"ZR", kInputZR}, {"Plus", kInputPlus}, {"Minus", kInputMinus}, {"StickL", kInputStickL}, {"StickR", kInputStickR}};
  const char* text = getenv("COBALT_KEYS");
  if (!text || !*text) return;
  std::vector<Press> presses;
  std::stringstream list(text);
  for (std::string item; std::getline(list, item, ',');) {
    const size_t colon = item.find(':'), slash = item.find('/');
    if (colon == std::string::npos) continue;
    const std::string name = item.substr(colon + 1, slash == std::string::npos ? slash : slash - colon - 1);
    const double start = atof(item.c_str());
    const double length = slash == std::string::npos ? 0.1 : atof(item.c_str() + slash + 1) / 1000;
    float x = 0, y = 0;
    bool known = sscanf(name.c_str(), "%fx%f", &x, &y) == 2;
    if (known) presses.push_back({start, start, 0, x / 1920, y / 1080});
    for (const auto& n : kNames)
      if (name == n.name) presses.push_back({start, start + length, n.button, 0, 0}), known = true;
    if (!known) SB_LOG(ERROR) << "Unknown button " << name;
  }
  std::thread([presses]() mutable {
    const auto begin = std::chrono::steady_clock::now();
    for (;; std::this_thread::sleep_for(std::chrono::milliseconds(16))) {
      const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
      uint32_t held = 0;
      for (Press& p : presses) {
        if (now >= p.start && now < p.end) held |= p.button;
        if (p.button || now < p.start) continue;
        InputTap(p.x, p.y);
        p.start = 1e9;  // Once.
      }
      InputUpdate(held);
      std::string text;
      if (!KeyboardWanted(&text)) continue;
      const std::string more = PlatformKeyboardAvailable() ? getenv("COBALT_KEYBOARD") : "";
      SB_LOG(INFO) << "Keyboard: open with " << text.size() << " bytes";
      std::this_thread::sleep_for(std::chrono::seconds(1));
      KeyboardClosed(more.empty() ? nullptr : (text + more).c_str());
    }
  }).detach();
}
