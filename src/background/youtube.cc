#include "youtube.h"

#include "json.h"
#include "platform.h"

struct Youtube::Client {
  const char* name;
  const char* version;
  const char* number;
  const char* user_agent;
};

const Youtube::Client Youtube::kWeb = {"WEB", "2.20261115.01.00", "1", "Mozilla/5.0"};
// The one that gets HLS, for the player that its system has.
const Youtube::Client Youtube::kPlayer = {
    "VISIONOS", "1.02", "101",
    "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/18.0 Safari/605.1.15"};

namespace {
constexpr char kVideoMask[] = "playabilityStatus(status,reason),videoDetails(title,author,lengthSeconds,isLive),streamingData.hlsManifestUrl";
constexpr char kPlaylistMask[] = "contents.twoColumnWatchNextResults.playlist.playlist.contents.playlistPanelVideoRenderer.videoId";
constexpr char kAfterMask[] =
    "contents.twoColumnWatchNextResults.autoplay.autoplay.sets.autoplayVideo.watchEndpoint.videoId,"
    "contents.twoColumnWatchNextResults.secondaryResults.secondaryResults.results.lockupViewModel(contentId,contentType)";
}  // namespace

std::string YoutubeUserAgent() { return Youtube::kPlayer.user_agent; }

static bool IsId(const std::string& id) {
  return id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") == std::string::npos;
}
bool YoutubeIsVideo(const std::string& id) { return id.size() == 11 && IsId(id); }
bool YoutubeIsPlaylist(const std::string& id) { return !id.empty() && id.size() <= 100 && IsId(id); }

void Youtube::SetLanguage(const std::string& language, const std::string& country) {
  constexpr char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-";
  if (!language.empty() && language.find_first_not_of(kLetters) == std::string::npos) language_ = language;
  if (!country.empty() && country.find_first_not_of(kLetters) == std::string::npos) country_ = country;
}

int Youtube::Post(const char* endpoint, const Client& client, const std::string& fields, const std::string& mask,
                  const Cancelled& cancelled, std::string* answer) {
  background::Request request;
  request.url = std::string("https://www.youtube.com/youtubei/v1/") + endpoint + "?prettyPrint=false";
  request.headers = {"Content-Type: application/json", std::string("User-Agent: ") + client.user_agent,
                     std::string("X-YouTube-Client-Name: ") + client.number, std::string("X-YouTube-Client-Version: ") + client.version,
                     "X-Goog-FieldMask: " + mask};
  request.body = std::string("{\"context\":{\"client\":{\"clientName\":\"") + client.name + "\",\"clientVersion\":\"" + client.version +
                 "\",\"hl\":\"" + language_ + "\",\"gl\":\"" + country_ + "\"";
  if (!visitor_.empty()) {
    request.headers.push_back("X-Goog-Visitor-Id: " + visitor_);
    request.body += ",\"visitorData\":\"" + visitor_ + "\"";
  }
  request.body += "}},\"contentCheckOk\":true,\"racyCheckOk\":true" + fields + "}";
  answer->clear();
  const int status = background::Fetch(request, [&](const char* data, size_t size) { answer->append(data, size); }, cancelled);
  if (status != 200 && !cancelled()) background::Log("YouTube: %s as %s: HTTP %d", endpoint, client.name, status);
  return status;
}

void Youtube::Visitor(const Cancelled& cancelled) {
  if (!visitor_.empty()) return;
  std::string answer;
  if (Post("visitor_id", kWeb, "", "responseContext.visitorData", cancelled, &answer) != 200) return;
  const std::string visitor = Json::Parse(answer)["responseContext"]["visitorData"].Text();
  // It goes into JSON and into a header.
  if (visitor.find_first_of("\"\\\r\n") == std::string::npos) visitor_ = visitor;
}

YoutubeResult Youtube::Video(const std::string& id, const Cancelled& cancelled, YoutubeVideo* video, std::string* reason) {
  Visitor(cancelled);
  std::string answer;
  int status = Post("player", kPlayer, ",\"videoId\":\"" + id + "\"", kVideoMask, cancelled, &answer);
  if (!status) return YoutubeResult::kNoConnection;
  const Json json = Json::Parse(answer);
  const Json& details = json["videoDetails"];
  const std::string &playable = json["playabilityStatus"]["status"].Text(), &list_url = json["streamingData"]["hlsManifestUrl"].Text();
  if (playable != "OK" || list_url.empty()) {
    background::Log("YouTube: %s, %s", playable.empty() ? "no answer" : playable.c_str(), list_url.empty() ? "no HLS" : "HLS");
    visitor_.clear();  // Another one may help the next time.
    *reason = json["playabilityStatus"]["reason"].Text();
    if (reason->empty()) *reason = "YouTube does not play this outside of its own apps";
    return YoutubeResult::kRefused;
  }
  video->title = details["title"].Text();
  video->author = details["author"].Text();
  video->live = details["isLive"].True();
  background::Request request;
  request.headers = {std::string("User-Agent: ") + kPlayer.user_agent};
  request.url = list_url;
  answer.clear();
  status = background::Fetch(request, [&](const char* data, size_t size) { answer.append(data, size); }, cancelled);
  HlsSound sound;
  if (status != 200 || !HlsChooseSound(answer, &sound)) {
    if (!cancelled()) background::Log("YouTube: list of streams: HTTP %d, %d bytes", status, static_cast<int>(answer.size()));
    if (status != 200) return YoutubeResult::kNoConnection;
    *reason = "YouTube has no sound for this video";
    return YoutubeResult::kRefused;
  }
  request.url = sound.url;
  size_t received = 0;
  status = background::Fetch(request, [&](const char* data, size_t size) { received += size; video->sound.Add(data, size); }, cancelled);
  if (status != 200 || !video->sound.Works()) {
    if (!cancelled()) background::Log("YouTube: list of parts: HTTP %d, %d bytes", status, static_cast<int>(received));
    return YoutubeResult::kNoConnection;
  }
  if (video->sound.Locked()) {
    background::Log("YouTube: the sound is encrypted");
    *reason = "This video only plays in OunceTube";
    return YoutubeResult::kRefused;
  }
  video->volume = sound.volume;
  video->duration_ms = video->live ? 0 : video->sound.DurationMs();
  background::Log("YouTube: %d parts, %lld s%s, volume %d%%", static_cast<int>(video->sound.size()),
                  static_cast<long long>(video->sound.DurationMs() / 1000), video->live ? ", live" : "", static_cast<int>(video->volume * 100));
  return YoutubeResult::kOk;
}

YoutubeResult Youtube::Playlist(const std::string& id, const std::string& playlist, const Cancelled& cancelled, std::vector<std::string>* videos) {
  Visitor(cancelled);
  std::string answer;
  if (!Post("next", kWeb, ",\"videoId\":\"" + id + "\",\"playlistId\":\"" + playlist + "\"", kPlaylistMask, cancelled, &answer)) return YoutubeResult::kNoConnection;
  const Json json = Json::Parse(answer);
  const Json& contents = json["contents"]["twoColumnWatchNextResults"]["playlist"]["playlist"]["contents"];
  for (size_t i = 0; i < contents.size(); ++i) {
    const std::string& other = contents[i]["playlistPanelVideoRenderer"]["videoId"].Text();
    if (YoutubeIsVideo(other)) videos->push_back(other);
  }
  return videos->empty() ? YoutubeResult::kRefused : YoutubeResult::kOk;
}

YoutubeResult Youtube::After(const std::string& id, const Cancelled& cancelled, std::vector<std::string>* videos) {
  Visitor(cancelled);
  std::string answer;
  const int status = Post("next", kWeb, ",\"videoId\":\"" + id + "\"", kAfterMask, cancelled, &answer);
  if (!status) return YoutubeResult::kNoConnection;
  const Json json = Json::Parse(answer);
  const Json& results = json["contents"]["twoColumnWatchNextResults"];
  const auto add = [&](const std::string& other) {
    if (YoutubeIsVideo(other)) videos->push_back(other);
  };
  add(results["autoplay"]["autoplay"]["sets"][size_t{0}]["autoplayVideo"]["watchEndpoint"]["videoId"].Text());
  const Json& others = results["secondaryResults"]["secondaryResults"]["results"];
  for (size_t i = 0; i < others.size(); ++i)
    if (others[i]["lockupViewModel"]["contentType"].Text() == "LOCKUP_CONTENT_TYPE_VIDEO") add(others[i]["lockupViewModel"]["contentId"].Text());
  return videos->empty() ? YoutubeResult::kRefused : YoutubeResult::kOk;
}
