// Plays the sound of a video on while OunceTube is suspended (HOME) or closed:
// only the sound is fetched. The app tells it all the time what it shows. This
// has the only sound output: the app's sound comes through it too, and when that
// stops coming, this goes on from there. When the app is back, it says where it
// joins. BackgroundCommand is all that others see of it.
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "protocol.h"
#include "youtube.h"

class Player {
 public:
  // One of BackgroundCommand. False: nobody should send this. Never waits long.
  bool Command(uint32_t command, const void* input, size_t input_size, void* output, size_t* output_size);
  // kBackgroundSound: one period or nullptr.
  BackgroundSoundState Sound(const int16_t* samples, BackgroundSoundKind kind);
  // Call this a few times a second. False: there is nothing to play and no app,
  // so that the program can end.
  bool Tick();
  // Each needs a thread of its own, until End().
  void RunNetwork();
  void RunSound();
  void End();
  // The console is about to sleep. Returns once the sound output is closed, after
  // half a second at most, as the console waits for this. Any thread.
  void Sleep();
  void Wake(bool has_slept);  // False: it was only about to.
  void SetDelays(int start_ms, int prepare_ms) {  // For tests.
    start_delay_ms_ = start_ms;
    prepare_after_ = std::chrono::milliseconds(prepare_ms);
  }
  void SetWakeDelays(int wake_ms, int app_ms) {
    wake_delay_ = std::chrono::milliseconds(wake_ms);
    app_delay_ = std::chrono::milliseconds(app_ms);
  }

 private:
  using Clock = std::chrono::steady_clock;
  using Lock = std::unique_lock<std::mutex>;
  enum Phase { kIdle, kApp, kOn, kFailed };
  // If the app is back within this time, its sound catches up, and it need not know.
  static constexpr auto kHiccup = std::chrono::milliseconds(500);

  // All with mutex_.
  void App(const BackgroundApp& app);
  void GoOn(const char* why, bool ended);
  void GiveBack(const char* why);
  // The app is there, but this has its video.
  bool Moved() const { return (phase_ == kOn || phase_ == kFailed) && !app_left_ && join_at_ < 0 && Clock::now() - went_on_ > kHiccup; }
  void StartParts(size_t index);
  int64_t Position() const;
  int64_t AppPosition(int64_t most) const;
  void Control(const BackgroundControl& control);
  BackgroundState State() const;
  void SetText(BackgroundText text, const std::string& value);
  void Clear();
  void Open(size_t index, bool by_itself);
  void DropSound();
  void Seek(int64_t ms);
  void Advance(bool by_itself);
  void Fail(const std::string& reason, bool only_this);
  void Retry(const char* what);
  bool WantsPlaylist() const { return !playlist_asked_ && !texts_[kTextPlaylist].empty(); }
  bool WantsSound() const { return phase_ == kOn && !paused_; }
  // The app plays, and may close at any time.
  bool Prepares() const { return phase_ == kApp && !paused_ && !prepare_failed_ && Clock::now() - app_since_ > prepare_after_; }
  bool OpenSound();
  void CloseSound(const char* why);
  void FallAsleep();
  void WakeUp();
  bool Queue(const int16_t* samples, int frames, bool app);
  void TakeFinished();
  void FlushSound();
  double QueuedMs() const;
  double Heard() const;
  void EndSkips();

  // With mutex_, which they give up while they wait for the network.
  void FetchVideo(Lock* lock);
  void FetchPart(Lock* lock);
  void FetchPicture(Lock* lock);
  void FetchPlaylist(Lock* lock);
  void FetchAfter(Lock* lock);

  std::mutex mutex_;
  std::condition_variable changed_;
  std::atomic<bool> end_{false};
  std::atomic<bool> asleep_{false}, sleeps_{false};  // The console, and then this.
  std::atomic<bool> has_slept_{false};
  // Others when what the network fetches is not wanted any more.
  std::atomic<int> video_count_{0}, part_count_{0};

  // The sound output.
  struct Queued {
    int frames;
    bool app;
  };
  std::deque<Queued> queued_;
  int64_t queued_frames_ = 0;
  bool sound_open_ = false, sound_broken_ = false;
  Clock::time_point queue_ends_{}, queue_moved_{}, last_sound_{}, sound_after_{};
  uint32_t app_finished_ = 0;  // Periods.
  std::deque<double> app_skipped_;  // Where those periods of it end, in the video, that this plays itself.
  double queued_to_ = 0;            // Where in the video that ends which this has queued.
  int fade_ = 0;               // Frames until all is as loud as it should be.

  Phase phase_ = kIdle;
  std::string texts_[kTexts], sent_[kTexts];
  uint32_t change_ = 0;
  uint8_t repeat_ = kRepeatOff;
  bool paused_ = false, sounding_ = false;
  int64_t position_ms_ = 0, duration_ms_ = 0;

  uint64_t process_ = 0, application_ = 0, last_application_ = 0;
  bool app_left_ = false, app_gone_ = true, prepare_failed_ = false;
  bool app_streams_ = false;  // Its sound comes without a break.
  // Of its video, of its last "BackgroundApp", of its last message, and of its last sound.
  Clock::time_point app_since_{}, app_time_{}, app_seen_{}, app_sound_{};
  Clock::time_point went_on_{};  // When this took over because the app stood still,
  int64_t went_on_ms_ = 0;       // and where in the video.
  Clock::duration prepare_after_ = std::chrono::seconds(2);
  BackgroundControl app_action_ = {};
  Clock::time_point app_action_time_{};
  Clock::time_point idle_since_ = Clock::now(), hold_until_{};
  int start_delay_ms_ = 3000;
  // The console has its volume again only some time after it woke up. If it was
  // the app that played, that goes on by itself once the console is unlocked,
  // unless it is not in front then.
  Clock::duration wake_delay_ = std::chrono::seconds(2), app_delay_ = std::chrono::seconds(20);
  Clock::time_point app_wait_{};
  bool slept_in_app_ = false;

  std::vector<std::string> list_;  // What was played, this one, and what comes.
  size_t at_ = 0;
  bool has_list_ = false;
  bool advancing_ = false;  // As soon as it is known what comes next.
  bool by_itself_ = false;  // Not the user chose this video.
  int skipped_ = 0;         // In a row, because YouTube refused them.
  std::vector<std::string> after_;
  bool after_asked_ = false, picture_asked_ = false, playlist_asked_ = false;

  Youtube youtube_;  // Only RunNetwork() uses it.
  YoutubeVideo video_;
  bool have_sound_ = false;
  struct Part {
    size_t index;
    std::string bytes;
  };
  std::deque<Part> parts_;  // The first one plays.
  size_t next_part_ = 0;    // To fetch.
  int seek_count_ = 0;
  size_t used_ = 0;         // Bytes of the first one,
  double used_ms_ = 0;      // and their length.
  int without_sound_ = 0;   // Parts in a row.
  int64_t from_ms_ = 0;     // What is before this is not heard.
  double written_ms_ = -1;  // What comes next to the output. Negative: nothing yet since the last jump.
  double join_at_ = -1;     // The app plays from here. Negative: it does not.
  Clock::time_point join_until_{}, join_offer_{};  // When its sound came last.
  bool app_skips_ = false, app_has_enough_ = false;
  Clock::time_point paused_since_{};
  int failures_ = 0;
  Clock::time_point retry_at_{};
};
