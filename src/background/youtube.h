// Asks YouTube, as somebody who is not signed in, for a video's sound and for
// what comes after it.
//
// The addresses of whole files that YouTube also sends give no more than about
// a minute of most videos to an app like this one, so they are of no use.
#pragma once
#include <stdint.h>

#include <functional>
#include <string>
#include <vector>

#include "hls.h"

struct YoutubeVideo {
  std::string title, author;
  int64_t duration_ms = 0;
  bool live = false;
  HlsParts sound;
  float volume = 1;
};

enum class YoutubeResult { kOk, kNoConnection, kRefused };

class Youtube {
 public:
  using Cancelled = std::function<bool()>;
  void SetLanguage(const std::string& language, const std::string& country);
  // `reason` is for the user, when it is refused.
  YoutubeResult Video(const std::string& id, const Cancelled& cancelled, YoutubeVideo* video, std::string* reason);
  // The videos around this one in a playlist.
  YoutubeResult Playlist(const std::string& id, const std::string& playlist, const Cancelled& cancelled, std::vector<std::string>* videos);
  // Videos that YouTube would play after this one, the best first.
  YoutubeResult After(const std::string& id, const Cancelled& cancelled, std::vector<std::string>* videos);

 private:
  friend std::string YoutubeUserAgent();
  struct Client;
  int Post(const char* endpoint, const Client& client, const std::string& fields, const std::string& mask,
           const Cancelled& cancelled, std::string* answer);
  void Visitor(const Cancelled& cancelled);

  static const Client kWeb, kPlayer;
  std::string language_ = "en", country_ = "US";
  std::string visitor_;  // Without it YouTube asks some for a sign-in.
};

bool YoutubeIsVideo(const std::string& id);  // As IDs look.
bool YoutubeIsPlaylist(const std::string& id);
std::string YoutubeUserAgent();  // For the parts of the sound.
