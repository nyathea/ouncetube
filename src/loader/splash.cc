// YouTube's splash screen, with src/loader/offline.js added: a second file next to
// the first, as Cobalt runs our other scripts only in YouTube's page.
#include "splash.h"

#include <stdio.h>
#include <sys/stat.h>

#include "platform.h"
#include "starboard/common/log.h"

asm(R"(
.pushsection .rodata.splash, "a"
.global offline_js, offline_js_end
offline_js: .incbin "src/loader/offline.js"
offline_js_end:
.popsection
)");
extern "C" const char offline_js[], offline_js_end[];

namespace {
#define DIRECTORY "/cobalt/browser/splash_screen/"
const char* g_url = "file://" DIRECTORY "youtube_splash_screen.html";

bool Read(const std::string& path, std::string* text) {
  FILE* file = fopen(path.c_str(), "rb");
  if (!file) return false;
  struct stat info;
  text->resize(!fstat(fileno(file), &info) && info.st_size > 0 ? info.st_size : 0);
  const bool ok = !text->empty() && fread(&(*text)[0], 1, text->size(), file) == text->size();
  fclose(file);
  return ok;
}

bool Write(const std::string& path, const std::string& text) {
  FILE* file = fopen(path.c_str(), "wb");
  if (!file) return false;
  const bool ok = fwrite(text.data(), 1, text.size(), file) == text.size();
  return !fclose(file) && ok;
}
}  // namespace

bool SplashAddScript(std::string* page, const std::string& script) {
  // The page allows only its own script, by its hash. It is a local file that
  // loads nothing, so any script in it may run.
  const std::string rule = "script-src '";
  const size_t from = page->find(rule);
  if (from == std::string::npos) return false;
  const size_t value = from + rule.size() - 1, end = page->find(';', value), body = page->rfind("</body>");
  if (end == std::string::npos || body == std::string::npos || body < end) return false;
  page->insert(body, "<script>\n" + script + "</script>\n");
  page->replace(value, end - value, "'unsafe-inline'");
  return true;
}

void SplashInstall() {
  const std::string directory = std::string(PlatformRoot()) + "/content/web" DIRECTORY;
  const std::string ours = directory + "ouncetube_splash_screen.html";
  std::string page, old;
  if (!Read(directory + "youtube_splash_screen.html", &page) ||
      !SplashAddScript(&page, std::string(offline_js, offline_js_end)) ||
      ((!Read(ours, &old) || old != page) && !Write(ours, page))) {
    SB_LOG(WARNING) << "The splash screen stays without messages";
    return;
  }
  g_url = "file://" DIRECTORY "ouncetube_splash_screen.html";
}

const char* SplashUrl() { return g_url; }
