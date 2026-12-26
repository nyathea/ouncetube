#include "background.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <sstream>
#include <vector>

#include "../background/protocol.h"
#include "platform.h"
#include "platform_background.h"
#include "platform_media.h"
#include "settings.h"
#include "starboard/common/log.h"
#include "starboard/common/time.h"
#include "starboard/thread.h"
#include "update.h"

namespace {
constexpr size_t kTextLimit = 4000;
constexpr int64_t kNearMs = 2500;  // The two can join.
#define PLUGIN "/kaihen/plugins/" BACKGROUND_NAME
#define OVERLAY "/switch/.overlays/" BACKGROUND_NAME ".ovl"

std::mutex g_mutex;
bool g_applying, g_again, g_started;
pthread_t g_thread;
std::atomic<bool> g_leaving, g_has_sound;
std::string g_status = "off", g_error;

// What the background player had when the app started.
bool g_resume;
std::string g_resume_video;
int64_t g_resume_at;  // When it began.

std::map<BackgroundText, std::string> g_sent;
BackgroundApp g_app;
int64_t g_started_at;  // When the player was last seen to start.
int64_t g_now_at;      // When g_app was true.
bool g_left;

bool State(BackgroundState* state) { return PlatformPluginSend(kBackgroundState, nullptr, 0, state, sizeof(*state)); }

std::string ReadText(BackgroundText text, uint32_t size) {
  std::string value(std::min<size_t>(size, kTextLimit), 0);
  for (uint32_t at = 0; at < value.size(); at += 64) {
    const BackgroundRange range = {text, at};
    if (!PlatformPluginSend(kBackgroundRead, &range, sizeof(range), &value[at], std::min<size_t>(value.size() - at, 64))) return "";
  }
  return value;
}

bool WriteText(BackgroundText text, const std::string& value) {
  size_t at = 0;
  do {
    BackgroundPart part = {};
    part.text = static_cast<uint16_t>(text);
    part.offset = static_cast<uint16_t>(at);
    part.size = static_cast<uint16_t>(std::min(value.size() - at, sizeof(part.data)));
    memcpy(part.data, value.data() + at, part.size);
    if (!PlatformPluginSend(kBackgroundWrite, &part, sizeof(part), nullptr, 0)) return false;
    at += part.size;
  } while (at < value.size());
  return true;
}

bool Control(BackgroundAction action, uint32_t value = 0) {
  const BackgroundControl control = {action, value};
  BackgroundState state;
  return PlatformPluginSend(kBackgroundControl, &control, sizeof(control), &state, sizeof(state));
}

// With g_mutex.
bool SendApp(BackgroundState* state = nullptr) {
  BackgroundState unused;
  g_app.process = PlatformProcess();
  return PlatformPluginSend(kBackgroundApp, &g_app, sizeof(g_app), state ? state : &unused, sizeof(BackgroundState));
}

// Files that are the same stay, so that the SD card is not written at each start.
bool SameFiles(const std::string& a, const std::string& b) {
  struct stat first, second;
  if (stat(a.c_str(), &first) || stat(b.c_str(), &second) || first.st_size != second.st_size) return false;
  FILE* const one = fopen(a.c_str(), "rb");
  FILE* const two = fopen(b.c_str(), "rb");
  bool same = one && two;
  std::vector<char> x(256 << 10), y(256 << 10);
  while (same) {
    const size_t size = fread(x.data(), 1, x.size(), one);
    if (fread(y.data(), 1, y.size(), two) != size || memcmp(x.data(), y.data(), size)) same = false;
    if (size < x.size()) break;
  }
  if (one) fclose(one);
  if (two) fclose(two);
  return same;
}

// Another name first, so that nothing starts half a file.
bool Install(const std::string& from, const std::string& to, bool* changed) {
  if (SameFiles(from, to)) return true;
  for (size_t at = to.find('/', PlatformPluginCard().size() + 1); at != std::string::npos; at = to.find('/', at + 1)) mkdir(to.substr(0, at).c_str(), 0777);
  const std::string partial = to + ".new";
  FILE* const in = fopen(from.c_str(), "rb");
  FILE* const out = fopen(partial.c_str(), "wb");
  bool ok = in && out;
  std::vector<char> part(256 << 10);
  while (ok) {
    const size_t size = fread(part.data(), 1, part.size(), in);
    if (!size) break;
    ok = fwrite(part.data(), 1, size, out) == size;
  }
  ok = ok && !ferror(in);
  if (in) fclose(in);
  if (out && fclose(out)) ok = false;
  if (ok) {
    unlink(to.c_str());
    ok = !rename(partial.c_str(), to.c_str());
  }
  if (!ok) unlink(partial.c_str());
  SB_LOG(INFO) << "Background play: " << (ok ? "installed " : "cannot write ") << to << (ok ? "" : std::string(": ") + strerror(errno));
  *changed = true;
  return ok;
}

std::string TurnOn() {
  const std::string card = PlatformPluginCard(), files = std::string(PlatformRomFiles()) + "/background";
  const bool first = access((card + PLUGIN "/" BACKGROUND_NAME ".nso").c_str(), F_OK) != 0;
  bool player_changed = false, other_changed = false;
  if (!Install(files + "/google.pem", card + PLUGIN "/google.pem", &other_changed) ||
      !Install(files + "/ouncetube.nso", card + PLUGIN "/" BACKGROUND_NAME ".nso", &player_changed))
    return "Could not write to the SD card";
  if (first) {  // The app starts it, not the console. From then on this is up to the user.
    const std::string flags = card + PLUGIN "/flags";
    mkdir(flags.c_str(), 0777);
    if (FILE* const flag = fopen((flags + "/manual.flag").c_str(), "wb")) fclose(flag);
  }
  if (!Install(files + "/ouncetube.ovl", card + OVERLAY, &other_changed)) SB_LOG(WARNING) << "Background play: no overlay";
  BackgroundState state;
  const bool runs = State(&state);
  if (runs && !player_changed && state.version == kBackgroundVersion) return "";
  g_has_sound = false;
  const std::string error = PlatformPluginRun(runs ? PluginAction::kRestart : PluginAction::kStart, [] { return g_leaving.load(); });
  if (!error.empty()) return error;
  return State(&state) && state.version == kBackgroundVersion ? "" : "The background player does not answer";
}

void TurnOff() {
  const std::string card = PlatformPluginCard();
  const std::string player = card + PLUGIN "/" BACKGROUND_NAME ".nso";
  BackgroundState state;
  g_has_sound = false;
  if (State(&state)) PlatformPluginRun(PluginAction::kStop, [] { return g_leaving.load(); });
  if (access(player.c_str(), F_OK)) return;
  for (const char* file : {PLUGIN "/" BACKGROUND_NAME ".nso", PLUGIN "/" BACKGROUND_NAME ".nsp", PLUGIN "/google.pem", PLUGIN "/flags/manual.flag", OVERLAY})
    unlink((card + file).c_str());
  for (const char* folder : {PLUGIN "/flags", PLUGIN}) rmdir((card + folder).c_str());
  SB_LOG(INFO) << "Background play: removed";
}

void* Apply(void*) {
  PlatformThreadStarted(kSbThreadPriorityLow);
  std::unique_lock<std::mutex> lock(g_mutex);
  do {
    g_again = false;
    const bool on = CurrentSettings().background_play;
    lock.unlock();
    std::string error;
    if (on) {
      error = TurnOn();
    } else {
      TurnOff();
    }
    if (on) SB_LOG(INFO) << "Background play: " << (error.empty() ? "ready" : error);
    lock.lock();
    g_error = error;
    g_status = !on ? "off" : error.empty() ? "ready" : "error";
    g_sent.clear();
    if (g_status == "ready") {
      g_has_sound = true;
      g_started_at = starboard::CurrentMonotonicTime();
      SendApp();  // It ends when it knows of no app.
    }
  } while (g_again && !g_leaving);
  g_applying = false;
  return nullptr;
}

std::map<std::string, std::string> Values(const std::string& message, std::string* command) {
  std::map<std::string, std::string> values;
  std::stringstream lines(message);
  std::getline(lines, *command);
  for (std::string line; std::getline(lines, line);) {
    const size_t equals = line.find('=');
    if (equals != std::string::npos) values[line.substr(0, equals)] = line.substr(equals + 1);
  }
  return values;
}

uint32_t Number(const std::string& text) { return static_cast<uint32_t>(strtoul(text.c_str(), nullptr, 10)); }

// Not within a letter.
std::string Cut(std::string text, size_t size) {
  if (text.size() <= size) return text;
  while (size && (text[size] & 0xC0) == 0x80) --size;
  return text.substr(0, size);
}

// With g_mutex. False: the player is not there.
bool Now(std::map<std::string, std::string>& values) {
  BackgroundState state;
  if (g_resume) {  // The user has opened another video.
    g_resume = false;
    Control(kActionStop);
  }
  std::string list = values["list"];
  if (list.size() > kTextLimit) list.erase(list.rfind(',', kTextLimit));
  const std::map<BackgroundText, std::string> texts = {{kTextVideo, values["video"]}, {kTextTitle, Cut(values["title"], 600)}, {kTextAuthor, Cut(values["author"], 300)},
                                                       {kTextList, list}, {kTextPlaylist, values["playlist"]}, {kTextLanguage, values["language"]}};
  g_app.position_ms = Number(values["position"]);
  g_app.duration_ms = Number(values["duration"]);
  g_app.list_index = Number(values["index"]);
  g_app.whole_list = values["whole_list"] == "1";
  g_app.playing = values["playing"] == "1";
  g_app.watching = 1;
  g_now_at = starboard::CurrentMonotonicTime();
  // Twice if the player is a new one, that knows nothing.
  for (int attempt = 0; attempt < 2; ++attempt) {
    g_app.changed = 0;
    for (const auto& [text, value] : texts) {
      const auto sent = g_sent.find(text);
      if (sent != g_sent.end() && sent->second == value) continue;
      if (!WriteText(text, value)) {
        g_sent.clear();
        return false;
      }
      g_sent[text] = value;
      g_app.changed = 1;
    }
    const bool works = SendApp(&state);
    if (works && (state.mode == kModeApp || state.mode >= kModeLoading)) return true;  // Else it has the video, see "action".
    g_sent.clear();
    if (!works) return false;
  }
  return true;
}

// Between the page's messages.
void SendAgain() {
  if (!g_app.watching) return;
  const int64_t now = starboard::CurrentMonotonicTime();
  if (g_app.playing) g_app.position_ms += static_cast<uint32_t>(std::min<int64_t>(now - g_now_at, 1'000'000) / 1000);
  if (g_app.duration_ms) g_app.position_ms = std::min(g_app.position_ms, g_app.duration_ms);
  g_now_at = now;
  g_app.changed = 0;
  SendApp();
}

bool SendLeft() {
  g_app.left = 1;
  SendAgain();
  g_app.left = 0;
  return g_app.watching;
}

void None() {
  if (g_resume) {
    g_resume = false;
    Control(kActionStop);
  }
  if (!g_app.watching) return;
  g_app.watching = g_app.playing = g_app.changed = 0;
  SendApp();
  g_sent.clear();
}
}  // namespace

void BackgroundStart() {
  g_leaving = g_left = false;
  const Settings settings = CurrentSettings();
  BackgroundState state;
  g_has_sound = settings.background_play && State(&state) && state.version == kBackgroundVersion;
  if (g_has_sound && state.mode >= kModeLoading) {
    if (settings.background_resume == BackgroundResume::kOff) {
      Control(kActionStop);
    } else {
      g_resume_video = ReadText(kTextVideo, state.sizes[kTextVideo]);
      g_resume_at = starboard::CurrentMonotonicTime();
      g_resume = g_resume_video.size() == 11 && g_resume_video.find_first_of("&#=/ ") == std::string::npos;
      if (g_resume) Control(kActionHold);
      SB_LOG(INFO) << "Background play: " << (g_resume ? "takes over at " : "no video at ") << state.position_ms / 1000 << " s";
    }
  }
  // An update of the player would end what it plays, so that waits.
  if (!g_resume) BackgroundApply();
}

std::string BackgroundUrl() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_resume) return "";
  return "https://www.youtube.com/tv#/watch?v=" + g_resume_video;  // OunceTube Injector says where it starts.
}

void BackgroundApply() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_again = true;
  g_status = "starting";
  if (g_applying) return;
  if (g_started) pthread_join(g_thread, nullptr);  // It has ended.
  g_started = g_applying = !pthread_create(&g_thread, nullptr, Apply, nullptr);
}

void BackgroundWait() {
  if (g_started) pthread_join(g_thread, nullptr);
  g_started = false;
}

void BackgroundLeave(bool play) {
  g_leaving = true;
  BackgroundWait();
  if (!CurrentSettings().background_play) return;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_resume || g_left) return;  // It goes on as it did.
  g_left = true;
  if (!play) return None();
  SB_LOG(INFO) << "Background play: " << (SendLeft() ? "goes on" : "nothing to play");
}

bool BackgroundHasSound() { return g_has_sound; }
bool BackgroundSound(const int16_t* samples, BackgroundSoundKind kind, BackgroundSoundState* state) { return PlatformPluginSound(samples, kind, state); }
void BackgroundSoundFailed() { g_has_sound = false; }

std::string BackgroundMessage(const std::string& message) {
  std::string command;
  std::map<std::string, std::string> values = Values(message, &command);
  const Settings settings = CurrentSettings();
  std::unique_lock<std::mutex> lock(g_mutex);
  if (g_leaving || g_left) return "";
  if (command == "status") return "status=" + g_status + "\nmessage=" + g_error + "\n";
  if (command == "start") {
    std::string answer = std::string("enabled=") + (settings.background_play ? "1" : "0") + "\n";
    if (g_resume) answer += "resume=" + g_resume_video + "\nmini=" + (settings.background_resume == BackgroundResume::kMini ? "1" : "0") + "\n";
    return answer;
  }
  if (command == "where") {
    BackgroundState state = {};
    if (!g_resume) return "";
    if (!State(&state) || state.mode == kModeFailed) return "";
    return "video=" + ReadText(kTextVideo, state.sizes[kTextVideo]) + (state.live ? "" : "\nposition=" + std::to_string(state.position_ms)) +
           "\nplaying=" + (state.mode == kModePlaying || state.mode == kModeLoading ? "1" : "0") + "\n";
  }
  if (command == "take") {
    if (!g_resume) return "";
    // It may have gone on to another video since the app started.
    BackgroundState state = {};
    if (State(&state)) g_resume_video = ReadText(kTextVideo, state.sizes[kTextVideo]);
    std::string answer;
    const bool stayed = values["stayed"] == "1";  // Where it was. The page's clock has run past that.
    const uint32_t at = stayed ? state.went_on_ms : Number(values["at"]);
    const bool joins = values["video"] == g_resume_video && state.mode == kModePlaying && !state.live && std::abs(static_cast<int64_t>(at) - state.position_ms) < kNearMs;
    SB_LOG(INFO) << "Background play: " << (joins ? "joined at " : "taken at ") << state.position_ms << " ms, the app is at " << at << " ms after " << (starboard::CurrentMonotonicTime() - g_resume_at) / 1000 << " ms";
    if (joins) state.position_ms = at;
    if (joins ? Control(kActionJoin, stayed ? kJoinWhereItWas : at) : Control(kActionStop)) answer = "video=" + g_resume_video + "\n" + (state.live ? "" : "position=" + std::to_string(state.position_ms) + "\n") + "playing=" + (state.mode == kModePaused ? "0" : "1") + "\nrepeat=" + std::to_string(state.repeat) + "\njoined=" + (joins ? "1" : "0") + "\n";
    g_resume = false;
    lock.unlock();
    BackgroundApply();
    return answer;
  }
  if (command == "stop") {
    if (g_resume) None();
    return "";
  }
  if (!settings.background_play || g_applying) return "";
  if (command == "now") {
    const bool waited = g_resume;
    // It may have crashed, or somebody stopped it.
    const bool gone = !Now(values) && g_status == "ready" && starboard::CurrentMonotonicTime() - g_started_at > 60'000'000;
    lock.unlock();
    if (waited || gone) BackgroundApply();
  } else if (command == "none") {
    None();
  } else if (command == "action") {
    BackgroundControl control = {};
    if (!g_app.watching || !PlatformPluginSend(kBackgroundAction, nullptr, 0, &control, sizeof(control)) || !control.action) return "";
    if (control.action == kActionMoved) {
      BackgroundState state;
      if (!State(&state) || state.mode < kModeLoading) return "";
      g_resume = true;
      g_resume_at = starboard::CurrentMonotonicTime();
      g_resume_video = ReadText(kTextVideo, state.sizes[kTextVideo]);
      Control(kActionHold);
      SB_LOG(INFO) << "Background play: back at " << state.went_on_ms << " ms, the background player is at " << state.position_ms << " ms";
      return "moved=1\nat=" + std::to_string(state.went_on_ms) + "\n";
    }
    return "action=" + std::to_string(control.action) + "\nvalue=" + std::to_string(control.value) + "\n";
  } else if (command == "leave" && !g_resume && !UpdateRestart()) {
    g_left = true;
    if (SendLeft()) AudioSilent();
    SB_LOG(INFO) << "Background play: " << (g_app.watching ? "goes on" : "nothing to play");
  }
  return "";
}
