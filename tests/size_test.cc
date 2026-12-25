// Which videos YouTube may pick: no more than the hardware decodes, nor than
// the screen shows, also after the screen changed.
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "platform_media.h"
#include "platform_window.h"
#include "starboard/shared/starboard/media/mime_supportability_cache.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); fflush(stdout); _exit(1); } } while (0)

int main() {
  setenv("COBALT_4K", "1", 1);  // The console's limits, not the test bed's.
  const auto vp9 = kSbMediaVideoCodecVp9, h264 = kSbMediaVideoCodecH264;
  CHECK(HardwareVideoSupported(vp9, 3840, 2160, 30) && HardwareVideoSupported(vp9, 3840, 2160, 0));
  CHECK(!HardwareVideoSupported(vp9, 3840, 2160, 50) && !HardwareVideoSupported(vp9, 3840, 2160, 60));
  CHECK(HardwareVideoSupported(vp9, 2560, 1440, 60) && HardwareVideoSupported(vp9, 1920, 1080, 60));
  CHECK(!HardwareVideoSupported(vp9, 7680, 4320, 24) && !HardwareVideoSupported(vp9, 99999, 0, 0));
  CHECK(!HardwareVideoSupported(vp9, 0, 99999, 0) && !HardwareVideoSupported(vp9, 0, 2160, 60));
  CHECK(HardwareVideoSupported(vp9, 0, 0, 60) && HardwareVideoSupported(vp9, 640, 0, 0));
  CHECK(HardwareVideoSupported(vp9, 1080, 1920, 60) && !HardwareVideoSupported(vp9, 2160, 3840, 30));
  CHECK(HardwareVideoSupported(h264, 1920, 1080, 60) && !HardwareVideoSupported(h264, 3840, 2160, 30));
  CHECK(!HardwareVideoSupported(kSbMediaVideoCodecAv1, 640, 360, 30));

  int width = 0, height = 0;
  CHECK(!WindowSize(&width, &height) && !WindowSetSize(3840, 2160));
  VideoSetDocked(true);  // The settings have other limits for handheld.
  const SbWindow window = SbWindowCreate(nullptr);
  CHECK(SbWindowIsValid(window) && WindowSize(&width, &height) && width == 1920 && height == 1080);
  // As YouTube asks, through the saved answers.
  const auto plays = [](const char* mime) { return SbMediaCanPlayMimeAndKeySystem(mime, "") == kSbMediaSupportTypeProbably; };
  const char* const large = "video/webm; codecs=\"vp9\"; width=3840; height=2160; framerate=30; bitrate=8000000";
  const char* const upright = "video/webm; codecs=\"vp9\"; width=1080; height=1920; framerate=60; bitrate=8000000";
  for (int i = 0; i < 2; ++i) {
    CHECK(!plays(large) && plays(upright));
    CHECK(WindowSetSize(3840, 2160) && !WindowSetSize(3840, 2160));
    CHECK(plays(large) && plays(upright));
    SbWindowSize size;
    CHECK(SbWindowGetSize(window, &size) && size.width == 3840 && size.height == 2160);
    CHECK(WindowSetSize(1920, 1080));
  }
  CHECK(SbWindowDestroy(window) && !WindowSize(&width, &height));
  printf("ok\n");
}
