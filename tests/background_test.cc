// Background play: the app's part and the player, as they talk to each other,
// with a YouTube that is made up here. The sound plays 20 times as fast.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

#include "../src/background/hls.h"
#include "../src/background/platform.h"
#include "../src/background/player.h"
#include "audio_output.h"
#include "background.h"
#include "platform_background.h"
#include "platform_media.h"
#include "settings.h"
#include "starboard/common/time.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); fflush(stdout); _exit(1); } } while (0)

namespace {
using Clock = std::chrono::steady_clock;
constexpr int kSpeed = 20;
constexpr char kFirst[] = "aaaaaaaaaaa", kSecond[] = "bbbbbbbbbbb", kThird[] = "ccccccccccc", kPrivate[] = "ppppppppppp", kFilm[] = "fffffffffff", kLive[] = "lllllllllll";
constexpr char kRoot[] = "/tmp/background_test";

Player* g_player;
std::atomic<bool> g_plugin{false}, g_app_runs{true}, g_offline{false};
std::atomic<int> g_opens{0}, g_closes{0}, g_flushes{0};
std::atomic<int> g_apps{0}, g_starts{0}, g_stops{0}, g_restarts{0}, g_parts{0};

// The sound output: what was heard, as {period of the app or 0 for the player's silence, frames}.
std::mutex g_sound_mutex;
std::deque<Clock::time_point> g_ends;
std::vector<std::pair<int, int>> g_heard;
std::vector<std::pair<int, int>> Heard() {
  std::lock_guard<std::mutex> lock(g_sound_mutex);
  return g_heard;
}

// Silence, as AAC-LC with two channels at 48000 Hz.
std::string Frame() {
  const unsigned char bytes[] = {0xFF, 0xF1, 0x4C, 0x80, 0x02, 0x1F, 0xFC, 0x21, 0x00, 0x49, 0x90, 0x02, 0x19, 0x00, 0x23, 0x80};
  return std::string(reinterpret_cast<const char*>(bytes), sizeof(bytes));
}

// Each video has 20 parts of 64 frames: 27.3 s.
std::string Parts(const std::string& id) {
  std::string list = "#EXTM3U\n#EXT-X-VERSION:3\n";
  if (id == kFilm) list += "#EXT-X-KEY:METHOD=SAMPLE-AES,URI=\"skd://x\"\n";
  for (int i = 0; i < 20; ++i) list += "#EXTINF:1.365333,\nhttps://parts.test/" + id + "/sq/" + std::to_string(i) + "/end\n";
  return list + (id == kLive ? "" : "#EXT-X-ENDLIST\n");
}

std::string Answer(const background::Request& request) {
  const auto has = [&](const std::string& text) { return (request.url + request.body).find(text) != std::string::npos; };
  std::string id;
  for (const char* video : {kFirst, kSecond, kThird, kPrivate, kFilm, kLive})
    if (has(video)) id = video;
  if (has("/visitor_id")) return "{\"responseContext\":{\"visitorData\":\"visitor\"}}";
  if (has("/player?")) {
    if (id == kPrivate) return "{\"playabilityStatus\":{\"status\":\"LOGIN_REQUIRED\",\"reason\":\"Private video\"}}";
    return "{\"playabilityStatus\":{\"status\":\"OK\"},\"videoDetails\":{\"title\":\"Title " + id + "\",\"author\":\"Author\",\"lengthSeconds\":\"27\"" +
           (id == kLive ? ",\"isLive\":true" : "") + "},\"streamingData\":{\"hlsManifestUrl\":\"https://list.test/" + id + "\"}}";
  }
  if (has("/next?") && has("playlistId"))
    return std::string("{\"contents\":{\"twoColumnWatchNextResults\":{\"playlist\":{\"playlist\":{\"contents\":[") +
           (has("PLprivate") ? "" : "{\"playlistPanelVideoRenderer\":{\"videoId\":\"ccccccccccc\"}},{\"playlistPanelVideoRenderer\":{\"videoId\":\"aaaaaaaaaaa\"}}") + "]}}}}}";
  if (has("/next?"))
    return std::string("{\"contents\":{\"twoColumnWatchNextResults\":{\"autoplay\":{\"autoplay\":{\"sets\":[{\"autoplayVideo\":{\"watchEndpoint\":{\"videoId\":\"") +
           (id == kThird ? kFirst : kThird) + "\"}}}]}}}}}";
  if (has("list.test"))
    return "#EXTM3U\n#EXT-X-MEDIA:URI=\"https://parts.test/list/" + id + "\",TYPE=AUDIO,GROUP-ID=\"234\",NAME=\"Default\",DEFAULT=YES\n";
  if (has("parts.test/list/")) return Parts(id);
  if (has("parts.test/")) {
    ++g_parts;
    std::string part;
    for (int i = 0; i < 64; ++i) part += Frame();
    return part;
  }
  return "";
}

BackgroundState State() {
  BackgroundState state = {};
  size_t size;
  CHECK(g_player->Command(kBackgroundState, nullptr, 0, &state, &size));
  return state;
}
void Control(uint32_t action, uint32_t value = 0) {
  const BackgroundControl control = {action, value};
  char out[64];
  size_t size;
  CHECK(g_player->Command(kBackgroundControl, &control, sizeof(control), out, &size));
}
std::string Text(BackgroundText text) {
  std::string value;
  for (;;) {
    const BackgroundRange range = {text, static_cast<uint32_t>(value.size())};
    char out[64];
    size_t size;
    CHECK(g_player->Command(kBackgroundRead, &range, sizeof(range), out, &size));
    if (!size) return value;
    value.append(out, size);
  }
}
template <typename Condition>
bool Soon(Condition condition, int ms = 4000) {
  for (const auto end = Clock::now() + std::chrono::milliseconds(ms); Clock::now() < end; usleep(2000))
    if (condition()) return true;
  printf("mode %d at %u of %u ms, video %s, error %s\n", State().mode, State().position_ms, State().duration_ms, Text(kTextVideo).c_str(), Text(kTextError).c_str());
  return false;
}
bool Plays(const char* video, int ms = 4000) {
  return Soon([&] { return State().mode == kModePlaying && Text(kTextVideo) == video && Text(kTextTitle) == std::string("Title ") + video; }, ms);
}
bool Has(const std::string& answer, const std::string& line) { return ("\n" + answer).find("\n" + line + "\n") != std::string::npos; }
void Now(const std::string& video, const std::string& more, int position = 5000) {
  BackgroundMessage("now\nvideo=" + video + "\ntitle=From the app\nauthor=App\nposition=" + std::to_string(position) + "\nduration=27000\nplaying=1\nlanguage=en,US\n" + more);
}
void Close() {
  BackgroundLeave(true);
  g_app_runs = false;
}
// The app's sound, as src/sb/audio_sink.cc has it. Each period has its number as samples, from 1.
class AppSound {
 public:
  explicit AppSound(int first = 1) : first_(first), thread_([this] { Run(); }) {}
  ~AppSound() {
    stop_ = true;
    frozen_ = false;
    thread_.join();
  }
  void Freeze(bool frozen) { frozen_ = frozen; }
  int Played() const { return played_; }

 private:
  void Run() {
    int next = 0;
    CHECK(AudioOutputOpen());
    while (!stop_) {
      while (next - played_ < AudioOutputPeriods()) {
        while (frozen_) usleep(1000);
        int16_t samples[kAudioPeriod * 2];
        std::fill(std::begin(samples), std::end(samples), static_cast<int16_t>(first_ + next));
        if (!AudioOutputPlay(samples, true)) break;
        ++next;
      }
      while (frozen_) usleep(1000);
      played_ += AudioOutputWait();
    }
    AudioOutputRest();
    AudioOutputClose();
  }
  const int first_;
  std::atomic<int> played_{0};
  std::atomic<bool> stop_{false}, frozen_{false};
  std::thread thread_;
};

// The app starts again.
void OpenApp() {
  g_app_runs = true;
  SettingsLoad();
  BackgroundStart();
}
// And the user does not want what the player has.
void Reopen() {
  OpenApp();
  BackgroundMessage("stop\n");
  CHECK(State().mode == kModeIdle);
}
bool Exists(const char* file) { return !access((std::string(kRoot) + "/card" + file).c_str(), F_OK); }
}  // namespace

std::string PlatformPluginCard() { return std::string(kRoot) + "/card"; }
uint64_t PlatformProcess() { return 7; }
std::string PlatformPluginRun(PluginAction action, const std::function<bool()>&) {
  ++(action == PluginAction::kStart ? g_starts : action == PluginAction::kStop ? g_stops : g_restarts);
  g_plugin = action != PluginAction::kStop;
  return "";
}
bool PlatformPluginSend(uint32_t command, const void* input, size_t input_size, void* output, size_t output_size) {
  if (!g_plugin) return false;
  char out[64] = {};
  size_t size = 0;
  CHECK(g_player->Command(command, input, input_size, out, &size) && size >= output_size);
  if (command == kBackgroundApp) ++g_apps;
  if (output_size) memcpy(output, out, output_size);
  return true;
}

bool PlatformPluginSound(const int16_t* samples, BackgroundSoundKind kind, BackgroundSoundState* state) {
  if (g_plugin) *state = g_player->Sound(samples, kind);
  return g_plugin;
}

namespace background {
int Fetch(const Request& request, const std::function<void(const char*, size_t)>& receive, const std::function<bool()>& cancelled) {
  usleep(3000);
  if (g_offline || cancelled()) return 0;
  const std::string answer = Answer(request);
  if (answer.empty()) return 404;
  receive(answer.data(), answer.size());
  return 200;
}
bool SoundOpen() {
  ++g_opens;
  return true;
}
void SoundClose() {
  std::lock_guard<std::mutex> lock(g_sound_mutex);
  ++g_closes;
  g_ends.clear();
}
void SoundMute() {}
void SoundFlush() { ++g_flushes; }  // As on the console, where it does not do much.
bool SoundQueue(const int16_t* samples, int frames) {
  std::lock_guard<std::mutex> lock(g_sound_mutex);
  CHECK(g_opens == g_closes + 1 && frames > 0 && frames <= kPeriod && g_ends.size() < kMostPeriods);
  g_ends.push_back((g_ends.empty() ? Clock::now() : std::max(g_ends.back(), Clock::now())) + std::chrono::microseconds(frames * 1000000LL / kRate / kSpeed));
  if (!g_heard.empty() && !samples[0] && !g_heard.back().first) {
    g_heard.back().second += frames;
  } else {
    g_heard.emplace_back(samples[0], frames);
  }
  return true;
}
int SoundFinished() {
  std::lock_guard<std::mutex> lock(g_sound_mutex);
  int count = 0;
  for (const auto now = Clock::now(); !g_ends.empty() && g_ends.front() <= now; ++count) g_ends.pop_front();
  return count;
}
void SoundThreadStarted() {}
uint64_t Application() { return g_app_runs ? 5 : 0; }
void Log(const char* format, ...) {
  va_list arguments;
  va_start(arguments, format);
  static const auto begin = Clock::now();
  printf("  player %.3f: ", std::chrono::duration<double>(Clock::now() - begin).count());
  vprintf(format, arguments);
  puts("");
  va_end(arguments);
}
}  // namespace background

int main() {
  setvbuf(stdout, nullptr, _IOLBF, 0);
  {  // The lists.
    HlsSound sound;
    CHECK(!HlsChooseSound("#EXTM3U\n#EXT-X-MEDIA:URI=\"http://x\",TYPE=AUDIO,GROUP-ID=\"234\"\n", &sound));
    CHECK(HlsChooseSound("#EXT-X-MEDIA:URI=\"https://dub\",TYPE=AUDIO,GROUP-ID=\"234\",DEFAULT=NO\n"
                         "#EXT-X-MEDIA:URI=\"https://first\",TYPE=AUDIO,GROUP-ID=\"234\",DEFAULT=NO,YT-EXT-XTAGS=\"CgxvcmlnaW5hbA\",YT-EXT-ABSOLUTE-LOUDNESS=\"-8\"\n"
                         "#EXT-X-MEDIA:URI=\"https://low\",TYPE=AUDIO,GROUP-ID=\"233\",DEFAULT=NO,YT-EXT-XTAGS=\"CgxvcmlnaW5hbA\"\n", &sound) == true);
    CHECK(sound.volume <= 1 && sound.volume > 0.3f);
    HlsParts parts;
    const std::string list = Parts(kFirst);
    for (size_t at = 0; at < list.size(); at += 7) parts.Add(&list[at], std::min<size_t>(7, list.size() - at));
    CHECK(parts.Works() && !parts.Live() && !parts.Locked() && parts.size() == 20 && parts.Url(12) == std::string("https://parts.test/") + kFirst + "/sq/12/end");
    CHECK(parts.Find(0) == 0 && parts.Find(1364) == 0 && parts.Find(1366) == 1 && parts.Find(1 << 30) == 19 && parts.DurationMs() == 27306);
    HlsParts live;
    live.Add(Parts(kLive).data(), Parts(kLive).size());
    CHECK(live.Live() && live.AddNext() && live.Url(20) == std::string("https://parts.test/") + kLive + "/sq/20/end");
  }

  setenv("TEST_ROOT", kRoot, 1);
  CHECK(!system("rm -rf /tmp/background_test && mkdir -p /tmp/background_test/card /tmp/background_test/rom/background && cd /tmp/background_test/rom/background && "
                "echo player > ouncetube.nso && echo overlay > ouncetube.ovl && echo certificates > google.pem"));
  g_player = new Player;
  g_player->SetDelays(50, 1000000);  // It prepares only what the test asks for.
  std::thread network([] { g_player->RunNetwork(); }), sound([] { g_player->RunSound(); });
  std::thread([] { for (;; usleep(5000)) g_player->Tick(); }).detach();

  // Off: nothing is there, and nothing is sent.
  OpenApp();
  BackgroundWait();
  CHECK(BackgroundUrl().empty() && Has(BackgroundMessage("start\n"), "enabled=0") && !Exists("/kaihen") && !g_starts);
  Now(kFirst, "");
  CHECK(State().mode == kModeIdle);

  // On: the files, and the start. The sound of the app moves there while it plays.
  AppSound* const plays = new AppSound;
  CHECK(Soon([&] { return plays->Played() > 5; }) && !g_opens);
  CHECK(Has(SettingsMessage("background_play=on"), "saved=1"));
  CHECK(Soon([] { return g_opens == 1 && Heard().size() > 50; }));
  delete plays;
  BackgroundWait();
  CHECK(Has(BackgroundMessage("status\n"), "status=ready") && g_starts == 1 && g_apps == 1 && Exists("/kaihen/plugins/ouncetube/ouncetube.nso") &&
        Exists("/kaihen/plugins/ouncetube/google.pem") && Exists("/kaihen/plugins/ouncetube/flags/manual.flag") && Exists("/switch/.overlays/ouncetube.ovl"));
  Now(kFirst, std::string("whole_list=1\nindex=0\nlist=") + kFirst + "," + kSecond + "\n");
  CHECK(State().mode == kModeApp && State().position_ms >= 5000 && State().position_ms < 5500 && State().has_list && Text(kTextTitle) == "From the app" && !g_parts);
  // It has the app's sound.
  {
    const size_t before = Heard().size();
    AppSound app;
    CHECK(Soon([&] { return app.Played() > 100; }) && g_opens == 1);
    auto heard = Heard();
    heard.erase(heard.begin(), heard.begin() + before);
    for (size_t i = 0; i < heard.size(); ++i) CHECK(heard[i] == std::make_pair(static_cast<int>(i) + 1, kAudioPeriod));
  }
  Now(kFirst, std::string("whole_list=1\nindex=0\nlist=") + kFirst + "," + kSecond + "\n", 9000);
  CHECK(State().position_ms >= 9000 && State().position_ms < 9500);

  // Closed: it goes on there, then with the next one, and with the first again.
  Close();
  CHECK(Plays(kFirst) && State().position_ms >= 9000 && State().position_ms < 16000 && State().duration_ms == 27306);
  CHECK(Plays(kSecond));
  Control(kActionRepeat, kRepeatAll);
  Control(kActionSeek, 25000);
  CHECK(Plays(kFirst) && State().repeat == kRepeatAll);
  Control(kActionRepeat, kRepeatOne);
  Control(kActionSeek, 26000);
  CHECK(Soon([] { return State().mode == kModePlaying && State().position_ms < 5000; }) && Text(kTextVideo) == kFirst);
  Control(kActionToggle);
  const uint32_t paused = State().position_ms;
  usleep(100000);
  CHECK(State().mode == kModePaused && State().position_ms == paused);
  Control(kActionToggle);
  CHECK(Soon([&] { return State().position_ms > paused + 500; }));

  // The app opens again and takes it.
  Control(kActionSeek, 24000);
  CHECK(Soon([] { return State().mode == kModePlaying && State().position_ms >= 24000; }));
  OpenApp();
  CHECK(BackgroundUrl() == std::string("https://www.youtube.com/tv#/watch?v=") + kFirst);
  CHECK(Has(BackgroundMessage("where\n"), std::string("video=") + kFirst) && Has(BackgroundMessage("where\n"), "playing=1"));
  std::string answer = BackgroundMessage("start\n");
  CHECK(Has(answer, "enabled=1") && Has(answer, std::string("resume=") + kFirst) && Has(answer, "mini=0"));
  usleep(400000);  // Longer than the rest. It does not go on to another one, nor back.
  answer = BackgroundMessage("take\n");
  CHECK(Has(answer, std::string("video=") + kFirst) && answer.find("\nposition=27") != std::string::npos && Has(answer, "playing=1") && State().mode == kModeIdle);
  CHECK(BackgroundMessage("take\n").empty() && BackgroundUrl().empty());
  BackgroundWait();
  CHECK(g_starts == 1 && !g_restarts);  // The files were the same.

  // While the app plays, the sound from there on is fetched.
  g_player->SetDelays(100000, 0);  // It need not wait for the sound output, as that is open.
  Now(kSecond, "", 1000);
  const int parts = g_parts;
  CHECK(Soon([&] { return g_parts == parts + 3; }) && State().mode == kModeApp);
  Now(kSecond, "", 9000);  // Another part of it.
  CHECK(Soon([&] { return g_parts == parts + 6; }));
  Now(kSecond, "", 9100);
  usleep(50000);
  CHECK(g_parts == parts + 6 && State().mode == kModeApp);
  g_offline = true;  // Nor for the network.
  {
    AppSound app;
    CHECK(Soon([&] { return app.Played() > 100; }));
    // The console suspends the app, as somebody pressed HOME. For a moment: what is over is left out.
    for (const int ms : {150, 400}) {
      Now(kSecond, "", 9000);
      app.Freeze(true);
      const size_t before = Heard().size();
      CHECK(Soon([] { return State().mode == kModePlaying; }, 150));
      usleep(ms * 1000 - 100000);
      const int64_t back = starboard::CurrentMonotonicTime();
      CHECK(AudioOutputAway(back) == OutputAway::kUnknown);
      app.Freeze(false);
      CHECK(Soon([] { return State().mode == kModeApp; }, 1000));
      CHECK(Soon([&] { return AudioOutputAway(back) == OutputAway::kNo; }, 100));
      CHECK(Soon([&] { return Heard().size() > before + 20; }));
      const auto heard = Heard();
      size_t at = heard.size();
      while (heard[--at].first) {}
      const auto last = heard[at - 1], first = heard[at + 1];
      printf("The app had %d, then %d frames, then %d from %d on\n", last.first, heard[at].second, first.second, first.first);
      CHECK(abs(heard[at].second + first.second - (first.first - last.first) * kAudioPeriod) < 96);
      CHECK(BackgroundMessage("action\n").empty() && heard[at].second > kAudioPeriod);
      g_offline = false;
      CHECK(Soon([] { return State().mode == kModeApp; }));
      usleep(100000);
    }
    // For longer: the app has to take it.
    Now(kSecond, "", 3000);
    app.Freeze(true);
    CHECK(Soon([] { return State().mode == kModePlaying; }, 150) && State().position_ms >= 3000);
    usleep(600000);
    CHECK(Text(kTextVideo) == kSecond && State().position_ms > 8000);
    const int64_t back = starboard::CurrentMonotonicTime();
    app.Freeze(false);
    CHECK(Soon([&] { return AudioOutputAway(back) == OutputAway::kYes; }, 100));
    const int played = app.Played();
    CHECK(State().went_on_ms >= 3000 && State().went_on_ms < 4500);
    CHECK(BackgroundMessage("action\n") == "moved=1\nat=" + std::to_string(State().went_on_ms) + "\n");
    CHECK(State().mode == kModePlaying && Has(BackgroundMessage("where\n"), std::string("video=") + kSecond));
    const uint32_t at = State().position_ms + 1400;
    answer = BackgroundMessage(std::string("take\nvideo=") + kSecond + "\nat=" + std::to_string(at) + "\n");
    CHECK(Has(answer, "position=" + std::to_string(at)) && Has(answer, "playing=1") && Has(answer, "joined=1"));
    CHECK(AudioOutputAway(back) == OutputAway::kYes);
    CHECK(Soon([] { return State().mode == kModeApp; }) && State().position_ms >= at && State().position_ms < at + 700 && Text(kTextVideo) == kSecond);
    CHECK(Soon([&] { return app.Played() > played + 100; }) && BackgroundMessage("action\n").empty());
    // It can also be behind, and then leaves out what has been heard.
    Now(kSecond, "", 3000);
    app.Freeze(true);
    CHECK(Soon([] { return State().mode == kModePlaying; }, 150));
    usleep(600000);
    app.Freeze(false);
    CHECK(BackgroundMessage("action\n").rfind("moved=1\nat=", 0) == 0);
    {
      const int before = app.Played();
      const uint32_t behind = State().position_ms - 700;
      answer = BackgroundMessage(std::string("take\nvideo=") + kSecond + "\nat=" + std::to_string(behind) + "\n");
      CHECK(Has(answer, "position=" + std::to_string(behind)) && Has(answer, "playing=1"));
      CHECK(Soon([] { return State().mode == kModeApp; }) && State().position_ms >= behind + 700 && Text(kTextVideo) == kSecond);
      CHECK(Soon([&] { return app.Played() > before + 700 * kAudioRate / 1000 / kAudioPeriod + 100; }));
    }
    // Paused, and the overlay plays it while the app is suspended.
    BackgroundMessage(std::string("now\nvideo=") + kSecond + "\nposition=4000\nduration=27000\nplaying=0\n");
    app.Freeze(true);
    usleep(2100000);
    CHECK(State().mode == kModeApp && State().paused);
    Control(kActionToggle);
    CHECK(Soon([] { return State().mode == kModePlaying; }) && State().position_ms >= 4000);
    Control(kActionPause);
    usleep(600000);
    app.Freeze(false);
    CHECK(BackgroundMessage("action\n").rfind("moved=1\nat=", 0) == 0 && Has(BackgroundMessage("where\n"), "playing=0"));
    CHECK(Soon([] { return AudioOutputAway(starboard::CurrentMonotonicTime() - 50000) == OutputAway::kNo; }));
    CHECK(Has(BackgroundMessage(std::string("take\nvideo=") + kSecond + "\nat=4000\n"), "playing=0") && State().mode == kModeIdle);
    // What only the app can play goes on there.
    BackgroundWait();
    Now(kPrivate, "", 4000);
    const int private_from = app.Played();
    CHECK(Soon([&] { return app.Played() > private_from + 200; }));
    app.Freeze(true);
    CHECK(Soon([] { return State().mode == kModeFailed; }));
    usleep(600000);
    app.Freeze(false);
    CHECK(BackgroundMessage("action\n").rfind("moved=1\nat=", 0) == 0 && BackgroundMessage("where\n").empty());
    CHECK(Has(BackgroundMessage(std::string("take\nvideo=") + kPrivate + "\nat=4000\n"), "playing=1"));
    // The sound output stays while the app is there.
    CHECK(g_opens == 1 && !g_closes);
  }
  // The console sleeps. Nothing may be played until it has its volume again.
  g_player->SetWakeDelays(300, 1000);
  const auto sleeps = [] {
    const auto begin = Clock::now();
    g_player->Sleep();
    CHECK(Clock::now() - begin < std::chrono::milliseconds(100) && g_closes == g_opens);
  };
  {
    AppSound app(1000);
    for (const bool goes_on : {false, true}) {  // Whether the app stands still before that.
      Now(kSecond, "", 3000);
      const int played = app.Played();
      CHECK(Soon([&] { return app.Played() > played + 60; }));
      if (goes_on) {
        app.Freeze(true);
        CHECK(Soon([] { return State().mode == kModePlaying; }, 150));
      }
      sleeps();
      app.Freeze(true);
      const size_t heard = Heard().size();
      usleep(150000);
      sleeps();  // It has more than one kind of sleep.
      g_player->Wake(true);
      usleep(700000);
      CHECK(g_closes == g_opens && Heard().size() == heard && State().mode == kModeApp && State().position_ms >= 3000);
      app.Freeze(false);
      CHECK(BackgroundMessage("action\n").empty());
      CHECK(Soon([&] { return Heard().size() > heard + 100; }) && State().mode == kModeApp);
      const auto now = Heard();  // Slowly louder.
      CHECK(now[heard].first < 30 && now[heard + 10].first > now[heard].first && now[heard + 10].first < 600 && now.back().first >= 1000);
    }
    // It is not in front any more.
    Now(kSecond, "", 3000);
    app.Freeze(true);
    usleep(50000);
    sleeps();
    g_player->Wake(true);
    usleep(700000);
    CHECK(State().mode == kModeApp && g_closes == g_opens);
    CHECK(Soon([] { return State().mode == kModePlaying; }, 600) && State().position_ms >= 3000);
    app.Freeze(false);
    CHECK(Soon([] { return State().mode == kModeApp; }, 1500));
  }
  // The app closes.
  Now(kSecond, "", 9000);
  CHECK(Soon([&] { return Text(kTextTitle) == std::string("Title ") + kSecond; }));
  usleep(50000);
  g_offline = true;
  Close();
  CHECK(Soon([] { return State().mode == kModePlaying; }, 300) && State().position_ms >= 9000 && State().position_ms < 14000 && g_opens == g_closes + 1);
  g_offline = false;
  g_player->SetDelays(50, 1000000);
  for (const char* video : {kSecond, kLive}) {
    if (video == kLive) {
      Reopen();
      Now(kLive, "");
      BackgroundWait();
      Close();
    } else {
      Control(kActionSeek, 5000);
    }
    CHECK(Plays(video));
    sleeps();
    g_offline = true;
    const uint32_t at = State().position_ms;
    const size_t heard = Heard().size();
    usleep(200000);
    CHECK(State().position_ms == at && Heard().size() == heard);
    g_player->Wake(true);
    usleep(200000);
    CHECK(g_closes == g_opens && Heard().size() == heard && State().mode == kModeLoading);
    g_offline = false;
    CHECK(Plays(video) && (video == kLive || (State().position_ms >= at && State().position_ms < at + 6000)));
  }
  // Only the power menu, while it plays something live and something else. It goes on at once.
  for (const char* video : {kLive, kSecond}) {
    if (video == kSecond) {
      Reopen();
      Now(kSecond, "", 5000);
      BackgroundWait();
      Close();
    }
    CHECK(Plays(video));
    sleeps();
    const uint32_t at = State().position_ms;
    usleep(100000);
    g_player->Wake(false);
    CHECK(Soon([] { return State().mode == kModePlaying; }, 150) && State().position_ms >= at && State().position_ms < at + 4000);
  }
  OpenApp();
  BackgroundMessage("take\n");
  CHECK(State().mode == kModeIdle && g_opens == g_closes + 1);
  BackgroundWait();

  // What the overlay wants, the app does. Only once, and not much later.
  Now(kFirst, "");
  CHECK(BackgroundMessage("action\n").empty());
  Control(kActionToggle);
  CHECK(State().mode == kModeApp && State().paused && BackgroundMessage("action\n") == "action=3\nvalue=0\n" && BackgroundMessage("action\n").empty());
  Control(kActionToggle);
  CHECK(!State().paused && BackgroundMessage("action\n") == "action=2\nvalue=0\n");
  Control(kActionSeek, 20000);
  CHECK(State().position_ms >= 20000 && BackgroundMessage("action\n") == "action=6\nvalue=20000\n");
  Control(kActionRepeat, kRepeatOne);
  CHECK(State().repeat == kRepeatOne && BackgroundMessage("action\n") == "action=7\nvalue=1\n");
  Control(kActionRepeat, kRepeatOff);
  Control(kActionNext);
  usleep(3100000);
  CHECK(BackgroundMessage("action\n").empty());

  // The page says that it leaves, and then the app closes.
  Now(kFirst, "", 3000);
  BackgroundMessage("leave\n");
  CHECK(Plays(kFirst) && State().position_ms >= 3000);
  Now(kFirst, "", 1000);  // Too late.
  Close();
  usleep(50000);
  CHECK(State().mode == kModePlaying);
  OpenApp();
  CHECK(Has(BackgroundMessage("where\n"), "playing=1"));
  BackgroundMessage("take\n");
  BackgroundWait();

  // Without a list YouTube says what comes next. A playlist it knows, or not.
  Control(kActionRepeat, kRepeatOff);
  Now(kSecond, "");
  CHECK(!State().has_list);
  Close();
  CHECK(Plays(kSecond));
  Control(kActionNext);
  CHECK(Plays(kThird));
  Control(kActionPrevious);
  CHECK(Plays(kSecond));
  for (const bool is_private : {false, true}) {
    // The user opens another video before the app has taken the one that played.
    Reopen();
    Now(kFirst, is_private ? "playlist=PLprivate\n" : "playlist=PLpublic\n");
    CHECK(State().mode == kModeApp && Text(kTextVideo) == kFirst && BackgroundUrl().empty());
    BackgroundWait();
    Close();
    CHECK(Plays(kFirst) && Soon([&] { return State().has_list == !is_private; }));
    if (is_private) continue;
    CHECK(Soon([] {  // Once the playlist is there, which waits for the sound.
      usleep(200000);
      Control(kActionSeek, 0);
      Control(kActionPrevious);
      return Text(kTextVideo) == kThird;
    }) && Plays(kThird));
  }

  // Not for guests, and films.
  for (const auto& [video, error] : std::map<std::string, std::string>{{kPrivate, "Private video"}, {kFilm, "This video only plays in OunceTube"}}) {
    Reopen();
    Now(video, "");
    BackgroundWait();
    Close();
    CHECK(Soon([] { return State().mode == kModeFailed; }) && Text(kTextError) == error);
  }
  // It does not matter to the app that this cannot be prepared.
  Reopen();
  BackgroundWait();
  g_player->SetDelays(50, 30);
  Now(kPrivate, "");
  usleep(200000);
  Now(kPrivate, "");
  CHECK(State().mode == kModeApp && Text(kTextError).empty());
  // The addresses are there after a while.
  Now(kFirst, "", 6000);
  CHECK(Soon([] { return Text(kTextTitle) == std::string("Title ") + kFirst; }) && State().mode == kModeApp);
  g_player->SetDelays(50, 1000000);
  Close();
  CHECK(Plays(kFirst));
  // Live, without a position to come back to.
  Reopen();
  Now(kLive, "");
  BackgroundWait();
  Close();
  CHECK(Plays(kLive) && State().live);
  CHECK(Has(SettingsMessage("background_resume=mini"), "saved=1"));
  OpenApp();
  CHECK(BackgroundUrl() == std::string("https://www.youtube.com/tv#/watch?v=") + kLive && Has(BackgroundMessage("start\n"), "mini=1"));
  CHECK(BackgroundMessage("take\n") == std::string("video=") + kLive + "\nplaying=1\nrepeat=0\njoined=0\n");
  BackgroundWait();

  // No connection for a moment.
  Now(kFirst, "");
  g_offline = true;
  Close();
  usleep(300000);
  CHECK(State().mode == kModeLoading);
  g_offline = false;
  CHECK(Plays(kFirst, 8000));

  // The app opens and nothing of this is wanted. Then a new version of the player.
  CHECK(Has(SettingsMessage("background_resume=off"), "saved=1"));
  BackgroundWait();
  CHECK(!system("echo newer > /tmp/background_test/rom/background/ouncetube.nso"));
  OpenApp();
  CHECK(State().mode == kModeIdle && BackgroundUrl().empty() && !Has(BackgroundMessage("start\n"), "mini=0"));
  BackgroundWait();
  CHECK(g_restarts == 1 && !system("grep -q newer /tmp/background_test/card/kaihen/plugins/ouncetube/ouncetube.nso"));
  // The page leaves the video, then the app closes.
  Now(kFirst, "");
  CHECK(State().mode == kModeApp);
  BackgroundMessage("none\n");
  CHECK(State().mode == kModeIdle);
  Close();
  usleep(200000);
  CHECK(State().mode == kModeIdle);

  // Off again. What others put there stays.
  CHECK(!system("touch /tmp/background_test/card/switch/.overlays/other.ovl /tmp/background_test/card/kaihen/plugins/ouncetube/own.txt"));
  OpenApp();
  BackgroundWait();
  AppSound last;
  CHECK(Soon([&] { return last.Played() > 50; }) && BackgroundHasSound());
  CHECK(Has(SettingsMessage("background_play=off"), "saved=1"));
  BackgroundWait();
  CHECK(g_stops == 1 && Has(BackgroundMessage("status\n"), "status=off") && !Exists("/kaihen/plugins/ouncetube/ouncetube.nso") && !Exists("/kaihen/plugins/ouncetube/flags") &&
        Exists("/kaihen/plugins/ouncetube/own.txt") && !Exists("/switch/.overlays/ouncetube.ovl") && Exists("/switch/.overlays/other.ovl"));

  const int there = last.Played();
  CHECK(Soon([&] { return last.Played() > there + 20; }) && !BackgroundHasSound());

  g_player->End();
  network.join();
  sound.join();
  puts("background: ok");
  fflush(stdout);
  _exit(0);
}
