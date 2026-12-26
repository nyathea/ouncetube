// The streams that YouTube has for simple players (HLS): a list of what there
// is, then a list of the parts of one, some seconds each. The sound has parts of
// its own, so no video is fetched.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

struct HlsSound {
  std::string url;   // Of an HlsParts.
  float volume = 1;  // YouTube makes loud videos quieter.
};
// From the first list: the better one in the video's own language.
bool HlsChooseSound(const std::string& list, HlsSound* sound);

class HlsParts {
 public:
  // The list's text, in pieces as it comes: ten hours of video have 8 MB.
  void Add(const char* text, size_t size);
  bool Works() const { return !parts_.empty() && complete_; }
  bool Live() const { return !ended_; }
  bool Locked() const { return locked_; }  // Films.

  size_t size() const { return parts_.size(); }
  std::string Url(size_t index) const;
  int64_t StartMs(size_t index) const { return parts_[index].start_ms; }
  int64_t DurationMs() const { return parts_.empty() ? 0 : static_cast<int64_t>(end_ms_); }
  size_t Find(int64_t ms) const;
  // Of a live stream: one more, as the server names them. False: it cannot be told.
  bool AddNext();

 private:
  void Line(const std::string& line);
  void AddUrl(const std::string& url);

  // The addresses are long, and nearly the same: only what is not as in the
  // first one is kept.
  struct Part {
    int64_t start_ms;
    uint32_t other, other_size, same_before, same_after;
  };
  std::string first_, others_, line_;
  std::vector<Part> parts_;
  double end_ms_ = 0, next_ms_ = 0;
  bool complete_ = false, ended_ = false, locked_ = false;
};
