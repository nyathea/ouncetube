#include "settings.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <atomic>
#include <mutex>
#include <sstream>

#include "background.h"
#include "code_memory.h"
#include "platform.h"
#include "platform_media.h"
#include "starboard/common/log.h"
#include "starboard/file.h"

namespace {
std::mutex g_mutex, g_file_mutex;
Settings g_settings;
std::atomic<bool> g_high_refresh_rate;

std::string Folder() { return std::string(PlatformRoot()) + "/storage"; }
std::string Path() { return Folder() + "/settings"; }

bool Number(const std::string& text, int* value) {
  if (text.empty() || text.size() > 6 || text.find_first_not_of("0123456789") != std::string::npos) return false;
  *value = atoi(text.c_str());
  return true;
}

const char* Name(BackgroundResume resume) {
  return resume == BackgroundResume::kOff ? "off" : resume == BackgroundResume::kMini ? "mini" : "video";
}

bool Set(const std::string& name, const std::string& value, Settings* s) {
  int number = 0;
  if (name == "max_quality_docked") {
    if (!Number(value, &number)) return false;
    for (int lines : {2160, 1440, 1080, 720, 480}) {
      if (number != lines) continue;
      s->quality_docked = lines;
      return true;
    }
    return false;
  }
  if (name == "jit") {
    if (value != "on" && value != "off") return false;
    s->jit = value == "on";
    return true;
  }
  if (name == "120hz") {
    if (value != "on" && value != "off") return false;
    s->hz120 = value == "on";
    return true;
  }
  if (name == "background_play") {
    if (value != "on" && value != "off") return false;
    s->background_play = value == "on";
    return true;
  }
  if (name == "background_resume") {
    for (BackgroundResume resume : {BackgroundResume::kOff, BackgroundResume::kVideo, BackgroundResume::kMini}) {
      if (value != Name(resume)) continue;
      s->background_resume = resume;
      return true;
    }
  }
  return false;
}

// A line "name=value" for each. JIT has none while nobody chose it.
std::string Text(const Settings& s) {
  std::stringstream text;
  text << "max_quality_docked=" << s.quality_docked << "\n120hz=" << (s.hz120 ? "on" : "off") << "\nbackground_play=" << (s.background_play ? "on" : "off")
       << "\nbackground_resume=" << Name(s.background_resume) << '\n';
  if (s.jit >= 0) text << "jit=" << (s.jit ? "on" : "off") << '\n';
  return text.str();
}

bool Change(const std::string& name, const std::string& value) {
  std::lock_guard<std::mutex> lock(g_file_mutex);
  Settings changed = CurrentSettings();
  if (!Set(name, value, &changed)) return false;
  SettingsReplace(changed);
  VideoForgetAnswers();
  mkdir(Folder().c_str(), 0700);
  const std::string text = Text(changed);
  const bool ok = SbFileAtomicReplace(Path().c_str(), text.data(), text.size());
  SB_LOG(INFO) << "Setting " << name << " = " << value << (ok ? "" : ", but cannot save it");
  if (name == "background_play") BackgroundApply();
  return ok;
}
}  // namespace

Settings CurrentSettings() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_settings;
}
void SettingsReplace(const Settings& settings) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_settings = settings;
}

bool HighRefreshRate() { return g_high_refresh_rate; }

std::string SettingsMessage(const std::string& message) {
  std::string answer;
  const size_t equals = message.find('=');
  if (equals != std::string::npos) answer = Change(message.substr(0, equals), message.substr(equals + 1)) ? "saved=1\n" : "saved=0\n";
  Settings s = CurrentSettings();
  if (s.jit < 0) s.jit = CodeMemoryEnabled();
  return answer + Text(s);
}

void SettingsLoad() {
  FILE* file = fopen(Path().c_str(), "rb");
  // A change was cut off after it deleted the old file. The new one was complete.
  if (!file && errno == ENOENT && !rename((Path() + ".tmp").c_str(), Path().c_str())) file = fopen(Path().c_str(), "rb");
  Settings s;
  if (file) {
    std::string text(4096, 0);
    text.resize(fread(&text[0], 1, text.size(), file));
    fclose(file);
    std::stringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
      const size_t equals = line.find('=');
      if (line.compare(0, 12, "sound_delay=") == 0) continue;  // Only 0.15.0 had it.
      if (equals == std::string::npos || !Set(line.substr(0, equals), line.substr(equals + 1), &s)) SB_LOG(ERROR) << "Not a setting: " << line.substr(0, 60);
    }
  }
  SettingsReplace(s);
  g_high_refresh_rate = s.hz120;
  std::string text = Text(s);
  for (char& c : text)
    if (c == '\n') c = ' ';
  SB_LOG(INFO) << "Settings: " << text;
}
