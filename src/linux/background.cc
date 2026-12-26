// The test bed has the background player in the same process. COBALT_BACKGROUND
// is a video that it plays when the app starts, as "ID,position in ms", or
// "ID,position,other ID" to go on to another one after a second.
// COBALT_OVERLAY is what the overlay sends, as "second:action/value,…".
// COBALT_HOME is when the HOME Menu is open, as "second:seconds,…": the app gets
// no answer until then, so that it stands still. COBALT_SLEEP is the same for the
// sleep of the console, but the app does not stand still because of it. With
// COBALT_POWER_MENU it only seemed to sleep.
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "../background/platform.h"
#include "../background/player.h"
#include "platform.h"
#include "platform_background.h"
#include "sound.h"

namespace {
Player* g_player;
timespec g_begin;
FakeSound& g_sound = *new FakeSound;

uint32_t Moved() {
  timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return static_cast<uint32_t>((now.tv_sec - g_begin.tv_sec) * 1000 + (now.tv_nsec - g_begin.tv_nsec) / 1000000);
}

void* Overlay(void*) {
  const char* at = getenv("COBALT_OVERLAY");
  double second;
  BackgroundControl control;
  for (int size; at && sscanf(at, "%lf:%u/%u%n", &second, &control.action, &control.value, &size) == 3; at += size + (at[size] == ',')) {
    while (Moved() < second * 1000) usleep(20000);
    char answer[64];
    size_t answer_size;
    g_player->Command(kBackgroundControl, &control, sizeof(control), answer, &answer_size);
    background::Log("Overlay: action %u, %u", control.action, control.value);
  }
  return nullptr;
}

void* Network(void*) {
  g_player->RunNetwork();
  return nullptr;
}
void* Sound(void*) {
  g_player->RunSound();
  return nullptr;
}
void* Ticks(void*) {
  for (; g_player->Tick(); usleep(250000)) {}
  background::Log("Would end");
  return nullptr;
}
void* Sleeps(void*) {
  const char* at = getenv("COBALT_SLEEP");
  const bool sleeps = !getenv("COBALT_POWER_MENU");
  double second, length;
  for (int size; at && sscanf(at, "%lf:%lf%n", &second, &length, &size) == 2; at += size + (at[size] == ',')) {
    while (Moved() < second * 1000) usleep(5000);
    g_player->Sleep();
    background::Log("The console sleeps");
    while (Moved() < (second + length) * 1000) usleep(5000);
    background::Log("The console wakes up");
    g_player->Wake(sleeps);
  }
  return nullptr;
}
void Run(void* (*entry)(void*)) {
  pthread_t thread;
  if (!pthread_create(&thread, nullptr, entry, nullptr)) pthread_detach(thread);
}

void WhileHome() {
  const char* at = getenv("COBALT_HOME");
  double second, length;
  for (int size; at && sscanf(at, "%lf:%lf%n", &second, &length, &size) == 2; at += size + (at[size] == ',')) {
    if (Moved() < second * 1000 || Moved() > (second + length) * 1000) continue;
    background::Log("HOME");
    while (Moved() < (second + length) * 1000) usleep(5000);
    background::Log("Back from HOME");
  }
}

void Write(BackgroundText text, const std::string& value) {
  BackgroundPart part = {};
  size_t size;
  char answer[64];
  part.text = static_cast<uint16_t>(text);
  part.size = static_cast<uint16_t>(value.size());
  memcpy(part.data, value.data(), value.size());
  g_player->Command(kBackgroundWrite, &part, sizeof(part), answer, &size);
}

void* GoOn(void*) {
  sleep(1);
  const BackgroundControl next = {kActionNext, 0};
  char answer[64];
  size_t size;
  g_player->Command(kBackgroundControl, &next, sizeof(next), answer, &size);
  return nullptr;
}

// As the app of before left it.
void* Start(void*) {
  g_player = new Player;
  clock_gettime(CLOCK_MONOTONIC, &g_begin);
  Run(Network);
  Run(Sound);
  Run(Ticks);
  const char* const video = getenv("COBALT_BACKGROUND");
  if (!video) {
    Run(Overlay);
    Run(Sleeps);
    return nullptr;
  }
  const std::string text = video;
  Write(kTextVideo, text.substr(0, 11));
  Write(kTextList, text.substr(0, 11) + (text.size() > 20 ? "," + text.substr(text.size() - 11) : ""));
  BackgroundApp app = {};
  app.process = 1;
  app.position_ms = static_cast<uint32_t>(atoi(text.c_str() + 12));
  app.watching = app.playing = app.changed = app.left = 1;
  char answer[64];
  size_t size;
  g_player->Command(kBackgroundApp, &app, sizeof(app), answer, &size);
  BackgroundState state;
  for (int i = 0; i < 1000 && (!g_player->Command(kBackgroundState, nullptr, 0, &state, &size) || state.mode != kModePlaying); ++i) usleep(10000);
  clock_gettime(CLOCK_MONOTONIC, &g_begin);
  Run(Overlay);
  Run(Sleeps);
  if (text.size() > 20) Run(GoOn);
  return nullptr;
}
}  // namespace

std::string PlatformPluginCard() {
  const std::string card = std::string(PlatformRoot()) + "/card";
  mkdir(card.c_str(), 0777);
  return card;
}
uint64_t PlatformProcess() { return static_cast<uint64_t>(getpid()); }

std::string PlatformPluginRun(PluginAction action, const std::function<bool()>&) {
  background::Log("Action %d", static_cast<int>(action));
  return getenv("COBALT_BACKGROUND_FAILS") ? "This kaiHEN is too old for background play. Update it" : "";
}

bool PlatformPluginSend(uint32_t command, const void* input, size_t input_size, void* output, size_t output_size) {
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  pthread_once(&once, [] { Start(nullptr); });
  WhileHome();
  char answer[64] = {}, in[64] = {};
  size_t size = 0;
  if (input_size) memcpy(in, input, input_size);
  if (!g_player->Command(command, in, sizeof(in), answer, &size)) return false;
  if (command == kBackgroundApp) {
    const BackgroundApp& app = *static_cast<const BackgroundApp*>(input);
    background::Log("App: at %u of %u ms, watching %d, playing %d, changed %d, left %d, list %d", app.position_ms, app.duration_ms, app.watching, app.playing, app.changed, app.left, app.whole_list);
  } else if (command == kBackgroundWrite) {
    const BackgroundPart& part = *static_cast<const BackgroundPart*>(input);
    background::Log("Text %d at %d: %.*s", part.text, part.offset, part.size, part.data);
  } else if (command == kBackgroundControl) {
    background::Log("Control %u", static_cast<const BackgroundControl*>(input)->action);
  }
  if (output_size) memcpy(output, answer, output_size);
  return true;
}

bool PlatformPluginSound(const int16_t* samples, BackgroundSoundKind kind, BackgroundSoundState* state) {
  if (!g_player) return false;
  WhileHome();
  *state = g_player->Sound(samples, kind);
  return true;
}

namespace background {
// With the curl command. It puts the status after the answer.
int Fetch(const Request& request, const std::function<void(const char*, size_t)>& receive, const std::function<bool()>& cancelled) {
  const auto quoted = [](const std::string& text) {
    std::string result = "'";
    for (const char c : text) result += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return result + "'";
  };
  std::string command = "LD_LIBRARY_PATH= exec curl -s --compressed --max-time 30 -w '%{http_code}'";
  for (const std::string& header : request.headers) command += " -H " + quoted(header);
  if (!request.body.empty()) command += " --data-binary " + quoted(request.body);
  FILE* const pipe = popen((command + " " + quoted(request.url)).c_str(), "r");
  if (!pipe) return 0;
  std::string rest;
  char part[16384];
  bool wanted = true;
  while (const size_t size = wanted ? fread(part, 1, sizeof(part), pipe) : 0) {
    rest.append(part, size);
    if (rest.size() > 3) receive(rest.data(), rest.size() - 3), rest.erase(0, rest.size() - 3);
    wanted = !cancelled();
  }
  return pclose(pipe) || !wanted ? 0 : atoi(rest.c_str());
}
bool SoundOpen() {
  g_sound.Open();
  return true;
}
void SoundClose() { g_sound.Close(); }
void SoundMute() {}
void SoundFlush() {}  // As on the console, where it does not do much.
bool SoundQueue(const int16_t* samples, int frames) {
  g_sound.Queue(samples, frames);
  return true;
}
int SoundFinished() { return g_sound.Finished(); }
void SoundThreadStarted() {}
uint64_t Application() { return 1; }
void Log(const char* format, ...) {
  char text[512];
  const int start = snprintf(text, sizeof(text), "Background player %.3f: ", g_player ? Moved() / 1000.0 : 0.0);
  va_list arguments;
  va_start(arguments, format);
  vsnprintf(text + start, sizeof(text) - start - 1, format, arguments);
  va_end(arguments);
  PlatformLog((std::string(text) + "\n").c_str());
}
}  // namespace background
