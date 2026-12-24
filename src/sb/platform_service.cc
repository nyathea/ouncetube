#include "platform_service.h"

#include <stdlib.h>
#include <string.h>

#include <string>

#include "keyboard.h"
#include "platform_media.h"
#include "starboard/common/log.h"
#include "starboard/extension/platform_service.h"

struct CobaltExtensionPlatformServicePrivate {
  void* context;
  ReceiveMessageCallback receive;
  bool keyboard;
};

namespace {
constexpr char kSoftMic[] = "com.google.youtube.tv.SoftMic";

bool IsKeyboard(const char* name) { return !strcmp(name, kKeyboardService); }

bool Has(const char* name) {
  return (!strcmp(name, kSoftMic) && PlatformMicrophoneAvailable()) || (IsKeyboard(name) && PlatformKeyboardAvailable());
}

CobaltExtensionPlatformService Open(void* context, const char* name, ReceiveMessageCallback receive) {
  const bool has = Has(name), keyboard = IsKeyboard(name);
  free(const_cast<char*>(name));  // From Cobalt's new[], which is our malloc().
  return has ? new CobaltExtensionPlatformServicePrivate{context, receive, keyboard} : kCobaltExtensionPlatformServiceInvalid;
}

void Close(CobaltExtensionPlatformService service) { delete service; }

void* Send(CobaltExtensionPlatformService service, void* data, uint64_t length, uint64_t* output_length, bool* invalid) {
  const std::string message(static_cast<const char*>(data), length);
  if (service->keyboard) {
    std::string answer;
    *invalid = false;
    if (!KeyboardMessage(message, &answer)) SB_LOG(ERROR) << "Keyboard: unknown message";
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
