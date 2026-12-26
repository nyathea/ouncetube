// The background player as a kaiHEN plugin: a program without a screen, which
// OunceTube installs and starts (src/loader/background.cc). It ends itself once
// there is nothing to play.
#include <curl/curl.h>
#include <errno.h>
#include <malloc.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <string>

#include "kaihen/plugin.h"
#include "platform.h"
#include "player.h"

#define ROOT "sdmc:/switch/ouncetube"
#define CERTIFICATES "sdmc:/kaihen/plugins/" BACKGROUND_NAME "/google.pem"

namespace {
size_t g_heap;

u64 SystemMemoryFree() {
  u64 all = 0, used = 0;  // All: also what this could still get.
  svcGetInfo(&all, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
  svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
  return all > used ? all - used : 0;
}
}  // namespace

extern "C" {
u32 __nx_applet_type = AppletType_None;
size_t __nx_heap_size = 0;
u32 __nx_fs_num_sessions = 1;
void __appInit(void) {}
void __appExit(void) {}

// This is the memory of the system: kaiHEN itself cannot be started again
// without some, which is why others keep 16 MB free, too. The player needs 8.
void __libnx_initheap(void) {
  extern char *fake_heap_start, *fake_heap_end;
  const u64 free = SystemMemoryFree();
  for (size_t size : {12u << 20, 10u << 20, 8u << 20}) {
    void* address = nullptr;
    if ((size > 8u << 20 && free < size + (16u << 20)) || R_FAILED(svcSetHeapSize(&address, size))) continue;
    g_heap = size;
    fake_heap_start = static_cast<char*>(address);
    fake_heap_end = fake_heap_start + size;
    return;
  }
  svcExitProcess();
}

// For FFmpeg. The console's C library has only the other one.
int posix_memalign(void** memory, size_t alignment, size_t size) {
  *memory = memalign(alignment, size);
  return *memory ? 0 : ENOMEM;
}
}  // extern "C"

namespace {
// The sound processor reads these itself. In the heap, as SW2Tide has them.
constexpr size_t kPeriodSize = background::kPeriod * 2 * sizeof(int16_t);
static_assert(kPeriodSize % 0x1000 == 0, "audout wants whole pages");
char* g_samples;
AudioOutBuffer g_buffers[background::kMostPeriods];
int g_next, g_queued;

PluginService g_service;
u64 g_started;
Mutex g_log_mutex;
std::string g_log;  // What is not in the file yet.

size_t Receive(char* data, size_t, size_t size, void* receive) {
  (*static_cast<const std::function<void(const char*, size_t)>*>(receive))(data, size);
  return size;
}
int Progress(void* cancelled, curl_off_t, curl_off_t, curl_off_t, curl_off_t) { return (*static_cast<const std::function<bool()>*>(cancelled))(); }

void* Network(void* player) {
  static_cast<Player*>(player)->RunNetwork();
  return nullptr;
}
void* Sound(void* player) {
  static_cast<Player*>(player)->RunSound();
  return nullptr;
}

Result Answer(u32 command, const void* input, size_t input_size, void* output, size_t* output_size, void* player) {
  if (command == kBackgroundSound) {
    BackgroundSoundInput sound;
    if (input_size < sizeof(sound)) return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    memcpy(&sound, input, sizeof(sound));
    size_t size = 0;
    const void* const samples = pluginServiceBuffer(&g_service, &size);
    const BackgroundSoundState state = static_cast<Player*>(player)->Sound(size == kBackgroundPeriod * 4 ? static_cast<const int16_t*>(samples) : nullptr, static_cast<BackgroundSoundKind>(sound.kind));
    memcpy(output, &state, sizeof(state));
    *output_size = sizeof(state);
    return 0;
  }
  return static_cast<Player*>(player)->Command(command, input, input_size, output, output_size) ? 0 : MAKERESULT(Module_Libnx, LibnxError_BadInput);
}

bool Start(pthread_t* thread, void* (*entry)(void*), void* argument, size_t stack) {
  pthread_attr_t attributes;
  pthread_attr_init(&attributes);
  pthread_attr_setstacksize(&attributes, stack);
  const bool ok = !pthread_create(thread, &attributes, entry, argument);
  pthread_attr_destroy(&attributes);
  return ok;
}

// The console asks before it sleeps, and goes on once all have answered. But the
// sound gets loud before it asks: as soon as the power button is down.
struct SleepWatch {
  Player* player;
  std::atomic<bool> end{false};
};
constexpr u64 kSecond = 1'000'000'000;
bool PowerButton() {
  HidSleepButtonState state = {};
  return hidGetSleepButtonStates(&state, 1) == 1 && state.buttons;
}
void* WatchSleep(void* argument) {
  SleepWatch& watch = *static_cast<SleepWatch*>(argument);
  PscPmModule module = {};
  Result rc = pscmInitialize();
  const bool has_service = R_SUCCEEDED(rc);
  // Asked before those that it depends on, and told last that the console is awake.
  const u32 needs[] = {PscPmModuleId_Audio};
  if (has_service) rc = pscmGetPmModule(&module, static_cast<PscPmModuleId>(0x4F54), needs, 1, true);
  const bool registered = R_SUCCEEDED(rc);
  // As Ultrahand has it: the event comes late or not at all, but without it the state may stay the same.
  Event pressed = {};
  Result button_rc = hidInitialize();
  const bool has_button = R_SUCCEEDED(button_rc);
  if (has_button) button_rc = hidsysInitialize();
  const bool has_events = has_button && R_SUCCEEDED(button_rc);
  if (has_events) button_rc = hidsysActivateSleepButton();
  if (has_events) hidsysAcquireSleepButtonEventHandle(&pressed, true);
  background::Log("Sleep: 0x%x, power button: 0x%x", rc, button_rc);
  PscPmState last = PscPmState_Awake;
  bool down = has_button && PowerButton(), silent = false;
  u64 silent_until = 0, ignored_until = 0;
  while (!watch.end) {
    if (registered) {
      rc = eventWait(&module.event, 20'000'000);
    } else {
      svcSleepThread(20'000'000);
    }
    const u64 now = armTicksToNs(armGetSystemTick());
    if (has_button && last == PscPmState_Awake) {
      const bool was_down = down;
      down = PowerButton();
      if (down && !was_down && now > ignored_until) {
        watch.player->Sleep();
        background::Log("Power button");
        silent = true;
      }
      if (down) silent_until = now + 3 * kSecond;  // The power menu opens after as long.
      if (silent && now > silent_until) {
        background::Log("Power button: the console stays awake");
        watch.player->Wake(false);
        silent = false;
      }
    }
    if (!registered || R_FAILED(rc)) continue;
    PscPmState state = PscPmState_Awake;
    u32 flags = 0;
    rc = pscPmModuleGetRequest(&module, &state, &flags);
    if (R_FAILED(rc)) {
      background::Log("Sleep: 0x%x", rc);
      continue;
    }
    // All others are some kind of sleep: the sound is off in 1 already, which
    // comes before 2, whatever libnx calls it.
    if (state == PscPmState_Awake) {
      watch.player->Wake(true);
      silent = false;
      down = has_button && PowerButton();  // It has woken the console.
      ignored_until = now + kSecond;
    } else {
      watch.player->Sleep();
    }
    rc = pscPmModuleAcknowledge(&module, state);
    background::Log("Sleep: from %d to %d, 0x%x", last, state, rc);
    last = state;
  }
  if (registered) {
    pscPmModuleFinalize(&module);
    eventClose(&module.event);
    pscPmModuleClose(&module);
  }
  if (has_service) pscmExit();
  eventClose(&pressed);
  if (has_events) hidsysExit();
  if (has_button) hidExit();
  return nullptr;
}

// The card can be slow, and the sound must not wait for it.
void WriteLog() {
  mutexLock(&g_log_mutex);
  std::string log;
  log.swap(g_log);
  mutexUnlock(&g_log_mutex);
  // Never left open, see Run().
  if (FILE* const file = log.empty() ? nullptr : fopen(ROOT "/background.log", "a")) {
    fwrite(log.data(), 1, log.size(), file);
    fclose(file);
  }
}

int Run(void*) {
  Handle ready = INVALID_HANDLE, control = INVALID_HANDLE;
  Result rc = pluginRuntimeInitializeWithService(&ready, &control);
  if (R_FAILED(rc)) return static_cast<int>(rc);
  g_started = armGetSystemTick();
  if (R_SUCCEEDED(fsInitialize())) fsdevMountSdmc();
  mkdir(ROOT, 0777);
  unlink(ROOT "/background-previous.log");
  rename(ROOT "/background.log", ROOT "/background-previous.log");
  background::Log("OunceTube " VERSION ", background player");
  background::Log("Memory: %u MB, %u MB are free for others", static_cast<unsigned>(g_heap >> 20), static_cast<unsigned>(SystemMemoryFree() >> 20));

  static Player player;
  Handle leave = INVALID_HANDLE;
  rc = pluginServiceStart(&g_service, control, Answer, &player);
  if (R_SUCCEEDED(rc)) rc = pluginServiceAcceptExit(&g_service, &leave);
  svcSignalEvent(ready);
  background::Log("Service: 0x%x", rc);
  WriteLog();
  if (R_SUCCEEDED(rc)) {
    SocketInitConfig sockets = *socketGetDefaultInitConfig();
    sockets.tcp_tx_buf_size = 0x8000;
    sockets.tcp_rx_buf_size = 0x20000;
    sockets.tcp_tx_buf_max_size = 0x20000;
    sockets.tcp_rx_buf_max_size = 0x40000;
    sockets.udp_tx_buf_size = sockets.udp_rx_buf_size = 0;
    sockets.num_bsd_sessions = 3;
    sockets.bsd_service_type = BsdServiceType_Auto;
    const Result sockets_rc = socketInitialize(&sockets);
    curl_global_init(CURL_GLOBAL_DEFAULT);
    background::Log("Sockets: 0x%x", sockets_rc);
    static SleepWatch sleep_watch{&player};
    pthread_t network, sound, sleep;
    const bool has_network = Start(&network, Network, &player, 256 << 10), has_sound = Start(&sound, Sound, &player, 256 << 10);
    const bool has_sleep = has_sound && Start(&sleep, WatchSleep, &sleep_watch, 32 << 10);
    if (!has_network || !has_sound || !has_sleep) background::Log("Cannot start the threads");
    u64 last_free = SystemMemoryFree();
    int last_clients = 0;
    while (R_FAILED(svcWaitSynchronizationSingle(leave, 250'000'000))) {
      const u64 free = SystemMemoryFree();
      if (std::max(free, last_free) - std::min(free, last_free) >= 4u << 20) {
        background::Log("Memory: %u MB are free for others", static_cast<unsigned>(free >> 20));
        last_free = free;
      }
      int clients = 0;
      mutexLock(&g_service.sessions_lock);
      for (const Handle session : g_service.sessions) clients += session != INVALID_HANDLE;
      mutexUnlock(&g_service.sessions_lock);
      if (clients != last_clients) background::Log("Connections: %d", last_clients = clients);
      WriteLog();
      if (!player.Tick()) break;
    }
    background::Log("Ending. Used %u KB of memory at most, %u MB are free for others", static_cast<unsigned>(mallinfo().arena >> 10), static_cast<unsigned>(SystemMemoryFree() >> 20));
    WriteLog();
    // First, as the console waits for its answers.
    sleep_watch.end = true;
    if (has_sleep) pthread_join(sleep, nullptr);
    player.End();
    if (has_network) pthread_join(network, nullptr);
    if (has_sound) pthread_join(sound, nullptr);
    curl_global_cleanup();
    if (R_SUCCEEDED(sockets_rc)) socketExit();
  }
  if (g_service.started) pluginServiceStop(&g_service);
  background::Log("Ended");
  WriteLog();
  // Nothing may have a file open now: that would stop the whole console.
  fsdevUnmountAll();
  fsExit();
  pluginRuntimeExit();
  return 0;
}
}  // namespace

namespace background {
int Fetch(const Request& request, const std::function<void(const char*, size_t)>& receive, const std::function<bool()>& cancelled) {
  static CURL* curl;  // Keeps the connections. Only one thread fetches.
  static bool own_certificates = true;
  CURLcode result = CURLE_FAILED_INIT;
  long status = 0;
  for (int attempt = 0; attempt < 2; ++attempt) {
    if (!curl) curl = curl_easy_init();
    if (!curl) return 0;
    curl_easy_reset(curl);
    curl_slist* headers = nullptr;
    for (const std::string& header : request.headers) headers = curl_slist_append(headers, header.c_str());
    curl_easy_setopt(curl, CURLOPT_URL, request.url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, static_cast<long>(CURL_HTTP_VERSION_1_1));
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");  // The list of a live stream has a megabyte without.
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CAINFO, own_certificates ? CERTIFICATES : nullptr);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 15L);
    curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 64L << 10);
    curl_easy_setopt(curl, CURLOPT_MAXCONNECTS, 3L);
    if (!request.body.empty()) {
      curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(request.body.size()));
      curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body.c_str());
    }
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, Receive);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &receive);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, Progress);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &cancelled);
    result = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    if (result == CURLE_OK) return static_cast<int>(status);
    curl_easy_cleanup(curl);  // With its connections: the console closes them when it sleeps.
    curl = nullptr;
    if (cancelled()) return 0;
    Log("Fetch: %s, %s certificates", curl_easy_strerror(result), own_certificates ? "our" : "the console's");
    if (result != CURLE_PEER_FAILED_VERIFICATION && result != CURLE_SSL_CACERT_BADFILE && result != CURLE_SSL_CONNECT_ERROR) break;
    own_certificates = !own_certificates;  // The console checks the server with either.
  }
  return 0;
}

bool SoundOpen() {
  if (!g_samples) g_samples = static_cast<char*>(memalign(0x1000, kPeriodSize * kMostPeriods));
  if (!g_samples) return false;
  Result rc = audoutInitialize();
  if (R_SUCCEEDED(rc)) rc = audoutStartAudioOut();
  if (R_FAILED(rc) || audoutGetSampleRate() != kRate || audoutGetChannelCount() != 2 || audoutGetPcmFormat() != PcmFormat_Int16) {
    Log("audout: 0x%x, %u Hz", rc, audoutGetSampleRate());
    audoutExit();
    return false;
  }
  g_next = g_queued = 0;
  return true;
}

void SoundClose() {
  audoutStopAudioOut();
  audoutExit();
}

void SoundMute() {
  const Result rc = audoutSetAudioOutVolume(0);
  if (R_SUCCEEDED(rc)) svcSleepThread(15'000'000);
  if (R_FAILED(rc)) Log("Mute: 0x%x", rc);
}

bool SoundQueue(const int16_t* samples, int frames) {
  if (g_queued == kMostPeriods) return false;
  AudioOutBuffer& buffer = g_buffers[g_next];
  char* const at = g_samples + kPeriodSize * g_next;
  memcpy(at, samples, static_cast<size_t>(frames) * 4);
  armDCacheFlush(at, kPeriodSize);
  buffer = {nullptr, at, kPeriodSize, static_cast<u64>(frames) * 4, 0};
  const Result rc = audoutAppendAudioOutBuffer(&buffer);
  if (R_FAILED(rc)) Log("audout: 0x%x", rc);
  if (R_FAILED(rc)) return false;
  g_next = (g_next + 1) % kMostPeriods;
  ++g_queued;
  return true;
}

int SoundFinished() {
  int finished = 0;
  for (; finished < g_queued; ++finished) {
    AudioOutBuffer* released = nullptr;
    u32 count = 0;
    if (R_FAILED(audoutGetReleasedAudioOutBuffer(&released, &count)) || !count) break;
  }
  g_queued -= finished;
  return finished;
}

void SoundFlush() {
  bool flushed = false;
  const Result rc = audoutFlushAudioOutBuffers(&flushed);
  u32 left = 0;
  audoutGetAudioOutBufferCount(&left);
  Log("Flush: 0x%x, %d, %u of %d left", rc, flushed, left, g_queued);
}

void SoundThreadStarted() {
  // Before other work, but it only takes a moment each time. Any core will do.
  u64 cores = 0;
  svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2B);
  if (R_SUCCEEDED(svcGetInfo(&cores, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)) && cores)
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 63 - __builtin_clzll(cores), static_cast<u32>(cores));
}

uint64_t Application() { return pluginRunningApplication(); }

void Log(const char* format, ...) {
  char text[256], time[32];
  va_list arguments;
  va_start(arguments, format);
  vsnprintf(text, sizeof(text), format, arguments);
  va_end(arguments);
  snprintf(time, sizeof(time), "%8.2f  ", static_cast<double>(armTicksToNs(armGetSystemTick() - g_started)) / 1e9);
  mutexLock(&g_log_mutex);
  if (g_log.size() < 64 << 10) g_log.append(time).append(text).append("\n");
  mutexUnlock(&g_log_mutex);
}
}  // namespace background

// The first thread's stack is small.
int main() { return pluginRunWithStack(Run, nullptr, 0x20000); }
