// Updates OunceTube from its releases on GitHub. The page (mods/ui/update.js in
// OunceTube Injector) only says when; what is installed is decided here.
//
// An update is unpacked next to the app, and takes its place after the app has
// closed, or before it starts if it did not close properly.
#pragma once
#include <functional>
#include <string>

constexpr char kUpdateService[] = "com.nyathea.ouncetube.Update";
// "check", "install", "cancel", "restart", "shown" or "?". Answers with JSON.
std::string UpdateMessage(const std::string& message);
// Ends a check or a download. When the app closes.
void UpdateStop();
// Whether the user wants the app to start again.
bool UpdateRestart();

// Puts an unpacked update in `folder` in its place, all of it or nothing.
// Returns whether there was one. No file of the app may be open.
bool UpdateInstall(const std::string& folder);

// The rest is for the tests.
struct Release {
  std::string version, file, sha256;
  uint64_t size = 0;
};
bool ReadRelease(const std::string& json, Release* release);
// Whether version `a` is newer than `b`. 0.15.0-test1 is older than 0.15.0.
bool IsNewer(const std::string& a, const std::string& b);

// Of the platform:
// Gets a file over https and gives it to `write` in parts, until that returns
// false. Returns what went wrong, or "".
std::string PlatformFetch(const std::string& url, const std::function<bool(const char* data, size_t size)>& write);
// The path of ouncetube.nro, or "" if it is not known.
std::string PlatformAppFile();
