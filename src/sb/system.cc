// System functions that the two platforms share.
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <string>

#include "code_memory.h"
#include "platform.h"
#include "platform_service.h"
#include "quiet.h"
#include "redact.h"
#include "settings.h"
#include "starboard/common/configuration_defaults.h"
#include "starboard/common/log.h"
#include "starboard/common/string.h"
#include "starboard/extension/configuration.h"
#include "starboard/extension/graphics.h"
#include "starboard/extension/platform_service.h"
#include "starboard/log.h"
#include "starboard/shared/starboard/get_home_directory.h"
#include "starboard/system.h"

namespace {
const char* RasterizerType() { return "direct-gles"; }
// Pictures that are ready to draw. Cobalt's own choice is 16 MB for a start in
// handheld, about a dozen thumbnails, and it stays that when docked.
int ImageCacheSize() { return 128 << 20; }
// YouTube's own, with src/loader/offline.js, in content/web.
const char* SplashUrl() { return "file:///cobalt/browser/splash_screen/ouncetube_splash_screen.html"; }
bool EnableJit() { return CodeMemoryEnabled(); }  // Else V8 only interprets.

namespace d = ::starboard::common;
const CobaltExtensionConfigurationApi kConfiguration = {
    kCobaltExtensionConfigurationName, 3,
    &d::CobaltUserOnExitStrategyDefault, &d::CobaltRenderDirtyRegionOnlyDefault, &d::CobaltEglSwapIntervalDefault,
    &SplashUrl, &d::CobaltEnableQuicDefault, &d::CobaltSkiaCacheSizeInBytesDefault,
    &d::CobaltOffscreenTargetCacheSizeInBytesDefault, &d::CobaltEncodedImageCacheSizeInBytesDefault,
    &ImageCacheSize, &d::CobaltLocalTypefaceCacheSizeInBytesDefault,
    &d::CobaltRemoteTypefaceCacheSizeInBytesDefault, &d::CobaltMeshCacheSizeInBytesDefault,
    &d::CobaltSoftwareSurfaceCacheSizeInBytesDefault, &d::CobaltImageCacheCapacityMultiplierWhenPlayingVideoDefault,
    &d::CobaltSkiaGlyphAtlasWidthDefault, &d::CobaltSkiaGlyphAtlasHeightDefault,
    &d::CobaltJsGarbageCollectionThresholdInBytesDefault, &d::CobaltReduceCpuMemoryByDefault,
    &d::CobaltReduceGpuMemoryByDefault, &d::CobaltGcZealDefault, &RasterizerType, &EnableJit,
    &d::CobaltFallbackSplashScreenTopicsDefault, &d::CobaltCanStoreCompiledJavascriptDefault,
};

// Without this Cobalt draws at most every 16 ms. Its timer is up to 1 ms late,
// so this is well below the 8.3 ms of 120 Hz, and the screen makes it wait for
// the rest. -1 is "only changes".
const CobaltExtensionGraphicsApi kGraphics120Hz = {kCobaltExtensionGraphicsName, 2, [] { return -1.0f; }, [] { return 6.0f; }};

bool MakeDirectory(const std::string& path) {
  struct stat info;
  return !stat(path.c_str(), &info) ? S_ISDIR(info.st_mode) : !mkdir(path.c_str(), 0700);
}
}  // namespace

namespace starboard::shared::starboard {
// Where Cobalt's storage record (cookies, local storage) goes.
bool GetHomeDirectory(char* out, int size) {
  return SbSystemGetPath(kSbSystemPathStorageDirectory, out, size);
}
}  // namespace starboard::shared::starboard

const void* SbSystemGetExtension(const char* name) {
  if (!strcmp(name, kCobaltExtensionConfigurationName)) return &kConfiguration;
  if (!strcmp(name, kCobaltExtensionGraphicsName)) return HighRefreshRate() ? &kGraphics120Hz : nullptr;
  if (!strcmp(name, kCobaltExtensionPlatformServiceName)) return PlatformServiceExtension();
  return nullptr;
}

bool SbSystemGetPath(SbSystemPathId id, char* out, int size) {
  if (!out || size <= 0) return false;
  std::string path = PlatformRoot();
  bool create = true;
  switch (id) {
    case kSbSystemPathContentDirectory: path = ROM_FILES "/content"; create = false; break;
    case kSbSystemPathCacheDirectory: path += "/cache"; break;
    case kSbSystemPathDebugOutputDirectory: path += "/log"; break;
    case kSbSystemPathTempDirectory: path += "/tmp"; break;
    case kSbSystemPathStorageDirectory: path += "/storage"; break;
    case kSbSystemPathExecutableFile: path += "/cobalt.nro"; create = false; break;
    // Cobalt's own fonts are in the content directory.
    default: return false;
  }
  if (create && !MakeDirectory(path)) return false;
  return starboard::strlcpy(out, path.c_str(), size) < size;
}

bool SbSystemGetProperty(SbSystemPropertyId id, char* out, int size) {
  const char* value = nullptr;
  switch (id) {
    case kSbSystemPropertyFriendlyName: value = "Cobalt homebrew"; break;
    case kSbSystemPropertyBrandName: value = "Homebrew"; break;
    case kSbSystemPropertyModelName: value = "CobaltOunce"; break;
    case kSbSystemPropertyChipsetModelNumber: value = "Unknown"; break;
    case kSbSystemPropertyFirmwareVersion: value = "0.1"; break;
    case kSbSystemPropertyModelYear: value = "2025"; break;
    case kSbSystemPropertySystemIntegratorName: value = "Homebrew"; break;
    case kSbSystemPropertyPlatformName: value = "Homebrew; Switch 2"; break;
    // No certification scope or key: this is not a certified device.
    default: return false;
  }
  return out && starboard::strlcpy(out, value, size) < size;
}

void SbLogRaw(const char* message) {
  if (IsForLog(message)) PlatformLog(RedactLog(message).c_str());
}
void SbLogFlush() {}
void SbLog(SbLogPriority, const char* message) { SbLogRaw(message); }
void SbLogFormat(const char* format, va_list arguments) {
  char text[4096];
  vsnprintf(text, sizeof(text), format, arguments);
  SbLogRaw(text);
}
