// The settings that the app needs itself. OunceTube Injector shows them, in
// mods/ui/ounceTube.js, and they are saved next to Cobalt's data.
#pragma once
#include <string>

struct Settings {
  int quality_docked = 2160;  // Lines. Handheld always has 1080, and a TV its own limit.
  int sound_delay = 0;        // ms
  int jit = -1;               // 1, 0, or -1: as built.
  bool hz120 = false;         // Asks for a 120 Hz screen.
};

// From any thread. The page can change them while the app runs.
Settings CurrentSettings();
void SettingsLoad();
// hz120 at the start: Cobalt asks only then how often it may draw.
bool HighRefreshRate();
// "name=value" changes a setting, for now and for the next start; anything else
// only asks. The answer has a line
// "name=value" for each setting, and "saved=1" or "saved=0" after a change.
constexpr char kSettingsService[] = "com.nyathea.ouncetube.Settings";
std::string SettingsMessage(const std::string& message);
void SettingsReplace(const Settings& settings);  // For tests.
