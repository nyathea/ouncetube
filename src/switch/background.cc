#include "platform_background.h"

#include <string.h>
#include <switch.h>

#include <mutex>

#include "../background/switch/client.h"
#include "kaihen.h"
#include "starboard/common/log.h"

namespace {
std::mutex g_mutex;
BackgroundClient g_client, g_sound_client;
u64 g_failed;  // When it was not there.

std::string Code(Result rc) {
  char text[24];
  snprintf(text, sizeof(text), "%u-%04u", 2000 + R_MODULE(rc), R_DESCRIPTION(rc));
  return text;
}
}  // namespace

std::string PlatformPluginCard() { return "sdmc:"; }

uint64_t PlatformProcess() {
  u64 process = 0;
  svcGetProcessId(&process, CUR_PROCESS_HANDLE);
  return process;
}

bool PlatformPluginSend(uint32_t command, const void* input, size_t input_size, void* output, size_t output_size) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_client.IsOpen()) {
    const u64 now = armGetSystemTick();
    if (g_failed && armTicksToNs(now - g_failed) < 1'000'000'000) return false;
    if (!g_client.Open()) {
      g_failed = now;
      return false;
    }
    g_failed = 0;
  }
  return g_client.Send(command, input, input_size, output, output_size);
}

bool PlatformPluginSound(const int16_t* samples, BackgroundSoundKind kind, BackgroundSoundState* state) {
  // Whole pages, which the console need not copy.
  alignas(0x1000) static int16_t copy[kBackgroundPeriod * 2];
  static_assert(sizeof(copy) == 0x1000);
  if (samples) memcpy(copy, samples, sizeof(copy));
  return g_sound_client.Open() && g_sound_client.Sound(samples ? copy : nullptr, kind, state);
}

void PlatformPluginClose() {
  g_client.Close();
  g_sound_client.Close();
}

std::string PlatformPluginRun(PluginAction action, const std::function<bool()>& cancelled) {
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_client.Close();
    g_failed = 0;
  }
  Service ro = {}, hen = {};
  Result rc = kaihenGetRoSession(&ro);
  if (R_SUCCEEDED(rc)) rc = kaihenOpenHomebrewSession(&ro, &hen);
  if (R_FAILED(rc)) {
    SB_LOG(ERROR) << "kaiHEN does not answer: " << Code(rc);
    return "Background play needs kaiHEN";
  }
  HenPluginName name = {};
  strcpy(name.name, BACKGROUND_NAME);
  const HenPluginAction actions[] = {HenPluginAction_Start, HenPluginAction_Stop, HenPluginAction_Restart};
  HenPluginAction wanted = actions[static_cast<int>(action)];
  // It does one at a time, for anybody.
  for (int i = 0; i < 100 && !cancelled(); ++i) {
    rc = henRunPluginAction(&hen, &name, wanted);
    if (wanted == HenPluginAction_Start && rc == MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized)) {
      SB_LOG(WARNING) << "The background player runs, but does not answer";
      wanted = HenPluginAction_Restart;
      continue;
    }
    if (rc != KAIHEN_RESULT_PLUGIN_BUSY) break;
    svcSleepThread(100'000'000);
  }
  HenPluginActionStatus status = {};
  if (R_SUCCEEDED(rc)) {
    for (int i = 0; i < 300 && !cancelled(); ++i) {
      rc = henGetPluginActionStatus(&hen, &status);
      if (R_FAILED(rc) || status.phase == HenPluginActionPhase_Finished) break;
      svcSleepThread(50'000'000);
    }
    if (R_SUCCEEDED(rc)) rc = status.result;
  }
  serviceClose(&hen);
  SB_LOG(INFO) << "Background player, action " << static_cast<int>(action) << ": " << Code(rc) << ", step " << status.stage << ", outcome " << status.outcome;
  if (rc == KAIHEN_RESULT_UNKNOWN_COMMAND) return "This kaiHEN is too old for background play. Update it";
  if (R_FAILED(rc)) return "kaiHEN could not start the background player: " + Code(rc);
  if (action != PluginAction::kStop && status.outcome != HenPluginOutcome_Published) return "The background player did not start in time";
  return "";
}
