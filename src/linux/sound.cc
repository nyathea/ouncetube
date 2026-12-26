#include "sound.h"

#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <mutex>
#include <vector>

#include "starboard/common/log.h"

namespace {
using Clock = std::chrono::steady_clock;
constexpr uint32_t kRate = 48000;
std::mutex& g_mutex = *new std::mutex;
FILE* g_file;
uint32_t g_frames, g_saved;
Clock::time_point g_begin;
int g_open;

void WriteHeader() {
  const uint32_t bytes = g_frames * 4, second = kRate * 4, riff = bytes + 36, format = 16;
  const uint16_t kind[] = {1, 2}, sizes[] = {4, 16};
  fseek(g_file, 0, SEEK_SET);
  fwrite("RIFF", 1, 4, g_file); fwrite(&riff, 4, 1, g_file); fwrite("WAVEfmt ", 1, 8, g_file);
  fwrite(&format, 4, 1, g_file); fwrite(kind, 2, 2, g_file); fwrite(&kRate, 4, 1, g_file);
  fwrite(&second, 4, 1, g_file); fwrite(sizes, 2, 2, g_file); fwrite("data", 1, 4, g_file);
  fwrite(&bytes, 4, 1, g_file);
  fseek(g_file, 0, SEEK_END);
  fflush(g_file);
}
}  // namespace

void FakeSound::Open() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (++g_open > 1) SB_LOG(ERROR) << "TWO SOUND OUTPUTS";
  const char* const path = getenv("COBALT_SOUND");
  if (!g_file && path && (g_file = fopen(path, "wb"))) {
    g_begin = Clock::now();
    WriteHeader();
  }
}

void FakeSound::Close() {
  std::lock_guard<std::mutex> lock(g_mutex);
  --g_open;
  ends_.clear();
  if (g_file) WriteHeader();
}

void FakeSound::Queue(const int16_t* samples, int frames) {
  std::lock_guard<std::mutex> lock(g_mutex);
  const Clock::time_point begin = std::max(last_, Clock::now());
  if (g_file) {
    const auto due = std::chrono::duration_cast<std::chrono::microseconds>(begin - g_begin).count() * kRate / 1'000'000;
    if (due > g_frames + kRate / 200) {
      const std::vector<int16_t> silence((due - g_frames) * 2);
      fwrite(silence.data(), 2, silence.size(), g_file);
      SB_LOG(INFO) << "Sound output: " << (due - g_frames) / 48 << " ms of nothing at " << g_frames / 48 << " ms";
      g_frames = static_cast<uint32_t>(due);
    }
    fwrite(samples, 4, static_cast<size_t>(frames), g_file);
    g_frames += static_cast<uint32_t>(frames);
    if (g_frames - g_saved > kRate / 4) WriteHeader(), g_saved = g_frames;
  }
  last_ = begin + std::chrono::nanoseconds(1'000'000'000LL * frames / kRate);
  ends_.push_back(last_);
}

int FakeSound::Finished() {
  int count = 0;
  for (const auto now = Clock::now(); !ends_.empty() && ends_.front() <= now; ++count) ends_.pop_front();
  return count;
}
