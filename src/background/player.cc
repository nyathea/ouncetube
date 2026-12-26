#include "player.h"

#include <string.h>

#include <algorithm>
#include <cmath>
#include <thread>

#include "aac.h"
#include "platform.h"

using background::Log;
using std::chrono::milliseconds;
using std::chrono::seconds;

namespace {
// Of some 5 seconds and 90 KB each.
constexpr size_t kEnough = 3, kAhead = 12, kLiveBehind = 3;
constexpr int64_t kWarmUpMs = 100;         // What the decoder needs before it sounds right.
constexpr int kFailures = 10;              // About two minutes.
constexpr int kDamaged = 50;               // Frames.
constexpr auto kForget = std::chrono::minutes(60);
constexpr size_t kTextLimit = 4096, kPictureLimit = 256 << 10;
constexpr int64_t kAgainMs = 5000;         // Later than this, "previous" starts the video again.
constexpr auto kActionTime = seconds(3);   // The app takes it by then, or it does not run.
// The app's sound comes every 20 ms. After this long without, and with this little left, the console has suspended it.
constexpr auto kStandsStill = milliseconds(45);
constexpr double kLittle = 45;
constexpr double kJoining = 60;            // Then the app gets past what is queued, as it is at most five periods ahead.
constexpr int kFirstFrames = 1024;         // Not more, so that it starts at once.
constexpr size_t kAppPeriods = 5;
constexpr int kFadeIn = background::kRate;  // After sleep.
// The sound in the app is another file, where all is this much earlier: YouTube's
// AAC begins with one frame of nothing.
constexpr double kPrimingMs = 1024 * 1000.0 / 48000;

template <typename T>
bool Take(const void* input, size_t size, T* out) {
  if (!input || size < sizeof(T)) return false;
  memcpy(out, input, sizeof(T));
  return true;
}

std::vector<std::string> Split(const std::string& text) {
  std::vector<std::string> parts;
  for (size_t at = 0; at < text.size();) {
    const size_t comma = std::min(text.find(',', at), text.size());
    parts.push_back(text.substr(at, comma - at));
    at = comma + 1;
  }
  return parts;
}
}  // namespace

bool Player::Command(uint32_t command, const void* input, size_t input_size, void* output, size_t* output_size) {
  Lock lock(mutex_);
  *output_size = 0;
  switch (command) {
    case kBackgroundState:
    case kBackgroundControl: {
      BackgroundControl control;
      if (command == kBackgroundControl && !Take(input, input_size, &control)) return false;
      const BackgroundState state = State();
      memcpy(output, &state, sizeof(state));
      *output_size = sizeof(state);
      if (command == kBackgroundControl) Control(control);
      return true;
    }
    case kBackgroundRead: {
      BackgroundRange range;
      if (!Take(input, input_size, &range) || range.text >= kTexts) return false;
      const std::string& text = texts_[range.text];
      if (range.offset >= text.size()) return true;
      *output_size = std::min<size_t>(text.size() - range.offset, 64);
      memcpy(output, text.data() + range.offset, *output_size);
      return true;
    }
    case kBackgroundWrite: {
      BackgroundPart part;
      if (!Take(input, input_size, &part) || part.text >= kTexts || part.size > sizeof(part.data)) return false;
      std::string& text = sent_[part.text];
      if (!part.offset) text.clear();
      if (part.offset != text.size() || text.size() + part.size > kTextLimit) return false;
      text.append(part.data, part.size);
      return true;
    }
    case kBackgroundApp: {
      BackgroundApp app;
      if (!Take(input, input_size, &app)) return false;
      App(app);
      const BackgroundState state = State();
      memcpy(output, &state, sizeof(state));
      *output_size = sizeof(state);
      return true;
    }
    case kBackgroundAction: {
      app_seen_ = Clock::now();
      if (Clock::now() - app_action_time_ > kActionTime) app_action_ = {};
      if (Moved()) app_action_ = {kActionMoved, 0};
      memcpy(output, &app_action_, sizeof(app_action_));
      *output_size = sizeof(app_action_);
      app_action_ = {};
      return true;
    }
    default: return false;
  }
}

// Its messages come once a second.
int64_t Player::AppPosition(int64_t most) const {
  const int64_t since = paused_ ? 0 : std::max<int64_t>(std::chrono::duration_cast<milliseconds>(Clock::now() - app_time_).count(), 0);
  const int64_t position = position_ms_ + std::min(since, most);
  return duration_ms_ ? std::min(position, std::max(duration_ms_, position_ms_)) : position;
}

int64_t Player::Position() const {
  if (phase_ == kApp) return AppPosition(2000);
  if (phase_ != kOn || paused_ || written_ms_ < 0 || video_.live) return position_ms_;
  return std::max(from_ms_, static_cast<int64_t>(written_ms_ - QueuedMs()));
}

BackgroundState Player::State() const {
  BackgroundState state = {};
  state.version = kBackgroundVersion;
  state.mode = phase_ == kIdle ? kModeIdle : phase_ == kApp ? kModeApp : phase_ == kFailed ? kModeFailed
             : paused_ ? kModePaused : sounding_ ? kModePlaying : kModeLoading;
  state.repeat = repeat_;
  state.has_list = has_list_;
  state.paused = paused_;
  state.live = have_sound_ && video_.live;
  state.went_on_ms = static_cast<uint32_t>(went_on_ms_);
  state.position_ms = static_cast<uint32_t>(Position());
  state.duration_ms = static_cast<uint32_t>(duration_ms_);
  state.change = change_;
  for (uint32_t i = 0; i < kTexts; ++i) state.sizes[i] = static_cast<uint32_t>(texts_[i].size());
  return state;
}

void Player::SetText(BackgroundText text, const std::string& value) {
  if (texts_[text] == value) return;
  texts_[text] = value;
  ++change_;
}

void Player::App(const BackgroundApp& app) {
  process_ = app.process;
  app_left_ = app.left;
  app_gone_ = false;
  app_seen_ = Clock::now();
  if (const uint64_t application = background::Application()) application_ = application;
  // It was suspended, and does not know yet that this has the video.
  if (phase_ == kOn || phase_ == kFailed) return;
  if (app.changed && app.watching && YoutubeIsVideo(sent_[kTextVideo])) {
    if (phase_ != kApp || sent_[kTextVideo] != texts_[kTextVideo]) {
      Clear();
      app_since_ = Clock::now();
    }
    phase_ = kApp;
    for (BackgroundText text : {kTextVideo, kTextTitle, kTextAuthor, kTextLanguage}) SetText(text, sent_[text]);
    if (!YoutubeIsPlaylist(sent_[kTextPlaylist])) sent_[kTextPlaylist].clear();
    if (sent_[kTextPlaylist] != texts_[kTextPlaylist]) playlist_asked_ = false;
    SetText(kTextPlaylist, sent_[kTextPlaylist]);
    list_.clear();
    for (const std::string& id : Split(sent_[kTextList]))
      if (YoutubeIsVideo(id)) list_.push_back(id);
    at_ = app.list_index;
    has_list_ = app.whole_list && list_.size() > 1;
    if (at_ >= list_.size() || list_[at_] != texts_[kTextVideo]) {
      const auto here = std::find(list_.begin(), list_.end(), texts_[kTextVideo]);
      if (here == list_.end()) {
        list_ = {texts_[kTextVideo]};
        has_list_ = false;
      }
      at_ = std::find(list_.begin(), list_.end(), texts_[kTextVideo]) - list_.begin();
    }
    has_list_ = has_list_ || WantsPlaylist();
    if (!has_list_ && repeat_ == kRepeatAll) repeat_ = kRepeatOff;
  }
  if (phase_ == kApp && !app.watching) Clear();
  if (phase_ != kApp) return;
  position_ms_ = app.position_ms;
  duration_ms_ = app.duration_ms;
  paused_ = !app.playing;
  app_time_ = Clock::now();
  if (app.left) return GoOn("The app has closed", true);
  // The sound from where the app is, as it may stop at any time.
  if (have_sound_ && !video_.live) StartParts(video_.sound.Find(position_ms_ - kWarmUpMs));
  changed_.notify_all();
}

// Keeps those that are there, also the one that is on its way.
void Player::StartParts(size_t index) {
  while (!parts_.empty() && parts_.front().index < index) parts_.pop_front();
  if ((parts_.empty() ? next_part_ : parts_.front().index) == index) return;
  parts_.clear();
  next_part_ = index;
  ++part_count_;
}

// The app does not play it any more, and what it has queued is heard first.
void Player::GoOn(const char* why, bool ended) {
  const int64_t position = AppPosition(1500);
  const double queued = QueuedMs();
  Log("%s at %.2f of %lld s, %s, %s, %d parts, %.0f ms queued", why, static_cast<double>(position) / 1000, static_cast<long long>(duration_ms_ / 1000),
      paused_ ? "paused" : "playing", !have_sound_ ? "no list" : sound_open_ ? "ready" : "sound output not open", static_cast<int>(parts_.size()), queued);
  phase_ = kOn;
  went_on_ = ended ? Clock::time_point{} : Clock::now();
  app_streams_ = false;
  failures_ = 0;
  retry_at_ = {};
  if (prepare_failed_ || (have_sound_ && video_.live)) DropSound();
  Seek(position + (paused_ ? 0 : static_cast<int64_t>(queued)));
  went_on_ms_ = position_ms_;
  // Taking the sound output just after an application has ended can hang the
  // whole console. SW2Tide found this, and that three seconds are enough. But
  // mostly it is open: the app's sound came through it.
  sound_after_ = sound_open_ || !ended ? Clock::time_point{} : Clock::now() + milliseconds(start_delay_ms_);
  changed_.notify_all();
}

// What this has fetched stays, for the next time.
void Player::GiveBack(const char* why) {
  position_ms_ = join_at_ >= 0 ? static_cast<int64_t>(join_at_) : Position();
  Log("%s at %.2f s", why, static_cast<double>(position_ms_) / 1000);
  app_time_ = Clock::now() + milliseconds(static_cast<int64_t>(QueuedMs()));
  app_since_ = app_seen_ = Clock::now();
  went_on_ = hold_until_ = app_wait_ = {};
  join_at_ = -1;
  phase_ = kApp;
  paused_ = sounding_ = advancing_ = app_left_ = app_gone_ = false;
  used_ = 0;
  used_ms_ = 0;
  written_ms_ = -1;
  ++seek_count_;
  if (have_sound_ && video_.live) DropSound();
  changed_.notify_all();
}

void Player::Clear() {
  DropSound();
  phase_ = kIdle;
  idle_since_ = Clock::now();
  for (uint32_t i = 0; i < kTexts; ++i)
    if (i != kTextLanguage) SetText(static_cast<BackgroundText>(i), "");
  list_.clear();
  after_.clear();
  hold_until_ = app_wait_ = {};
  has_list_ = paused_ = advancing_ = after_asked_ = picture_asked_ = playlist_asked_ = by_itself_ = false;
  position_ms_ = duration_ms_ = 0;
  EndSkips();
  at_ = skipped_ = 0;
  join_at_ = -1;
  app_action_ = {};
}

void Player::DropSound() {
  ++video_count_;
  have_sound_ = sounding_ = prepare_failed_ = false;
  parts_.clear();
  video_ = YoutubeVideo();
  if (texts_[kTextPicture].empty()) picture_asked_ = false;
  failures_ = 0;
  retry_at_ = {};
  changed_.notify_all();
}

void Player::Open(size_t index, bool by_itself) {
  DropSound();
  at_ = index;
  // Nobody goes back this far.
  if (!has_list_ && list_.size() > 200) {
    list_.erase(list_.begin(), list_.begin() + 100);
    at_ -= 100;
  }
  for (BackgroundText text : {kTextTitle, kTextAuthor, kTextPicture, kTextError}) SetText(text, "");
  SetText(kTextVideo, list_[at_]);
  after_.clear();
  after_asked_ = picture_asked_ = advancing_ = paused_ = false;
  by_itself_ = by_itself;
  position_ms_ = duration_ms_ = from_ms_ = 0;
  EndSkips();
  written_ms_ = join_at_ = -1;
  if (!by_itself) FlushSound();
  phase_ = kOn;
}

void Player::Seek(int64_t ms) {
  if (have_sound_ && video_.live) return;
  if (duration_ms_) ms = std::min(ms, duration_ms_);
  position_ms_ = from_ms_ = std::max<int64_t>(ms, 0);
  EndSkips();
  written_ms_ = join_at_ = -1;
  sounding_ = false;
  if (have_sound_) {
    StartParts(video_.sound.Find(position_ms_ - kWarmUpMs));
    used_ = 0;
    used_ms_ = 0;
  }
  ++seek_count_;
  changed_.notify_all();
}

// The next one is in the list, or YouTube says what it is.
void Player::Advance(bool by_itself) {
  if (at_ + 1 < list_.size()) return Open(at_ + 1, by_itself);
  if (repeat_ == kRepeatAll && has_list_ && !WantsPlaylist()) return Open(0, by_itself);
  for (const std::string& id : after_) {
    if (std::find(list_.begin(), list_.end(), id) != list_.end()) continue;
    list_.push_back(id);
    return Open(list_.size() - 1, by_itself);
  }
  if (!after_asked_ || WantsPlaylist()) {
    advancing_ = true;
    by_itself_ = by_itself;
    sounding_ = false;
    changed_.notify_all();
    return;
  }
  advancing_ = false;
  if (by_itself) {
    paused_ = true;
    Seek(0);
  }
}

void Player::Control(const BackgroundControl& control) {
  if (control.action == kActionStop) {
    if (phase_ != kIdle) Log("Stopped at %lld s", static_cast<long long>(Position() / 1000));
    if (phase_ == kOn) FlushSound();
    return Clear();
  }
  if (control.action == kActionHold) {
    app_left_ = false;
    app_seen_ = Clock::now();
    hold_until_ = Clock::now() + seconds(60);
    return;
  }
  if (control.action == kActionJoin) {
    if (phase_ == kIdle || phase_ == kApp) return;
    const uint32_t at = control.value == kJoinWhereItWas ? static_cast<uint32_t>(went_on_ms_) : control.value;
    const double ahead = at - (written_ms_ < 0 ? 0 : written_ms_);
    app_left_ = false;
    join_at_ = at;
    if (phase_ != kOn || paused_ || !sound_open_ || written_ms_ < 0 || std::abs(ahead) > 3000) return GiveBack("Joined at once");
    Log("The app joins at %.2f s, %.0f ms after what is queued", at / 1000.0, ahead);
    join_until_ = Clock::now() + seconds(5);
    join_offer_ = {};
    app_skips_ = false;
    changed_.notify_all();
    return;
  }
  if (control.action == kActionRepeat && control.value <= kRepeatAll) repeat_ = control.value == kRepeatAll && !has_list_ ? +kRepeatOff : control.value;
  if (phase_ == kApp && Clock::now() - app_seen_ > seconds(2)) {  // It is suspended, and was paused.
    paused_ = true;
    GoOn("The app is suspended", false);
  }
  if (phase_ == kApp) {
    app_action_ = control;
    app_action_time_ = Clock::now();
    if (control.action == kActionToggle) app_action_.action = paused_ ? kActionPlay : kActionPause;
    if (control.action == kActionRepeat) app_action_.value = repeat_;
    // Shown at once. The app's next message has what is true.
    position_ms_ = control.action == kActionSeek ? control.value : AppPosition(1000);
    app_time_ = Clock::now();
    if (app_action_.action == kActionPlay || app_action_.action == kActionPause) paused_ = app_action_.action == kActionPause;
    return;
  }
  if (control.action == kActionRepeat) return;
  if (phase_ != kOn && phase_ != kFailed) return;
  const bool play = control.action == kActionPlay || (control.action == kActionToggle && (paused_ || phase_ == kFailed));
  switch (control.action) {
    case kActionToggle:
    case kActionPlay:
    case kActionPause:
      if (play && phase_ == kFailed) {
        phase_ = kOn;
        DropSound();
        SetText(kTextError, "");
      }
      // Go on with what is live now.
      if (play && paused_ && have_sound_ && video_.live && Clock::now() - paused_since_ > seconds(20)) DropSound();
      if (!play && !paused_) {
        Seek(written_ms_ < 0 || video_.live ? Position() : std::llround(written_ms_));  // What is queued is still heard.
      }
      paused_ = !play;
      skipped_ = 0;
      break;
    case kActionNext:
      skipped_ = 0;
      phase_ = kOn;
      paused_ = false;
      Advance(false);
      break;
    case kActionPrevious:
      skipped_ = 0;
      if (Position() > kAgainMs || !at_) {
        Seek(0);
        FlushSound();
      } else {
        Open(at_ - 1, false);
      }
      break;
    case kActionSeek:
      Seek(control.value);
      FlushSound();
      break;
    default: break;
  }
  changed_.notify_all();
}

void Player::Fail(const std::string& reason, bool only_this) {
  Log("Failed: %s", reason.c_str());
  DropSound();
  if (phase_ == kApp) {  // The app plays it. Once that is closed, this tries again.
    prepare_failed_ = true;
    return;
  }
  if (only_this && by_itself_ && ++skipped_ <= 5) return Advance(true);
  SetText(kTextError, reason);
  advancing_ = false;
  phase_ = kFailed;
}

void Player::Retry(const char* what) {
  ++failures_;
  Log("%s: no connection, %d", what, failures_);
  if (failures_ >= kFailures) return Fail("No internet connection", false);
  retry_at_ = Clock::now() + seconds(std::min(1 << failures_, 15));
}

bool Player::Tick() {
  const uint64_t application = background::Application();
  Lock lock(mutex_);
  const auto now = Clock::now();
  if (application != last_application_) Log("Runs now: %s", !application ? "no application" : application == application_ || !application_ ? "an application" : "another application");
  last_application_ = application;
  // Another application may be there already. The Album's homebrew menu is none.
  if (!app_gone_) app_gone_ = app_left_ || (application_ ? application != application_ : !application && now - app_seen_ > (phase_ == kApp ? seconds(3) : seconds(600)));
  if (app_gone_) {
    application_ = 0;
    app_streams_ = false;
    app_wait_ = {};
  } else {
    idle_since_ = now;
  }
  if (phase_ == kApp && app_gone_) GoOn("The app is gone", true);
  // Nobody comes back to this.
  if (phase_ == kFailed || (phase_ == kOn && paused_)) {
    if (now - paused_since_ > kForget) Clear();
  } else {
    paused_since_ = now;
  }
  return phase_ != kIdle || now - idle_since_ < seconds(process_ ? 5 : 60);
}

void Player::End() {
  end_ = true;
  Lock lock(mutex_);
  changed_.notify_all();
}

void Player::RunNetwork() {
  Lock lock(mutex_);
  while (!end_) {
    const auto now = Clock::now();
    const size_t ahead = parts_.size();
    const bool more = have_sound_ && (video_.live || next_part_ < video_.sound.size());
    const bool wait = now < retry_at_ || asleep_, wants_sound = WantsSound(), prepares = Prepares();
    const bool wants_parts = wants_sound || (prepares && !video_.live);
    if (wait) {
    } else if ((wants_sound || prepares) && !have_sound_ && !advancing_) {
      FetchVideo(&lock);
      continue;
    } else if (wants_parts && more && ahead < kEnough) {
      FetchPart(&lock);
      continue;
    } else if (phase_ != kIdle && !picture_asked_) {
      FetchPicture(&lock);
      continue;
    } else if (phase_ == kOn && WantsPlaylist() && (advancing_ || sounding_)) {
      FetchPlaylist(&lock);
      continue;
    } else if (phase_ == kOn && !after_asked_ && at_ + 1 >= list_.size() && (advancing_ || (sounding_ && !video_.live && !(has_list_ && repeat_ == kRepeatAll)))) {
      FetchAfter(&lock);
      continue;
    } else if (wants_sound && more && ahead < kAhead) {
      FetchPart(&lock);
      continue;
    }
    changed_.wait_for(lock, wait && !asleep_ ? std::min<Clock::duration>(retry_at_ - now, milliseconds(500)) : milliseconds(500));
  }
}

void Player::FetchVideo(Lock* lock) {
  const std::string id = texts_[kTextVideo];
  const std::vector<std::string> language = Split(texts_[kTextLanguage]);
  const int count = video_count_;
  lock->unlock();
  const auto cancelled = [this, count] { return end_ || video_count_ != count; };
  if (language.size() == 2) youtube_.SetLanguage(language[0], language[1]);
  YoutubeVideo video;
  std::string reason;
  const YoutubeResult result = youtube_.Video(id, cancelled, &video, &reason);
  lock->lock();
  if (cancelled()) return;
  if (result == YoutubeResult::kNoConnection) return Retry("Video");
  if (result == YoutubeResult::kRefused) return Fail(reason, true);
  video_ = std::move(video);
  have_sound_ = true;
  if (!video_.title.empty()) SetText(kTextTitle, video_.title);
  if (!video_.author.empty()) SetText(kTextAuthor, video_.author);
  duration_ms_ = video_.duration_ms;
  if (video_.live) {
    position_ms_ = from_ms_ = 0;
    next_part_ = video_.sound.size() - std::min(video_.sound.size(), kLiveBehind);
    used_ = 0;
    used_ms_ = 0;
  } else {
    Seek(position_ms_);
  }
  changed_.notify_all();
}

void Player::FetchPart(Lock* lock) {
  if (next_part_ >= video_.sound.size() && !video_.sound.AddNext()) return Fail("Unknown kind of live stream", true);
  const size_t index = next_part_;
  background::Request request;
  request.url = video_.sound.Url(index);
  request.headers = {"User-Agent: " + YoutubeUserAgent()};
  const int count = video_count_, parts = part_count_;
  lock->unlock();
  const auto cancelled = [this, count, parts] { return end_ || video_count_ != count || part_count_ != parts; };
  Part part{index, ""};
  const int status = background::Fetch(request, [&](const char* data, size_t size) { part.bytes.append(data, size); }, cancelled);
  lock->lock();
  if (cancelled()) return;
  if (status == 200 && !part.bytes.empty()) {
    parts_.push_back(std::move(part));
    ++next_part_;
    failures_ = 0;
    changed_.notify_all();
    return;
  }
  if (status) Log("Part %d: HTTP %d", static_cast<int>(index), status);
  if (!parts_.empty()) {  // First play what is there.
    retry_at_ = Clock::now() + seconds(2);
    return;
  }
  if (status) {  // The addresses are good for some hours, and for one network.
    const int failures = failures_;
    DropSound();
    failures_ = failures;
  }
  Retry("Part");
}

void Player::FetchPicture(Lock* lock) {
  picture_asked_ = true;
  background::Request request;
  request.url = "https://i.ytimg.com/vi/" + texts_[kTextVideo] + "/mqdefault.jpg";
  const int count = video_count_;
  lock->unlock();
  const auto cancelled = [this, count] { return end_ || video_count_ != count; };
  std::string picture;
  const int status = background::Fetch(request, [&](const char* data, size_t size) { picture.append(data, size); }, cancelled);
  lock->lock();
  if (cancelled() || status != 200 || picture.size() > kPictureLimit) return;
  SetText(kTextPicture, picture);
}

void Player::FetchPlaylist(Lock* lock) {
  const std::string video = texts_[kTextVideo], playlist = texts_[kTextPlaylist];
  const int count = video_count_;
  lock->unlock();
  const auto cancelled = [this, count] { return end_ || video_count_ != count; };
  std::vector<std::string> videos;
  const YoutubeResult result = youtube_.Playlist(video, playlist, cancelled, &videos);
  lock->lock();
  if (cancelled()) return;
  if (result == YoutubeResult::kNoConnection) return Retry("Playlist");
  playlist_asked_ = true;
  const auto here = std::find(videos.begin(), videos.end(), video);
  has_list_ = here != videos.end();
  if (has_list_) {
    at_ = here - videos.begin();
    list_ = std::move(videos);
  } else if (repeat_ == kRepeatAll) {  // A private one.
    repeat_ = kRepeatOff;
  }
  Log("Playlist: %d videos", has_list_ ? static_cast<int>(list_.size()) : 0);
  if (advancing_) Advance(by_itself_);
}

void Player::FetchAfter(Lock* lock) {
  const std::string video = texts_[kTextVideo];
  const int count = video_count_;
  lock->unlock();
  const auto cancelled = [this, count] { return end_ || video_count_ != count; };
  std::vector<std::string> after;
  const YoutubeResult result = youtube_.After(video, cancelled, &after);
  lock->lock();
  if (cancelled()) return;
  if (result == YoutubeResult::kNoConnection) return Retry("Next video");
  after_ = after;
  after_asked_ = true;
  Log("%d videos could come next", static_cast<int>(after.size()));
  if (advancing_) Advance(by_itself_);
}

BackgroundSoundState Player::Sound(const int16_t* samples, BackgroundSoundKind kind) {
  Lock lock(mutex_);
  const auto now = Clock::now();
  app_seen_ = app_sound_ = now;
  if (!asleep_ && !sleeps_) TakeFinished();
  for (const double heard = Heard(); !app_skipped_.empty() && app_skipped_.front() <= heard; app_skipped_.pop_front()) ++app_finished_;
  if (kind == kSoundEnds) app_streams_ = false;
  BackgroundSoundState state = {};
  if (asleep_ || sleeps_) {
    state.finished = app_finished_;
    return state;
  }
  // It was only late, or in the HOME Menu for a moment.
  if (samples && phase_ == kOn && !app_left_ && join_at_ < 0 && went_on_ != Clock::time_point{} && now - went_on_ < kHiccup) {
    Log("The app plays again");
    join_at_ = static_cast<double>(went_on_ms_);
    join_until_ = now + seconds(2);
    app_skips_ = false;
    if (paused_ || written_ms_ < 0) GiveBack("Joined at once");
  }
  int skips = 0;
  if (samples && (kind == kSoundPlays || kind == kSoundRunsShort) && phase_ == kOn && join_at_ >= 0) {
    join_offer_ = now;
    app_has_enough_ = kind == kSoundPlays || !app_skips_;
    // It is late: what this has played is over. The app's picture follows what it hears
    // to be over, so that must not be before it was heard.
    const double late = (written_ms_ - join_at_) * background::kRate / 1000;
    if (late >= kBackgroundPeriod) {
      join_at_ += kBackgroundPeriod * 1000.0 / background::kRate;
      const double left = join_at_ - Heard();
      app_skips_ = true;
      if (left > 0 || !app_skipped_.empty()) {
        app_skipped_.push_back(join_at_);
      } else {
        ++app_finished_;
      }
      state.accepted = true;
    } else if (late >= 0 && app_has_enough_) {
      skips = static_cast<int>(late);
      join_at_ = written_ms_;
      GiveBack("Joined");
    }
  }
  if (samples && !app_left_ && (phase_ == kIdle || phase_ == kApp)) {
    if (!sound_open_ && now >= sound_after_) OpenSound();
    if (sound_open_ && queued_.size() < kAppPeriods && Queue(samples + skips * 2, kBackgroundPeriod - skips, true)) {
      state.accepted = app_streams_ = true;
      app_wait_ = {};
    }
    state.broken = !sound_open_ && sound_broken_;
  }
  state.finished = app_finished_;
  state.away = phase_ == kOn && !paused_ && !(join_at_ >= 0 && app_skips_ && join_at_ >= Heard());
  int64_t after = 0;  // The first one of the app.
  bool found = false;
  for (const Queued& queued : queued_) {
    if (found) after += queued.frames;
    found = found || queued.app;
  }
  const double wait = QueuedMs() * 1000 - static_cast<double>(after) * 1e6 / background::kRate;
  if (!app_skipped_.empty()) {
    state.wait_us = static_cast<uint32_t>(std::max(0.0, app_skipped_.front() - Heard()) * 1000);
  } else {
    state.wait_us = state.accepted && phase_ == kOn ? 0 : static_cast<uint32_t>(std::max(0.0, wait));  // It catches up.
  }
  return state;
}

bool Player::OpenSound() {
  sound_open_ = background::SoundOpen();
  sound_broken_ = !sound_open_;
  Log("Sound output: %s", sound_open_ ? "open" : "refused");
  if (!sound_open_) sound_after_ = Clock::now() + seconds(2);
  queued_.clear();
  queued_frames_ = 0;
  last_sound_ = queue_ends_ = Clock::now();
  return sound_open_;
}

void Player::CloseSound(const char* why) {
  Log("Sound output: closed, %s", why);
  background::SoundClose();
  for (const Queued& queued : queued_) app_finished_ += queued.app;
  EndSkips();
  queued_.clear();
  queued_frames_ = 0;
  sound_open_ = false;
}

// All that has to do with the sound output waits for the console while it sleeps.
// And the last things that are played then come out at full volume, as it puts
// its volume control away before it stops the sound.
void Player::Sleep() {
  asleep_ = true;
  changed_.notify_all();
  for (int i = 0; i < 100 && !sleeps_; ++i) std::this_thread::sleep_for(milliseconds(5));
}

void Player::Wake(bool has_slept) {
  has_slept_ = has_slept;
  asleep_ = false;
  changed_.notify_all();
}

void Player::FallAsleep() {
  slept_in_app_ = phase_ == kApp && app_streams_ && !paused_;
  if (phase_ == kOn && !paused_ && went_on_ != Clock::time_point{} && Clock::now() - went_on_ < seconds(5)) {
    slept_in_app_ = true;
    join_at_ = static_cast<double>(went_on_ms_);  // It does not know that this went on.
    GiveBack("The console sleeps, and the app keeps the video");
  } else if (phase_ == kOn && !paused_) {
    Seek(Position());
  }
  app_streams_ = false;
  if (sound_open_) {
    background::SoundMute();
    CloseSound("the console goes to sleep");
  }
  sleeps_ = true;
}

void Player::WakeUp() {
  const auto now = Clock::now();
  Log("Awake%s", slept_in_app_ ? ", and waits for the app" : "");
  if (has_slept_) {
    if (phase_ == kOn && have_sound_ && video_.live) DropSound();
    // The connections are gone, and the console is not in the network yet.
    failures_ = 0;
    retry_at_ = now + wake_delay_ / 2;
    sound_after_ = now + wake_delay_;
  }
  if (slept_in_app_) app_wait_ = now + app_delay_;
  fade_ = kFadeIn;
  sound_broken_ = false;
  sleeps_ = false;
  changed_.notify_all();
}

bool Player::Queue(const int16_t* samples, int frames, bool app) {
  std::vector<int16_t> softer;
  if (fade_ > 0) {
    softer.assign(samples, samples + frames * 2);
    for (int i = 0; i < frames * 2; ++i) softer[i] = static_cast<int16_t>(static_cast<int64_t>(softer[i]) * (kFadeIn - std::max(fade_ - i / 2, 0)) / kFadeIn);
    samples = softer.data();
    fade_ -= frames;
  }
  if (!background::SoundQueue(samples, frames)) {
    CloseSound("it takes nothing");
    sound_after_ = Clock::now() + seconds(2);
    sound_broken_ = true;
    return false;
  }
  const auto now = Clock::now();
  const auto length = [](int64_t of) { return std::chrono::nanoseconds(of * 1'000'000'000 / background::kRate); };
  if (queued_.empty()) queue_moved_ = now;
  queued_.push_back({frames, app});
  queued_frames_ += frames;
  queue_ends_ = std::min<Clock::time_point>(std::max(queue_ends_, now) + length(frames), now + length(queued_frames_));
  last_sound_ = now;
  return true;
}

void Player::TakeFinished() {
  if (queued_.empty()) return;
  const auto now = Clock::now();
  int count = background::SoundFinished();
  if (count) queue_moved_ = now;
  for (; count > 0 && !queued_.empty(); --count) {
    app_finished_ += queued_.front().app;
    queued_frames_ -= queued_.front().frames;
    queued_.pop_front();
  }
  if (now - queue_moved_ < seconds(2)) return;
  CloseSound("it stands still");
  // That can have taken until the console woke up.
  sound_after_ = Clock::now() + seconds(2);
  fade_ = kFadeIn;
  sound_broken_ = true;
}

void Player::FlushSound() {
  if (!sound_open_ || queued_.empty()) return;
  background::SoundFlush();
  TakeFinished();
}

double Player::QueuedMs() const {
  const double left = std::chrono::duration<double, std::milli>(queue_ends_ - Clock::now()).count();
  return std::max(0.0, std::min(left, static_cast<double>(queued_frames_) * 1000 / background::kRate));
}

// Where in the video its own sound is now, also if the app's follows that.
double Player::Heard() const {
  int64_t after = 0;
  for (const Queued& queued : queued_) after += queued.app ? queued.frames : 0;
  return queued_to_ - std::max(0.0, QueuedMs() - static_cast<double>(after) * 1000 / background::kRate);
}

void Player::EndSkips() {
  app_finished_ += static_cast<uint32_t>(app_skipped_.size());
  app_skipped_.clear();
}

void Player::RunSound() {
  background::SoundThreadStarted();
  AacDecoder48 decoder;
  std::vector<float> decoded;
  std::vector<int16_t> period;  // Decoded, but not queued.
  std::string frame;
  int seek = -1, video = -1, refusals = 0, damaged = 0;
  double end = 0;  // Of `period`, in the video.
  Lock lock(mutex_);
  const auto frames = [&] { return static_cast<int>(period.size() / 2); };
  while (!end_ && decoder.Works()) {
    if (asleep_ != sleeps_) asleep_ ? FallAsleep() : WakeUp();
    if (sleeps_) {
      changed_.wait_for(lock, milliseconds(100));
      continue;
    }
    const auto now = Clock::now();
    TakeFinished();
    if (phase_ == kApp && app_streams_ && !paused_ && now - app_sound_ > kStandsStill && QueuedMs() < kLittle) GoOn("The app stands still", false);
    if (app_wait_ != Clock::time_point{} && now > app_wait_) {
      app_wait_ = {};
      if (phase_ == kApp && !paused_) GoOn("The app does not come back", false);
    }
    if (join_at_ >= 0 && phase_ == kOn && now - app_seen_ > seconds(1)) {
      Log("The app stands still again");
      join_at_ = -1;
    } else if (join_at_ >= 0 && phase_ == kOn && now > join_until_) {
      GiveBack("Joined late");
    }
    if (!WantsSound() || !have_sound_ || advancing_ || now < sound_after_) {
      if (sound_open_ && app_gone_ && queued_.empty() && now - last_sound_ > seconds(10)) CloseSound("nothing to play");
      changed_.wait_for(lock, milliseconds(phase_ == kApp && app_streams_ ? 10 : 100));
      continue;
    }
    if (seek != seek_count_ || video != video_count_) {
      seek = seek_count_;
      video = video_count_;
      decoder.Reset();
      period.clear();
      damaged = 0;
    }
    if (!sound_open_ && !OpenSound() && ++refusals >= 5) {
      refusals = 0;
      Fail("The console refused the sound output", false);
      continue;
    }
    if (!sound_open_) continue;
    // Exactly until where the app begins, if it is there. Its next period then ends this.
    const bool joins = join_at_ >= 0 && end >= join_at_ && written_ms_ >= 0 && written_ms_ < join_at_ && now - join_offer_ < milliseconds(60);
    if (joins) {
      const auto extra = std::llround((end - join_at_) * background::kRate / 1000);
      period.resize(static_cast<size_t>(std::max<int64_t>(frames() - extra, 0)) * 2);
      end = join_at_;
      if (period.empty()) written_ms_ = join_at_;
    }
    if (join_at_ >= 0 && written_ms_ == join_at_) {
      changed_.wait_for(lock, milliseconds(5));
      continue;
    }
    const bool ended = parts_.empty() && !video_.live && next_part_ >= video_.sound.size();
    if (joins || frames() >= background::kPeriod || (frames() >= (ended ? 1 : kFirstFrames) && QueuedMs() < kLittle * 2)) {
      const bool joins_soon = join_at_ >= 0 && join_at_ < written_ms_ && now - join_offer_ < milliseconds(60) && app_has_enough_;
      const bool little = now - went_on_ < kHiccup || joins_soon;  // The app may be back at once.
      if (queued_.size() >= background::kPeriods || (little && !joins && QueuedMs() >= (joins_soon ? kJoining : kLittle * 2))) {
        changed_.wait_for(lock, milliseconds(5));
        continue;
      }
      const int count = std::min(frames(), little ? kFirstFrames : background::kPeriod);
      if (written_ms_ < 0) Log("Sound from %.2f s, %.0f ms queued", end / 1000 - frames() * 1.0 / background::kRate, QueuedMs());
      if (!Queue(period.data(), count, false)) continue;
      period.erase(period.begin(), period.begin() + count * 2);
      queued_to_ = written_ms_ = period.empty() ? end : end - frames() * 1000.0 / background::kRate;
      refusals = 0;
      sounding_ = true;
      if (!video_.live) position_ms_ = Position();
      continue;
    }
    if (parts_.empty()) {
      if (ended && now >= hold_until_) {
        Log("The video has ended");
        skipped_ = 0;
        if (repeat_ == kRepeatOne) {
          Seek(0);
        } else {
          Advance(true);
        }
        continue;
      }
      sounding_ = sounding_ && QueuedMs() > 0;
      changed_.notify_all();
      changed_.wait_for(lock, milliseconds(20));
      continue;
    }
    const std::string& bytes = parts_.front().bytes;
    const uint8_t* const data = reinterpret_cast<const uint8_t*>(bytes.data());
    if (!used_) used_ = AacTagSize(data, bytes.size());
    const size_t size = AacFrameSize(data + used_, bytes.size() - used_);
    if (!size) {
      without_sound_ = used_ms_ > 0 ? 0 : without_sound_ + 1;
      if (without_sound_ >= 3) {
        without_sound_ = 0;
        Fail("Unknown kind of sound", true);
        continue;
      }
      parts_.pop_front();
      used_ = 0;
      used_ms_ = 0;
      changed_.notify_all();  // There is room for another one.
      continue;
    }
    const double begin = static_cast<double>(video_.sound.StartMs(parts_.front().index)) + used_ms_ - kPrimingMs, length = AacFrameMs(data + used_);
    frame.assign(bytes, used_, size);
    used_ += size;
    used_ms_ += length;
    const double from = video_.live ? 0 : static_cast<double>(from_ms_);
    if (begin + length < from - kWarmUpMs) continue;
    const float volume = video_.volume;
    lock.unlock();
    decoded.clear();
    const bool good = decoder.Decode(reinterpret_cast<const uint8_t*>(frame.data()), frame.size(), &decoded);
    lock.lock();
    if (seek != seek_count_ || video != video_count_) continue;
    damaged = good ? 0 : damaged + 1;
    if (damaged > kDamaged) {
      Fail("The sound is damaged", true);
      continue;
    }
    // From the very sample.
    const auto skipped = static_cast<size_t>(std::max<int64_t>(0, std::llround((from - begin) * background::kRate / 1000)));
    for (size_t i = std::min(skipped * 2, decoded.size()); i < decoded.size(); ++i)
      period.push_back(static_cast<int16_t>(std::lround(std::max(-1.0f, std::min(1.0f, decoded[i] * volume)) * 32767)));
    end = begin + length;
  }
  if (sound_open_) CloseSound("this ends");
}
