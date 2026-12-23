// The microphone through audin. The console can have several; one that gives
// nothing at all, as a headset that is not there, makes room for the next.
#include <string.h>
#include <switch.h>

#include <algorithm>
#include <mutex>

#include "platform_media.h"
#include "starboard/common/log.h"

namespace {
constexpr int kBuffers = 8;  // Of 21 ms with two channels. Cobalt asks 60 times a second.
constexpr u32 kMostDevices = 8;
constexpr size_t kNameSize = 0x100;
alignas(0x1000) int16_t g_samples[kBuffers][0x1000 / sizeof(int16_t)];
AudioInBuffer g_buffers[kBuffers];
std::mutex g_mutex;
bool g_open, g_listed, g_works;
u32 g_device, g_devices, g_channels;
bool g_heard;                // Anything but zeros since it opened.
AudioInBuffer* g_released;   // Being read.
size_t g_read;               // Frames of it.

bool Check(const char* what, Result rc) {
  if (R_FAILED(rc)) SB_LOG(ERROR) << "Microphone: " << what << ": " << 2000 + R_MODULE(rc) << "-" << R_DESCRIPTION(rc);
  return R_SUCCEEDED(rc);
}

bool Append(AudioInBuffer* buffer) {
  armDCacheFlush(buffer->buffer, buffer->buffer_size);
  return Check("append", audinAppendAudioInBuffer(buffer));
}

void Close() {
  if (!g_open) return;
  audinStopAudioIn();
  audinExit();
  g_open = false;
  if (!g_heard && g_devices > 1) g_device = (g_device + 1) % g_devices;
}

bool Open() {
  Close();
  // This opens the default microphone.
  if (!Check("audin", audinInitialize())) return false;
  g_open = true;
  g_heard = false;
  g_released = nullptr;
  u32 channels = audinGetChannelCount(), rate = audinGetSampleRate();
  PcmFormat format = audinGetPcmFormat();
  static char names[kMostDevices][kNameSize];
  u32 count = 0;
  memset(names, 0, sizeof(names));
  if (Check("list", audinListAudioIns(names[0], kMostDevices, &count))) {
    g_devices = std::min(count, kMostDevices);
    for (u32 i = 0; i < g_devices; ++i) {
      names[i][kNameSize - 1] = 0;
      if (!g_listed) SB_LOG(INFO) << "Microphone " << i << ": " << names[i];
    }
    g_listed = true;
  }
  if (g_device < g_devices) {
    char out[kNameSize] = {};
    AudioInState state;
    serviceClose(audinGetServiceSession_AudioIn());
    if (!Check("open", audinOpenAudioIn(names[g_device], out, kAudioRate, 0x20000, &rate, &channels, &format, &state))) {
      g_device = (g_device + 1) % g_devices;
      return false;
    }
  }
  g_channels = channels;
  SB_LOG(INFO) << "Microphone " << g_device << " opened: " << rate << " Hz, " << channels << " channels, format " << format;
  if (rate != kAudioRate || !channels || channels > 8 || format != PcmFormat_Int16) return false;
  for (int i = 0; i < kBuffers; ++i) {
    g_buffers[i] = {nullptr, g_samples[i], sizeof(g_samples[i]), sizeof(g_samples[i]), 0};
    if (!Append(&g_buffers[i])) return false;
  }
  return Check("start", audinStartAudioIn());
}
}  // namespace

bool PlatformMicrophoneAvailable() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_works) return true;
  g_works = Open();
  g_heard = true;  // It was too short to tell.
  Close();
  return g_works;
}

bool PlatformMicrophoneOpen() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (Open()) return true;
  g_heard = true;
  Close();
  return false;
}

void PlatformMicrophoneClose() {
  std::lock_guard<std::mutex> lock(g_mutex);
  Close();
}

int PlatformMicrophoneRead(int16_t* samples, int most) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_open) return -1;
  int count = 0;
  while (count < most) {
    if (!g_released) {
      u32 released = 0;
      if (!Check("read", audinGetReleasedAudioInBuffer(&g_released, &released))) return -1;
      if (!released || !g_released) {
        g_released = nullptr;
        break;
      }
      armDCacheFlush(g_released->buffer, g_released->buffer_size);
      g_read = 0;
    }
    const size_t frames = std::min(g_released->data_size, g_released->buffer_size) / sizeof(int16_t) / g_channels;
    const int16_t* const from = static_cast<const int16_t*>(g_released->buffer);
    for (; count < most && g_read < frames; ++g_read, ++count) {
      int sum = 0;
      for (u32 c = 0; c < g_channels; ++c) sum += from[g_read * g_channels + c];
      samples[count] = static_cast<int16_t>(sum / static_cast<int>(g_channels));
      g_heard |= sum != 0;
    }
    if (g_read >= frames) {
      AudioInBuffer* const done = g_released;
      g_released = nullptr;
      done->data_size = done->buffer_size;
      if (!Append(done)) return -1;
    }
  }
  return count;
}
