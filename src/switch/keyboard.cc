#include "keyboard.h"

#include <switch.h>

#include "show_keyboard.h"
#include "starboard/common/log.h"

namespace {
constexpr u32 kMostCharacters = 500;  // What the keyboard takes.
}

bool PlatformKeyboardAvailable() { return true; }

void ShowKeyboard(const std::string& text) {
  static char entered[kMostCharacters * 4 + 1];
  SwkbdConfig keyboard;
  Result rc = swkbdCreate(&keyboard, 0);
  if (R_SUCCEEDED(rc)) {
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetType(&keyboard, SwkbdType_Normal);  // Also other languages than English.
    swkbdConfigSetDicFlag(&keyboard, 1);
    swkbdConfigSetStringLenMax(&keyboard, kMostCharacters);
    swkbdConfigSetStringLenMin(&keyboard, 1);
    swkbdConfigSetGuideText(&keyboard, "Add a comment...");
    if (!text.empty()) swkbdConfigSetInitialText(&keyboard, text.c_str());
    entered[0] = 0;
    rc = swkbdShow(&keyboard, entered, sizeof(entered));
    swkbdClose(&keyboard);
  }
  const bool cancelled = rc == MAKERESULT(Module_Libnx, LibnxError_LibAppletBadExit);
  // Not what was typed.
  if (R_FAILED(rc) && !cancelled) SB_LOG(ERROR) << "Keyboard: " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
  else SB_LOG(INFO) << "Keyboard: " << (cancelled ? "cancelled" : "done");
  KeyboardClosed(R_SUCCEEDED(rc) && entered[0] ? entered : nullptr);
  volatile char* const typed = entered;
  for (size_t i = 0; i < sizeof(entered); ++i) typed[i] = 0;
}
