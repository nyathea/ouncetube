#include "platform_service.h"

#include <stdlib.h>
#include <string.h>

#include <string>

#include "background.h"
#include "exit.h"
#include "keyboard.h"
#include "platform_media.h"
#include "settings.h"
#include "starboard/common/log.h"
#include "starboard/extension/platform_service.h"
#include "update.h"

using Answer = std::string (*)(const std::string& message);

struct CobaltExtensionPlatformServicePrivate {
  void* context;
  ReceiveMessageCallback receive;
  Answer answer;  // Of our own services. nullptr is the microphone.
};

namespace {
constexpr char kSoftMic[] = "com.google.youtube.tv.SoftMic";
constexpr char kScreen[] = "com.nyathea.ouncetube.Screen";  // For src/loader/screen.js.

std::string KeyboardAnswer(const std::string& message) {
  std::string answer;
  if (!KeyboardMessage(message, &answer)) SB_LOG(ERROR) << "Keyboard: unknown message";
  return answer;
}

Answer Find(const char* name) {
  if (!strcmp(name, kKeyboardService) && PlatformKeyboardAvailable()) return KeyboardAnswer;
  if (!strcmp(name, kScreen)) return [](const std::string&) { return VideoLimit(); };
  if (!strcmp(name, kSettingsService)) return SettingsMessage;
  if (!strcmp(name, kExitService)) return ExitMessage;
  if (!strcmp(name, kBackgroundService)) return BackgroundMessage;
  if (!strcmp(name, kUpdateService) && !PlatformAppFile().empty()) return UpdateMessage;
  return nullptr;
}

bool Has(const char* name) {
  return (!strcmp(name, kSoftMic) && PlatformMicrophoneAvailable()) || Find(name);
}

CobaltExtensionPlatformService Open(void* context, const char* name, ReceiveMessageCallback receive) {
  const bool has = Has(name);
  const Answer answer = Find(name);
  if (answer == ExitMessage) ExitPageOpened();
  free(const_cast<char*>(name));  // From Cobalt's new[], which is our malloc().
  return has ? new CobaltExtensionPlatformServicePrivate{context, receive, answer} : kCobaltExtensionPlatformServiceInvalid;
}

void Close(CobaltExtensionPlatformService service) {
  if (service->answer == ExitMessage) ExitPageClosed();
  delete service;
}

void* Send(CobaltExtensionPlatformService service, void* data, uint64_t length, uint64_t* output_length, bool* invalid) {
  const std::string message(static_cast<const char*>(data), length);
  if (service->answer) {
    const std::string answer = service->answer(message);
    *invalid = false;
    *output_length = answer.size();
    if (answer.empty()) return nullptr;
    void* const copy = malloc(answer.size());
    memcpy(copy, answer.data(), answer.size());
    return copy;
  }
  const bool asked = message == "\"getMicSupport\"";
  if (asked) {
    constexpr char kSupport[] = "{\"hasHardMicSupport\": false, \"hasSoftMicSupport\": true, \"micGesture\": \"TAP\"}";
    service->receive(service->context, kSupport, sizeof(kSupport) - 1);
  }
  *invalid = false;
  *output_length = sizeof(bool);
  bool* const understood = static_cast<bool*>(malloc(sizeof(bool)));
  *understood = asked || message == "\"notifySearchActive\"" || message == "\"notifySearchInactive\"";
  return understood;
}

const CobaltExtensionPlatformServiceApi kApi = {kCobaltExtensionPlatformServiceName, 1, Has, Open, Close, Send};
}  // namespace

const void* PlatformServiceExtension() { return &kApi; }
