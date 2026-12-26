#include "hls.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

namespace {
// Of a line like #EXT-X-MEDIA:URI="…",TYPE=AUDIO
std::string Attribute(const std::string& line, const char* name) {
  const std::string start = std::string(name) + "=";
  for (size_t at = line.find(':'); at != std::string::npos;) {
    ++at;
    const size_t equals = line.find('=', at);
    if (equals == std::string::npos) break;
    const bool quoted = line[equals + 1] == '"';
    const size_t from = equals + 1 + quoted;
    const size_t to = std::min(line.find(quoted ? '"' : ',', from), line.size());
    if (line.compare(at, start.size(), start) == 0) return line.substr(from, to - from);
    at = line.find(',', to);
  }
  return "";
}

bool Https(const std::string& url) { return url.compare(0, 8, "https://") == 0; }
}  // namespace

bool HlsChooseSound(const std::string& list, HlsSound* sound) {
  int best = 0;
  for (size_t at = 0; at < list.size();) {
    const size_t end = std::min(list.find('\n', at), list.size());
    const std::string line = list.substr(at, end - at);
    at = end + 1;
    if (line.compare(0, 13, "#EXT-X-MEDIA:") || Attribute(line, "TYPE") != "AUDIO") continue;
    const std::string url = Attribute(line, "URI"), loudness = Attribute(line, "YT-EXT-ABSOLUTE-LOUDNESS");
    if (!Https(url)) continue;
    int rank = 1;
    if (Attribute(line, "GROUP-ID") == "234") rank += 1;  // 128 kbit/s, the other has 48.
    // "original", in base64. Those with one language have DEFAULT=YES instead.
    if (Attribute(line, "YT-EXT-XTAGS").find("vcmlnaW5hb") != std::string::npos) rank += 4;
    if (Attribute(line, "DEFAULT") == "YES") rank += 2;
    if (rank <= best) continue;
    best = rank;
    sound->url = url;
    const double louder = loudness.empty() ? 0 : atof(loudness.c_str()) + 14;
    sound->volume = louder > 0 ? static_cast<float>(pow(10, -louder / 20)) : 1;
  }
  return best > 0;
}

void HlsParts::Add(const char* text, size_t size) {
  const char* const end = text + size;
  while (text < end) {
    const char* const stop = static_cast<const char*>(memchr(text, '\n', end - text));
    line_.append(text, stop ? stop : end);
    if (!stop) return;
    if (!line_.empty() && line_.back() == '\r') line_.pop_back();
    Line(line_);
    line_.clear();
    text = stop + 1;
  }
}

void HlsParts::Line(const std::string& line) {
  if (line == "#EXTM3U") complete_ = true;
  if (line == "#EXT-X-ENDLIST") ended_ = true;
  if (line.compare(0, 11, "#EXT-X-KEY:") == 0 && Attribute(line, "METHOD") != "NONE") locked_ = true;
  if (line.compare(0, 8, "#EXTINF:") == 0) next_ms_ = atof(line.c_str() + 8) * 1000;
  if (Https(line)) AddUrl(line);
}

void HlsParts::AddUrl(const std::string& url) {
  if (parts_.empty()) first_ = url;
  const size_t shorter = std::min(first_.size(), url.size());
  size_t before = 0, after = 0;
  while (before < shorter && first_[before] == url[before]) ++before;
  while (after < shorter - before && first_[first_.size() - 1 - after] == url[url.size() - 1 - after]) ++after;
  Part part = {static_cast<int64_t>(end_ms_), static_cast<uint32_t>(others_.size()), static_cast<uint32_t>(url.size() - before - after),
               static_cast<uint32_t>(before), static_cast<uint32_t>(after)};
  others_.append(url, before, part.other_size);
  parts_.push_back(part);
  end_ms_ += next_ms_;
}

std::string HlsParts::Url(size_t index) const {
  const Part& part = parts_[index];
  return first_.substr(0, part.same_before) + others_.substr(part.other, part.other_size) + first_.substr(first_.size() - part.same_after);
}

size_t HlsParts::Find(int64_t ms) const {
  const auto after = std::upper_bound(parts_.begin(), parts_.end(), ms, [](int64_t time, const Part& part) { return time < part.start_ms; });
  return after == parts_.begin() ? 0 : after - parts_.begin() - 1;
}

bool HlsParts::AddNext() {
  if (parts_.empty()) return false;
  std::string url = Url(parts_.size() - 1);
  const size_t at = url.rfind("/sq/");
  if (at == std::string::npos) return false;
  const size_t from = at + 4, to = std::min(url.find('/', from), url.size());
  const long long number = atoll(url.substr(from, to - from).c_str());
  if (number <= 0) return false;
  url.replace(from, to - from, std::to_string(number + 1));
  AddUrl(url);
  return true;
}
