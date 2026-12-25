#include "frame_time.h"

#include <stdio.h>

#include <algorithm>
#include <vector>

#include "platform.h"
#include "starboard/common/log.h"
#include "starboard/common/time.h"

thread_local FrameTime g_frame_time;

namespace {
constexpr int64_t kIdle = 500000;  // Cobalt draws only when something changes.
constexpr int kMaxLines = 300;

thread_local int64_t t_swap, t_swapped, t_cpu, t_video;
thread_local int t_lines;
thread_local std::vector<int> t_periods;
}  // namespace

FrameTimer::FrameTimer(int64_t* total) : total_(total), start_(starboard::CurrentMonotonicTime()) {}
FrameTimer::~FrameTimer() { *total_ += Elapsed(); }
int64_t FrameTimer::Elapsed() const { return starboard::CurrentMonotonicTime() - start_; }

void FrameTimeVideo() { t_video = starboard::CurrentMonotonicTime(); }
void FrameTimeSwap() { t_swap = starboard::CurrentMonotonicTime(); }

void FrameTimeSwapped() {
  const int64_t now = starboard::CurrentMonotonicTime(), cpu = starboard::CurrentMonotonicThreadTime();
  const int64_t period = now - t_swapped;
  const FrameTime& f = g_frame_time;
  const int64_t late = 1'700'000 / PlatformRefreshRate();  // More than one refresh.
  if (t_swapped && period < 100000 && t_periods.size() < 1000) t_periods.push_back(static_cast<int>(period));
  if (t_swapped && period > late && period < kIdle && now - t_video < kIdle && t_lines < kMaxLines) {
    ++t_lines;
    char text[400];
    snprintf(text, sizeof(text),
             "Late frame: %.1f ms, of which running %.1f, swap %.1f, video %.1f, %d images %.1f (%.1f MB), "
             "%d shaders %.1f, %d draws %.1f (longest %.1f), waits %.1f, %d binds %.1f (%d saved), other %.1f",
             period / 1e3, (cpu - t_cpu) / 1e3, (now - t_swap) / 1e3, f.video / 1e3, f.image_count, f.images / 1e3,
             f.image_bytes / 1e6, f.shader_count, f.shaders / 1e3, f.draw_count, f.draws / 1e3, f.longest_draw / 1e3,
             f.wait / 1e3, f.bind_count, f.binds / 1e3, f.saved_binds, f.other / 1e3);
    SB_LOG(INFO) << text;
  }
  g_frame_time = {};
  t_swapped = now;
  t_cpu = cpu;
}

float FrameTimeUsual() {
  if (t_periods.empty()) return 0;
  const auto middle = t_periods.begin() + t_periods.size() / 2;
  std::nth_element(t_periods.begin(), middle, t_periods.end());
  const float usual = *middle / 1e3f;
  t_periods.clear();
  return usual;
}
