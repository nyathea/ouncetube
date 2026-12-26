// A sound output that plays in real time, into the WAV file $COBALT_SOUND. What
// is not played in time is silence there. There should be only one at a time.
#pragma once
#include <stdint.h>

#include <chrono>
#include <deque>

class FakeSound {
 public:
  void Open();
  void Close();
  void Queue(const int16_t* samples, int frames);
  int Finished();  // How many, since this was asked last.
  bool Empty() const { return ends_.empty(); }
  std::chrono::steady_clock::time_point Next() const { return ends_.front(); }

 private:
  std::deque<std::chrono::steady_clock::time_point> ends_;
  std::chrono::steady_clock::time_point last_{};
};
