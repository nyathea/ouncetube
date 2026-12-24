// Two entries in Cobalt's tables of virtual functions are replaced. They are
// data, so no code changes.
// - Cobalt makes a debug module for each page, before the document loads, and
//   calls Thaw() on its agents. The module can run a script file; the agents
//   use that for their own.
// - The page's Content Security Policy refuses other servers. CanLoad() lets
//   the script reach the ones in kAllowed, and nothing else.
#include "page_script.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <string>

#include "platform.h"
#include "starboard/common/log.h"

// src/loader/screen.js, keyboard.js and drm.js, inside the program.
asm(R"(
.pushsection .rodata.page_scripts, "a"
.global screen_js, screen_js_end, keyboard_js, keyboard_js_end, drm_js, drm_js_end
screen_js: .incbin "src/loader/screen.js"
screen_js_end:
keyboard_js: .incbin "src/loader/keyboard.js"
keyboard_js_end:
drm_js: .incbin "src/loader/drm.js"
drm_js_end:
.popsection
)");
extern "C" const char screen_js[], screen_js_end[], keyboard_js[], keyboard_js_end[], drm_js[], drm_js_end[];

namespace {
constexpr const char* kScripts[] = {"screen.js", "keyboard.js", "drm.js", "tizentube.js"};

// From the symbols of Cobalt 5.60.2, arm64, sbversion 15, qa.
constexpr uint8_t kBuildId[] = {0x3c, 0xd6, 0xae, 0x3e, 0xd0, 0x81, 0xdd, 0xa5};
constexpr size_t kBuildIdOffset = 0x40;            // Of the NRO header.
constexpr size_t kThawEntry = 0x23df8d8;           // In DOMAgent's table, which CobaltAgent shares.
constexpr size_t kThaw = 0x2329c20;                // AgentBase::Thaw(JSONObject)
constexpr size_t kCanLoadEntry = 0x23ade20;        // In CspDelegateSecure's table.
constexpr size_t kCanLoad = 0x1c16cdc;             // CanLoad(ResourceType, const GURL&, bool) const
constexpr size_t kRunScriptFile = 0x232e6d0;       // DebugScriptRunner::RunScriptFile(const std::string&)
constexpr size_t kAgentDomain = 8;                 // AgentBase::domain_
constexpr size_t kAgentDispatcher = 56;            // AgentBase::dispatcher_
constexpr size_t kDispatcherRunner = 8;            // DebugDispatcher::script_runner_
constexpr int kImage = 1, kXhr = 7;                // CspDelegate::ResourceType

const char* const kAllowed[] = {"https://sponsor.ajay.app/", "https://dearrow-thumb.ajay.app/"};

// A std::string of Cobalt's libc++.
struct String {
  explicit String(const char* s) : bytes{static_cast<uint8_t>(strlen(s) * 2)} {  // Up to 22 characters.
    memcpy(bytes + 1, s, strlen(s));
  }
  bool StartsWith(const char* prefix) const {
    const char* text = reinterpret_cast<const char*>(bytes + 1);
    size_t size = bytes[0] >> 1;
    if (bytes[0] & 1) {
      memcpy(&size, bytes + 8, sizeof(size));
      memcpy(&text, bytes + 16, sizeof(text));
    }
    return size >= strlen(prefix) && !memcmp(text, prefix, strlen(prefix));
  }
  alignas(8) uint8_t bytes[24];
};

void (*g_thaw)(void* agent, void* state);
bool (*g_run_script_file)(void* runner, const String& name);
bool (*g_can_load)(const void* policy, int type, const String& url, bool redirected);

std::string Path(const char* script) { return std::string(PlatformRoot()) + "/content/web/debug_backend/" + script; }

bool Exists(const char* script) {
  struct stat info;
  return !stat(Path(script).c_str(), &info);
}

// Cobalt runs only files, so those in the program go to the SD card.
void WriteScript(const char* name, const char* begin, const char* end) {
  const std::string script(begin, end), path = Path(name);
  std::string old(script.size() + 1, 0);
  if (FILE* file = fopen(path.c_str(), "rb")) {
    old.resize(fread(&old[0], 1, old.size(), file));
    fclose(file);
    if (old == script) return;
  }
  FILE* file = fopen(path.c_str(), "wb");
  const bool written = file && fwrite(script.data(), 1, script.size(), file) == script.size();
  if ((file && fclose(file)) || !written) SB_LOG(ERROR) << "Page script: cannot write " << name;
}

void Thaw(void* agent, void* state) {
  g_thaw(agent, state);
  const uint8_t* const bytes = static_cast<uint8_t*>(agent);
  if (memcmp(bytes + kAgentDomain, "\6DOM", 5)) return;
  // Not the dispatcher's own RunScriptFile(): that needs a debugger.
  uint8_t* dispatcher;
  void* runner;
  memcpy(&dispatcher, bytes + kAgentDispatcher, sizeof(dispatcher));
  memcpy(&runner, dispatcher + kDispatcherRunner, sizeof(runner));
  for (const char* script : kScripts)
    if (Exists(script) && !g_run_script_file(runner, String(script))) SB_LOG(ERROR) << "Page script: " << script << " failed";
}

// A GURL starts with its text.
bool CanLoad(const void* policy, int type, const String& url, bool redirected) {
  if (type == kXhr || type == kImage)
    for (const char* prefix : kAllowed)
      if (url.StartsWith(prefix)) return true;
  return g_can_load(policy, type, url, redirected);
}

template <typename Function>
bool Holds(const CobaltImage& image, size_t entry, size_t function, Function* original) {
  uint64_t value = 0;
  if (entry + sizeof(value) > image.size) return false;
  memcpy(&value, image.base + entry, sizeof(value));
  *original = reinterpret_cast<Function>(value);
  return value == reinterpret_cast<uint64_t>(image.base + function);
}
template <typename Function>
void Replace(const CobaltImage& image, size_t entry, Function function) {
  memcpy(image.base + entry, &function, sizeof(function));
}
}  // namespace

bool PageScriptExists() {
  for (const char* script : kScripts)
    if (Exists(script)) return true;
  return false;
}

void PageScriptInstall(const CobaltImage& image) {
  WriteScript("screen.js", screen_js, screen_js_end);
  WriteScript("keyboard.js", keyboard_js, keyboard_js_end);
  WriteScript("drm.js", drm_js, drm_js_end);
  if (!PageScriptExists()) return;
  if (memcmp(image.base + kBuildIdOffset, kBuildId, sizeof(kBuildId)) ||
      !Holds(image, kThawEntry, kThaw, &g_thaw) || !Holds(image, kCanLoadEntry, kCanLoad, &g_can_load)) {
    SB_LOG(ERROR) << "Page script: not for this build of Cobalt";
    return;
  }
  g_run_script_file = reinterpret_cast<decltype(g_run_script_file)>(image.base + kRunScriptFile);
  Replace(image, kThawEntry, &Thaw);
  Replace(image, kCanLoadEntry, &CanLoad);
  for (const char* script : kScripts)
    if (Exists(script)) SB_LOG(INFO) << "Page script: " << script;
}
