// What the drawing thread did since its last frame, for the "Late frame"
// lines in the log. Only that thread's own calls are counted.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct FrameTime {
  int64_t video;                     // Microseconds: the video picture's upload,
  int64_t images, shaders, draws;    // other textures, shader programs, draw calls,
  int64_t longest_draw, wait;        // and glFlush, glFinish and reading back.
  int64_t binds, other;              // eglMakeCurrent; small calls that may wait.
  int image_count, shader_count, draw_count, bind_count, saved_binds;
  size_t image_bytes;
};
extern thread_local FrameTime g_frame_time;

// Adds the time until the end of the scope.
class FrameTimer {
 public:
  explicit FrameTimer(int64_t* total);
  ~FrameTimer();
  int64_t Elapsed() const;

 private:
  int64_t* const total_;
  const int64_t start_;
};

void FrameTimeVideo();  // The frame has a new video picture.
// Around eglSwapBuffers.
void FrameTimeSwap();
void FrameTimeSwapped();
// The usual time between two frames while something moves, in ms, since the last
// call. 0 without any.
float FrameTimeUsual();
