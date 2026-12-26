// Starts Cobalt: Starboard's application loop runs, and its first event
// loads the image and is passed on to it.
#include <errno.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "application.h"
#include "background.h"
#include "code_memory.h"
#include "image.h"
#include "page_script.h"
#include "platform.h"
#include "render_size.h"
#include "settings.h"
#include "starboard/common/log.h"
#include "starboard/event.h"
#include "starboard/system.h"
#include "update.h"

namespace {
void (*g_cobalt_event)(const SbEvent*);
CobaltImage g_image;

void LoadCobalt() {
  const std::string path = std::string(PlatformRoot()) + "/libcobalt.img";
  if (!CobaltImageLoad(path.c_str(), &g_image)) return;
  PageScriptInstall(g_image);
  RenderSizeInstall(g_image);
  const auto sabi = reinterpret_cast<const char* (*)()>(CobaltImageFind(g_image, "GetEvergreenSabiString"));
  const auto agent = reinterpret_cast<const char* (*)()>(CobaltImageFind(g_image, "GetCobaltUserAgentString"));
  if (!sabi || !agent) {
    SB_LOG(ERROR) << "Cobalt's entry points are missing";
    return;
  }
  SB_LOG(INFO) << "First call into Cobalt...";
  SB_LOG(INFO) << "SABI: " << sabi();
  SB_LOG(INFO) << "User agent: " << agent();
  g_cobalt_event = reinterpret_cast<void (*)(const SbEvent*)>(CobaltImageFind(g_image, "SbEventHandle"));
}
}  // namespace

void SbEventHandle(const SbEvent* event) {
  if (!g_cobalt_event && (event->type == kSbEventTypeStart || event->type == kSbEventTypePreload)) {
    LoadCobalt();
    if (!g_cobalt_event) {
      SB_LOG(ERROR) << "Cobalt did not load";
      SbSystemRequestStop(1);
      return;
    }
    SB_LOG(INFO) << "Starting Cobalt";
  }
  if (g_cobalt_event) g_cobalt_event(event);
}

// YouTube's page stores a still splash screen each time, and Cobalt prefers a
// stored one to ours. The name is https://www.youtube.com/tv in base64.
static void ForgetStoredSplashScreen() {
  const std::string path = std::string(PlatformRoot()) + "/cache/splash_screen/aHR0cHM6Ly93d3cueW91dHViZS5jb20vdHY=/splash.html";
  if (unlink(path.c_str()) && errno != ENOENT) SB_LOG(WARNING) << "Cannot remove the stored splash screen: " << strerror(errno);
}

int CobaltMain(int argc, char** argv) {
  // This QA build otherwise lets the whole network control and debug it.
  static char arguments[][40] = {"--disable_webdriver", "--dev_servers_listen_ip=127.0.0.1"};
  // Port 0 is no server either, but keeps the part that runs a page script.
  static char no_debugger[] = "--disable_web_debugger", no_server[] = "--remote_debugging_port=0";
  std::vector<char*> all(argv, argv + argc);
  if (all.empty()) all.push_back(const_cast<char*>("cobalt"));
  for (char* argument : arguments) all.push_back(argument);
  if (!PlatformInitialize()) return 1;
  SettingsLoad();
  BackgroundStart();
  ForgetStoredSplashScreen();
  const bool jit = CodeMemoryStart();
  SB_LOG(INFO) << "JIT: " << (jit ? "on" : "off");
  // A block of code is not there while it changes. V8's helper threads for
  // garbage collection would read it then, so the page's thread does it all.
  static char one_thread[] = "--v8_flags=--single-threaded-gc";
  if (jit) all.push_back(one_thread);
  all.push_back(PageScriptExists() ? no_server : no_debugger);
  std::string url = BackgroundUrl();
  if (!url.empty()) all.push_back(&(url = "--url=" + url)[0]);
  int result;
  {
    CobaltApplication application(SbEventHandle);
    result = application.Run(static_cast<int>(all.size()), all.data());
  }
  UpdateStop();
  SB_LOG(INFO) << "Exit " << result;
  PlatformFinish();
  return result;
}
