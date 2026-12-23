#include "platform_service.h"

#include <stdlib.h>
#include <string.h>

#include <string>

#include "platform_media.h"
#include "starboard/common/log.h"
#include "starboard/extension/platform_service.h"

struct CobaltExtensionPlatformServicePrivate {
  void* context;
  ReceiveMessageCallback receive;
};

namespace {
constexpr char kSoftMic[] = "com.google.youtube.tv.SoftMic";

bool Has(const char* name) { return !strcmp(name, kSoftMic) && PlatformMicrophoneAvailable(); }

CobaltExtensionPlatformService Open(void* context, const char* name, ReceiveMessageCallback receive) {
  const bool has = Has(name);
  free(const_cast<char*>(name));  // From Cobalt's new[], which is our malloc().
  return has ? new CobaltExtensionPlatformServicePrivate{context, receive} : kCobaltExtensionPlatformServiceInvalid;
}

void Close(CobaltExtensionPlatformService service) { delete service; }

void* Send(CobaltExtensionPlatformService service, void* data, uint64_t length, uint64_t* output_length, bool* invalid) {
  const std::string message(static_cast<const char*>(data), length);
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
