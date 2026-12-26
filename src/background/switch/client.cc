#include "client.h"

#include <string.h>

#include "kaihen.h"

bool BackgroundClient::Open() {
  if (open_) return true;
  Service ro = {}, hen = {};
  if (R_FAILED(kaihenGetRoSession(&ro)) || R_FAILED(kaihenOpenHomebrewSession(&ro, &hen))) return false;
  HenPluginName name = {};
  strcpy(name.name, BACKGROUND_NAME);
  open_ = R_SUCCEEDED(henOpenPlugin(&hen, &name, &service_));
  serviceClose(&hen);
  return open_;
}

void BackgroundClient::Close() {
  if (open_) serviceClose(&service_);
  open_ = false;
}

// When the player has too many connections, it closes the one that was quiet for
// longest. Then this needs a new one.
template <typename Request>
bool BackgroundClient::Try(Request request) {
  if (!open_) return false;
  Result rc = request();
  if (R_SUCCEEDED(rc)) return true;
  Close();
  if (rc != KERNELRESULT(ConnectionClosed) || !Open()) return false;
  rc = request();
  if (R_FAILED(rc)) Close();
  return R_SUCCEEDED(rc);
}

bool BackgroundClient::Send(uint32_t command, const void* input, size_t input_size, void* output, size_t output_size) {
  return Try([&] {
    const SfDispatchParams parameters = {};
    return serviceDispatchImpl(&service_, command, input, static_cast<u32>(input_size), output, static_cast<u32>(output_size), parameters);
  });
}

bool BackgroundClient::Sound(const int16_t* samples, BackgroundSoundKind kind, BackgroundSoundState* state) {
  const BackgroundSoundInput input = {kind};
  if (!samples) return Send(kBackgroundSound, &input, sizeof(input), state, sizeof(*state));
  return Try([&] {
    return serviceDispatchInOut(&service_, kBackgroundSound, input, *state,
                                .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
                                .buffers = {{samples, kBackgroundPeriod * 4}});
  });
}

bool BackgroundClient::Read(BackgroundText text, size_t offset, char* data, size_t size) {
  const BackgroundRange range = {text, static_cast<uint32_t>(offset)};
  return Send(kBackgroundRead, &range, sizeof(range), data, size);
}
