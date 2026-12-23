// Cobalt's calls to the microphone, with a file that the test bed hears.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "starboard/extension/platform_service.h"
#include "starboard/microphone.h"
#include "starboard/system.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); fflush(stdout); _exit(1); } } while (0)

static std::string g_answer;
static void Receive(void* context, const void* data, uint64_t length) {
  CHECK(context == &g_answer);
  g_answer.assign(static_cast<const char*>(data), length);
}

int main() {
  const auto* service = static_cast<const CobaltExtensionPlatformServiceApi*>(SbSystemGetExtension(kCobaltExtensionPlatformServiceName));
  CHECK(service);
  SbMicrophoneInfo info;
  CHECK(SbMicrophoneGetAvailable(&info, 1) == 0 && !service->Has("com.google.youtube.tv.SoftMic"));

  // Half a second of 440 Hz.
  char path[] = "/tmp/microphoneXXXXXX";
  FILE* file = fdopen(mkstemp(path), "wb");
  for (int i = 0; i < 24000; ++i) {
    const int16_t sample = static_cast<int16_t>(8000 * sin(2 * M_PI * 440 * i / 48000));
    fwrite(&sample, 2, 1, file);
  }
  fclose(file);
  setenv("COBALT_MICROPHONE", path, 1);

  CHECK(SbMicrophoneGetAvailable(&info, 1) == 1 && SbMicrophoneIdIsValid(info.id));
  CHECK(SbMicrophoneIsSampleRateSupported(info.id, 16000) && !SbMicrophoneIsSampleRateSupported(info.id, 44100));
  CHECK(!SbMicrophoneIsValid(SbMicrophoneCreate(info.id, 44100, 8192)) && !SbMicrophoneIsValid(SbMicrophoneCreate(info.id, 16000, 0)));
  const SbMicrophone microphone = SbMicrophoneCreate(info.id, 16000, 8192);
  CHECK(SbMicrophoneIsValid(microphone) && !SbMicrophoneIsValid(SbMicrophoneCreate(info.id, 16000, 8192)));  // One at a time.
  int16_t samples[4096];
  CHECK(SbMicrophoneRead(microphone, samples, sizeof(samples)) < 0);
  CHECK(SbMicrophoneOpen(microphone));
  std::vector<int16_t> heard;
  while (heard.size() < 12000) {
    const int bytes = SbMicrophoneRead(microphone, samples, sizeof(samples));
    CHECK(bytes >= 0 && bytes % 2 == 0);
    heard.insert(heard.end(), samples, samples + bytes / 2);
    usleep(16000);
  }
  CHECK(SbMicrophoneClose(microphone) && SbMicrophoneClose(microphone) && SbMicrophoneRead(microphone, samples, 2) < 0);
  int crossings = 0, peak = 0;
  for (int i = 1; i < 8000; ++i) {
    crossings += (heard[i - 1] < 0) != (heard[i] < 0);
    peak = std::max(peak, abs(heard[i]));
  }
  CHECK(abs(crossings - 440) <= 2 && peak > 7500 && peak <= 8000);  // Still 440 Hz at 16 kHz.
  for (int i = 8010; i < 12000; ++i) CHECK(!heard[i]);
  SbMicrophoneDestroy(microphone);
  const SbMicrophone next = SbMicrophoneCreate(info.id, 48000, 8192);
  CHECK(SbMicrophoneIsValid(next));
  SbMicrophoneDestroy(next);

  CHECK(service->Has("com.google.youtube.tv.SoftMic") && !service->Has("other"));
  const auto opened = service->Open(&g_answer, strdup("com.google.youtube.tv.SoftMic"), Receive);
  CHECK(CobaltExtensionPlatformServiceIsValid(opened) && !CobaltExtensionPlatformServiceIsValid(service->Open(&g_answer, strdup("other"), Receive)));
  uint64_t length = 0;
  bool invalid = true;
  char ask[] = "\"getMicSupport\"";
  bool* understood = static_cast<bool*>(service->Send(opened, ask, strlen(ask), &length, &invalid));
  CHECK(length == sizeof(bool) && *understood && !invalid && g_answer.find("\"hasSoftMicSupport\": true") != std::string::npos);
  free(understood);
  char other[] = "\"other\"";
  understood = static_cast<bool*>(service->Send(opened, other, strlen(other), &length, &invalid));
  CHECK(!*understood);
  free(understood);
  service->Close(opened);
  unlink(path);
  puts("microphone: ok");
  fflush(stdout);
  _exit(0);
}
