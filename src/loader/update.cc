#include "update.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "platform.h"
#include "sha256.h"
#include "starboard/common/log.h"
#include "starboard/system.h"
#include "starboard/thread.h"
#include "unzip.h"

namespace {
constexpr char kLatest[] = "https://api.github.com/repos/nyathea/ouncetube/releases/latest";
constexpr char kDownload[] = "https://github.com/nyathea/ouncetube/releases/download/";
constexpr char kApp[] = "ouncetube.nro", kImage[] = "libcobalt.img";
constexpr uint64_t kLargest = 512 << 20;

std::mutex g_mutex;  // For the next four.
const char* g_state = "idle";
std::string g_error;
Release g_release;
bool g_shown;
std::atomic<int> g_percent;
std::atomic<bool> g_cancel, g_restart;
SbThread g_thread = kSbThreadInvalid;  // Only the page's thread, and the last one, use it.

std::string Folder() { return std::string(PlatformRoot()) + "/update"; }

void Set(const char* state, const std::string& error = "") {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_state = state;
  g_error = error;
  if (error.empty()) {
    SB_LOG(INFO) << "Update: " << state;
  } else {
    SB_LOG(ERROR) << "Update: " << error;
  }
}

bool Exists(const std::string& path) {
  struct stat info;
  return !stat(path.c_str(), &info);
}

// Removes what an update leaves in its folder, and nothing else.
void Clean(const std::string& folder) {
  std::vector<std::string> names;
  if (DIR* directory = opendir(folder.c_str())) {
    while (const dirent* entry = readdir(directory)) {
      const std::string name = entry->d_name;
      const std::string number = name.compare(0, 4, "old-") ? name : name.substr(4);
      if (name == "ready" || name == "ready.tmp" || name == "update.zip" ||
          (!number.empty() && number.find_first_not_of("0123456789") == std::string::npos))
        names.push_back(name);
    }
    closedir(directory);
  }
  unlink((folder + "/ready").c_str());  // First, as the others are no update without it.
  for (const std::string& name : names) unlink((folder + "/" + name).c_str());
  rmdir(folder.c_str());
}

// The value after "key": from `at` on, a string with its quotes or a number.
std::string Value(const std::string& json, const std::string& key, size_t at, size_t end = std::string::npos) {
  const std::string quoted = "\"" + key + "\"";
  at = json.find(quoted, at);
  if (at == std::string::npos || at >= end) return "";
  at = json.find_first_not_of(" \t\r\n", at + quoted.size());
  if (at == std::string::npos || json[at] != ':') return "";
  at = json.find_first_not_of(" \t\r\n", at + 1);
  if (at == std::string::npos) return "";
  size_t last = at + 1;
  if (json[at] == '"') {
    while (last < json.size() && json[last] != '"') last += json[last] == '\\' ? 2 : 1;
    return last < json.size() ? json.substr(at, last + 1 - at) : "";
  }
  while (last < json.size() && !strchr(",}] \t\r\n", json[last])) ++last;
  return json.substr(at, last - at);
}
std::string Plain(const std::string& quoted) {
  return quoted.size() < 2 || quoted[0] != '"' ? "" : quoted.substr(1, quoted.size() - 2);
}

struct Version {
  int part[3] = {0, 0, 0};
  bool final = true;  // No "-test1" or the like after it.
  explicit Version(const std::string& text) { final = sscanf(text.c_str(), "%d.%d.%d", part, part + 1, part + 2) < 1 || text.find('-') == std::string::npos; }
};

std::string Check() {
  std::string json;
  const std::string error = PlatformFetch(kLatest, [&](const char* data, size_t size) {
    json.append(data, size);
    return !g_cancel && json.size() < 4 << 20;
  });
  if (!error.empty()) return error;
  Release release;
  if (!ReadRelease(json, &release)) return "GitHub's answer has no release that fits";
  const bool newer = IsNewer(release.version, VERSION);
  SB_LOG(INFO) << "Update: the latest release is " << release.version;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_release = release;
  }
  Set(newer ? "available" : "none");
  return "";
}

std::string Download(const Release& release, const std::string& path) {
  const std::unique_ptr<FILE, int (*)(FILE*)> file(fopen(path.c_str(), "wb"), fclose);
  if (!file) return "Cannot write to the SD card. Is it full?";
  setvbuf(file.get(), nullptr, _IOFBF, 1 << 20);
  Sha256 sum;
  uint64_t size = 0;
  bool written = true;
  const std::string error = PlatformFetch(std::string(kDownload) + "v" + release.version + "/" + release.file, [&](const char* data, size_t length) {
    size += length;
    sum.Add(data, length);
    written = fwrite(data, 1, length, file.get()) == length;
    g_percent = size * 100 / release.size;
    return written && !g_cancel && size <= release.size;
  });
  if (!written || fflush(file.get())) return "Cannot write to the SD card. Is it full?";
  if (!error.empty()) return error;
  if (size != release.size || sum.Finish() != release.sha256) return "The download is damaged";
  return "";
}

std::string Install() {
  Release release;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    release = g_release;
  }
  const std::string folder = Folder(), zip = folder + "/update.zip";
  Clean(folder);
  if (mkdir(folder.c_str(), 0777) && errno != EEXIST) return "Cannot write to the SD card. Is it full?";
  std::string error = Download(release, zip);
  if (!error.empty()) return error;
  g_percent = 0;
  Set("unpacking");
  const std::vector<std::string> names = Unzip(zip, "switch/ouncetube/", folder, [](int percent) {
    g_percent = percent;
    return !g_cancel;
  }, &error);
  if (!error.empty()) return error;
  unlink(zip.c_str());
  bool app = false, image = false;
  std::string list;
  for (const std::string& name : names) {
    app |= name == kApp;
    image |= name == kImage;
    list += (name == kApp ? PlatformAppFile() : std::string(PlatformRoot()) + "/" + name) + "\n";
  }
  if (!app || !image) return "The release lacks a file";
  const std::string ready = folder + "/ready";
  FILE* const file = fopen((ready + ".tmp").c_str(), "wb");
  const bool written = file && fwrite(list.data(), 1, list.size(), file) == list.size();
  if ((file && fclose(file)) || !written || rename((ready + ".tmp").c_str(), ready.c_str())) return "Cannot write to the SD card. Is it full?";
  Set("ready");
  return "";
}

void* Run(void* install) {
  const std::string error = install ? Install() : Check();
  if (error.empty()) return nullptr;
  if (install) Clean(Folder());
  if (install && g_cancel) {
    Set("available");
  } else {
    Set("error", error);
  }
  return nullptr;
}

void Start(bool install) {
  if (SbThreadIsValid(g_thread)) SbThreadJoin(g_thread, nullptr);
  g_cancel = false;
  g_percent = 0;
  Set(install ? "downloading" : "checking");
  g_thread = SbThreadCreate(512 << 10, kSbThreadPriorityLow, kSbThreadNoAffinity, true, "update", Run, install ? &g_thread : nullptr);
  if (!SbThreadIsValid(g_thread)) Set("error", "Cannot start a thread");
}

bool MakeParents(const std::string& path) {
  for (size_t slash = path.find('/', 1); slash != std::string::npos; slash = path.find('/', slash + 1))
    if (mkdir(path.substr(0, slash).c_str(), 0777) && errno != EEXIST && !Exists(path.substr(0, slash))) return false;
  return true;
}
bool Move(const std::string& from, const std::string& to) {
  if (!rename(from.c_str(), to.c_str())) return true;
  SB_LOG(ERROR) << "Update: cannot move " << from << " to " << to << ": " << strerror(errno);
  return false;
}
}  // namespace

bool IsNewer(const std::string& a, const std::string& b) {
  const Version one(a), two(b);
  for (int i = 0; i < 3; ++i)
    if (one.part[i] != two.part[i]) return one.part[i] > two.part[i];
  return one.final && !two.final;
}

bool ReadRelease(const std::string& json, Release* release) {
  const std::string tag = Plain(Value(json, "tag_name", 0));
  if (tag.size() < 2 || tag[0] != 'v' || tag.find_first_not_of("0123456789.", 1) != std::string::npos) return false;
  release->version = tag.substr(1);
  release->file = "ouncetube-" + release->version + ".zip";
  for (size_t at = json.find("\"assets\""); at != std::string::npos; ++at) {
    at = json.find("\"name\"", at);
    if (at == std::string::npos) break;
    if (Plain(Value(json, "name", at)) != release->file) continue;
    const size_t end = json.find("\"browser_download_url\"", at);  // The last one of this file.
    const std::string digest = Plain(Value(json, "digest", at, end));
    release->size = strtoull(Value(json, "size", at, end).c_str(), nullptr, 10);
    if (digest.compare(0, 7, "sha256:") || digest.size() != 7 + 64 || !release->size || release->size > kLargest) return false;
    release->sha256 = digest.substr(7);
    return true;
  }
  return false;
}

std::string UpdateMessage(const std::string& message) {
  std::unique_lock<std::mutex> lock(g_mutex);
  const std::string state = g_state;
  lock.unlock();
  const bool busy = state == "checking" || state == "downloading" || state == "unpacking" || state == "ready";
  if (message == "check" && !busy) Start(false);
  if (message == "install" && !busy && !g_release.version.empty() && IsNewer(g_release.version, VERSION)) Start(true);
  if (message == "cancel") g_cancel = true;
  if (message == "restart" && state == "ready") {
    g_restart = true;
    SbSystemRequestStop(0);
  }
  lock.lock();
  if (message == "shown") g_shown = true;
  return "{\"state\":\"" + std::string(g_state) + "\",\"current\":\"" VERSION "\",\"version\":\"" + g_release.version + "\",\"percent\":" +
         std::to_string(g_percent) + ",\"shown\":" + (g_shown ? "true" : "false") + ",\"error\":\"" + g_error + "\"}";
}

void UpdateStop() {
  g_cancel = true;
  if (SbThreadIsValid(g_thread)) SbThreadJoin(g_thread, nullptr);
  g_thread = kSbThreadInvalid;
}

bool UpdateRestart() { return g_restart; }

bool UpdateInstall(const std::string& folder) {
  std::string list;
  if (FILE* file = fopen((folder + "/ready").c_str(), "rb")) {
    char part[1024];
    while (const size_t size = fread(part, 1, sizeof(part), file)) list.append(part, size);
    fclose(file);
  } else {
    if (Exists(folder)) Clean(folder);  // Of a download that did not end.
    return false;
  }
  struct Item {
    std::string from, to, old;
  };
  std::vector<Item> items;
  for (size_t at = 0, end; (end = list.find('\n', at)) != std::string::npos; at = end + 1) {
    const std::string number = std::to_string(items.size());
    items.push_back({folder + "/" + number, list.substr(at, end - at), folder + "/old-" + number});
  }
  // The app last, as it can put the others in their place.
  for (size_t i = 0; i + 1 < items.size(); ++i)
    if (items[i].to == PlatformAppFile()) std::swap(items[i], items.back());
  std::vector<const Item*> done;
  bool ok = !items.empty();
  for (const Item& item : items) {
    if (!Exists(item.from) && Exists(item.to)) continue;  // Done, before the power went off.
    ok = MakeParents(item.to);
    if (ok && Exists(item.to)) {
      unlink(item.old.c_str());
      ok = Move(item.to, item.old);
    }
    if (ok && !Move(item.from, item.to)) {
      ok = false;
      if (Exists(item.old)) Move(item.old, item.to);
    }
    if (!ok) break;
    done.push_back(&item);
  }
  if (!ok) {
    for (; !done.empty(); done.pop_back()) {
      unlink(done.back()->to.c_str());
      if (Exists(done.back()->old)) Move(done.back()->old, done.back()->to);
    }
  }
  Clean(folder);
  SB_LOG(INFO) << "Update: " << (ok ? "installed" : "not installed, the old version stays");
  return ok;
}
