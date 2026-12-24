// The page's messages for the keyboard, through Cobalt's extension.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

#include "keyboard.h"
#include "starboard/extension/platform_service.h"
#include "starboard/system.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); return 1; } } while (0)

static void Receive(void*, const void*, uint64_t) {}

// Open() frees the name that it gets.
int main() {
  const auto* api = static_cast<const CobaltExtensionPlatformServiceApi*>(SbSystemGetExtension(kCobaltExtensionPlatformServiceName));
  CHECK(api && !api->Has(kKeyboardService) && !api->Open(nullptr, strdup(kKeyboardService), Receive));
  setenv("COBALT_KEYBOARD", "x", 1);
  CHECK(api->Has(kKeyboardService) && !api->Has("com.google.youtube.tv.SoftMic"));
  const CobaltExtensionPlatformService service = api->Open(nullptr, strdup(kKeyboardService), Receive);
  CHECK(service);
  const auto send = [&](std::string message) {
    uint64_t length = 99;
    bool invalid = true;
    void* const data = api->Send(service, &message[0], message.size(), &length, &invalid);
    const std::string answer(static_cast<const char*>(data ? data : ""), data ? length : 0);
    free(data);
    return invalid || (!data && length) ? "invalid" : answer;
  };
  std::string text = "old";
  CHECK(!KeyboardWanted(&text) && send("r") == "c");  // Nothing is open.
  CHECK(send("o") == "" && send("r") == "" && KeyboardWanted(&text) && text.empty() && !KeyboardWanted(&text));
  CHECK(send("r") == "" && send("oagain") == "" && !KeyboardWanted(&text));  // One at a time.
  KeyboardClosed("caf\xc3\xa9 \xf0\x9f\x98\x80\nr");
  CHECK(send("r") == "tcaf\xc3\xa9 \xf0\x9f\x98\x80\nr" && send("r") == "c");
  CHECK(send("ocaf\xc3\xa9") == "" && KeyboardWanted(&text) && text == "caf\xc3\xa9");
  KeyboardClosed(nullptr);
  CHECK(send("r") == "c" && send("") == "" && send("?") == "" && !KeyboardWanted(&text));
  api->Close(service);
  puts("keyboard: ok");
}
