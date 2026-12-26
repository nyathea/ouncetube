// The settings, what they do to the videos, and what + does.
#include "settings.h"

#include <stdio.h>
#include <stdlib.h>

#include "exit.h"
#include "platform_media.h"
#include "platform_window.h"
#include "starboard/extension/graphics.h"
#include "starboard/player.h"
#include "starboard/system.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); return 1; } } while (0)

static bool Has(const std::string& answer, const char* line) {
  return ("\n" + answer).find(std::string("\n") + line + "\n") != std::string::npos;
}
static bool Saved(const char* change) { return Has(SettingsMessage(change), "saved=1"); }

int main() {
  const Settings usual;
  // The page's messages. The file is in the test's folder.
  setenv("TEST_ROOT", "/tmp/settings_test", 1);
  CHECK(!system("rm -rf /tmp/settings_test && mkdir /tmp/settings_test"));
  SettingsLoad();
  std::string answer = SettingsMessage("?");
  CHECK(Has(answer, "max_quality_docked=2160") && Has(answer, "jit=off") && Has(answer, "120hz=off") && Has(answer, "background_play=off") && Has(answer, "background_resume=video") && answer.find("saved") == std::string::npos);
  CHECK(system("test -e /tmp/settings_test/storage/settings"));  // Nobody changed anything.
  for (const char* change : {"max_quality_docked=1440", "jit=on", "120hz=on", "background_resume=mini"})
    CHECK(Saved(change) && Has(SettingsMessage("?"), change));
  for (const char* wrong : {"button_x=ok", "max_quality_handheld=720", "x=1", "=", "x=", "jit=", "sound_delay=50", "max_quality_docked=-1", "max_quality_docked=",
                            "max_quality_docked=1000", "120hz=yes", "background_play=1", "background_resume=on", "jit=on\n120hz=on"})
    CHECK(Has(SettingsMessage(wrong), "saved=0"));
  const auto loaded = [&] {  // As at the next start.
    SettingsReplace(usual);
    SettingsLoad();
    const Settings s = CurrentSettings();
    return s.quality_docked == 1440 && s.jit == 1 && s.background_resume == BackgroundResume::kMini;
  };
  CHECK(!HighRefreshRate() && !SbSystemGetExtension(kCobaltExtensionGraphicsName));  // Not before the next start.
  CHECK(loaded() && CurrentSettings().hz120 && HighRefreshRate());
  const auto* graphics = static_cast<const CobaltExtensionGraphicsApi*>(SbSystemGetExtension(kCobaltExtensionGraphicsName));
  CHECK(graphics && graphics->GetMinimumFrameIntervalInMilliseconds() == 6 && graphics->GetMaximumFrameIntervalInMilliseconds() < 0);
  // A change that was cut off.
  CHECK(!rename("/tmp/settings_test/storage/settings", "/tmp/settings_test/storage/settings.tmp") && loaded() && !system("test -e /tmp/settings_test/storage/settings"));
  // A broken file.
  CHECK(!system("printf 'abc\\n=\\njit=maybe\\nsound_delay=100\\nmax_quality_docked=720\\n\\377\\377' > /tmp/settings_test/storage/settings"));
  SettingsLoad();
  CHECK(CurrentSettings().quality_docked == 720 && CurrentSettings().jit == -1);
  // It cannot be saved, but counts for now.
  CHECK(!system("rm -rf /tmp/settings_test/storage && touch /tmp/settings_test/storage"));
  answer = SettingsMessage("max_quality_docked=480");
  CHECK(Has(answer, "saved=0") && Has(answer, "max_quality_docked=480") && !system("rm /tmp/settings_test/storage"));

  // +
  const auto nothing = ExitStep::kNothing, ask = ExitStep::kAsk, close = ExitStep::kClose;
  {
    ExitState x;  // Held since before the window. Then nobody can ask.
    CHECK(x.Update(true, 0, false, false) == nothing && x.Update(false, 1, false, false) == nothing && x.Update(true, 2, false, false) == close);
    CHECK(x.Update(true, 3, false, false) == nothing);
  }
  {
    ExitState x;
    CHECK(x.Update(false, 0, true, true) == nothing && x.Update(true, 1, true, true) == ask && x.Update(false, 2, true, false) == nothing);
    CHECK(x.Update(false, 500'000, true, true) == nothing && x.Update(false, 9'000'000, true, true) == nothing);  // The question is there.
    CHECK(x.Update(true, 9'000'001, true, true) == ask && x.Update(false, 9'000'002, true, false) == nothing);
    CHECK(x.Update(true, 9'100'000, true, false) == nothing);                                                     // Still waiting.
    CHECK(x.Update(true, 10'500'000, true, false) == nothing && x.Update(true, 10'500'001, true, false) == close);  // The page does not work.
    CHECK(x.Update(true, 10'600'000, true, false) == nothing);
  }
  CHECK(!ExitCanAsk());
  ExitPageOpened();
  ExitAsking();
  CHECK(ExitCanAsk() && !ExitShown() && ExitMessage("shown").empty() && ExitShown());
  ExitPageClosed();
  CHECK(!ExitCanAsk());

  // Videos.
  setenv("COBALT_4K", "1", 1);
  Settings s;
  s.quality_docked = 1440;
  SettingsReplace(s);
  VideoSetDocked(true);
  CHECK(SbWindowIsValid(SbWindowCreate(nullptr)) && WindowSetSize(3840, 2160) && VideoLimit() == "1440 0");
  const auto plays = [](int width, int height) {
    const std::string mime = "video/webm; codecs=\"vp9\"; width=" + std::to_string(width) + "; height=" + std::to_string(height) + "; framerate=30";
    return SbMediaCanPlayMimeAndKeySystem(mime.c_str(), "") == kSbMediaSupportTypeProbably;
  };
  CHECK(!plays(3840, 2160) && !plays(3840, 1600) && plays(2560, 1440) && plays(1080, 1920) && plays(0, 0));
  WindowSetSize(1920, 1080);
  CHECK(!plays(2560, 1440) && plays(1920, 1080));
  // A change on the page counts at once.
  CHECK(Saved("max_quality_docked=480") && VideoLimit() == "480 1");
  CHECK(!plays(1920, 1080) && !plays(1280, 720) && !plays(720, 1280) && plays(854, 480) && plays(480, 854));
  VideoSetDocked(false);  // With the same size. The setting is for the dock.
  CHECK(plays(1920, 1080) && VideoLimit() == "1080 1");
  VideoSetDocked(true);
  CHECK(!plays(1920, 1080) && Saved("max_quality_docked=2160") && plays(1920, 1080) && VideoLimit() == "2160 0" && !system("rm -rf /tmp/settings_test/storage"));
  puts("settings: ok");
  _Exit(0);
}
