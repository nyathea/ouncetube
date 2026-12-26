// What OunceTube, its background player (a kaiHEN plugin) and its overlay send
// to each other, through kaiHEN: at most 64 bytes each way, and the app's sound.
#pragma once
#include <stdint.h>

#define BACKGROUND_NAME "ouncetube"  // Of the plugin's folder and file.
constexpr uint32_t kBackgroundVersion = 4;

enum BackgroundCommand : uint32_t {
  kBackgroundState = 1,    // -> BackgroundState
  kBackgroundRead = 2,     // BackgroundRange -> the bytes from there, up to 64
  kBackgroundWrite = 3,    // BackgroundPart: a text from the app, which counts from the next kBackgroundApp with changed on
  kBackgroundApp = 4,      // BackgroundApp: what the app does, each second and at once when it changes -> BackgroundState
  kBackgroundControl = 5,  // BackgroundControl -> BackgroundState as it was before
  kBackgroundAction = 6,   // -> BackgroundControl: what the overlay wants from the open app, once. Action 0 is nothing.
  kBackgroundSound = 7,    // BackgroundSoundInput, and one period of the app's sound or nothing in a buffer -> BackgroundSoundState
};
constexpr int kBackgroundPeriod = 1024;  // Frames of two samples with 16 bits, at 48 kHz: 21 ms.

enum BackgroundText : uint32_t {
  kTextVideo,     // Its ID.
  kTextTitle,
  kTextAuthor,
  kTextList,      // The IDs of a playlist or queue, or of this video and what comes next, with a comma between them.
  kTextPlaylist,  // The ID of the playlist that it is in. Only some can be seen without the account.
  kTextLanguage,  // "en,US", for YouTube.
  kTextError,
  kTextPicture,   // The thumbnail, a JPEG.
  kTexts
};

enum BackgroundMode : uint8_t {
  kModeIdle,     // Nothing to play.
  kModeApp,      // The app is open and has a video.
  kModeLoading,
  kModePlaying,
  kModePaused,
  kModeFailed,   // kTextError says why. Play tries again.
};

enum BackgroundRepeat : uint8_t { kRepeatOff, kRepeatOne, kRepeatAll };

struct BackgroundState {
  uint32_t version;
  uint8_t mode;
  uint8_t repeat;
  uint8_t has_list;  // Repeating all of it makes sense.
  uint8_t paused;    // Also while loading.
  uint32_t position_ms;
  uint32_t duration_ms;
  uint32_t change;  // Another number whenever a text or the picture is another one.
  uint32_t sizes[kTexts];
  uint8_t live;  // It has no position.
  uint8_t reserved[3];
  uint32_t went_on_ms;  // Where the app's sound ended, and this went on.
};

struct BackgroundRange {
  uint32_t text;
  uint32_t offset;
};

struct BackgroundPart {
  uint16_t text;
  uint16_t offset;  // 0 starts the text anew.
  uint16_t size;
  uint16_t reserved;
  char data[56];
};

struct BackgroundApp {
  uint64_t process;
  uint32_t position_ms;
  uint32_t duration_ms;
  uint32_t list_index;  // Of the video in kTextList.
  uint8_t watching;     // A video is open, also in the mini player.
  uint8_t playing;
  uint8_t changed;  // Another video, or it has other texts, which were sent before this.
  uint8_t left;     // The app has ended, though its process may go on as the homebrew menu.
  uint8_t whole_list;  // kTextList is one that can be repeated.
  uint8_t reserved[7];
};

enum BackgroundAction : uint32_t {  // While the app is open, it does those up to Repeat.
  kActionToggle = 1,
  kActionPlay,
  kActionPause,
  kActionNext,
  kActionPrevious,
  kActionSeek,    // To value, in ms.
  kActionRepeat,  // value is a BackgroundRepeat.
  kActionStop,    // Also how the app takes the video back.
  kActionHold,    // The app opens and takes it soon: no other video by itself for a minute.
  kActionJoin,    // The app plays it from value, in ms, and the player until there, or until the app's sound comes.
  kActionMoved,   // To the app: the player has the video, since the console had suspended the app.
};
// For kActionJoin: where it was when this went on. The app's own clock has run past that.
constexpr uint32_t kJoinWhereItWas = 0xFFFFFFFF;

struct BackgroundControl {
  uint32_t action;
  uint32_t value;
};

enum BackgroundSoundKind : uint32_t {
  kSoundPlays,
  kSoundSilent,  // Nothing plays, or not yet.
  kSoundEnds,    // The app has no more sound for now, so that nobody takes it for suspended.
  kSoundRunsShort,  // It plays, but has little more, as after it has left out a lot. Not the time to join.
};

struct BackgroundSoundInput {
  uint32_t kind;
};

struct BackgroundSoundState {
  uint32_t finished;  // Periods of the app that have been played, ever. Or skipped, if they were over already.
  uint32_t wait_us;   // Until the next one has.
  uint8_t accepted;   // The period is queued. Otherwise there is no room yet, or the player plays by itself.
  uint8_t broken;     // The console gives no sound output.
  uint8_t away;       // The player plays by itself, and the app has not caught up with it: it shows another place than what is heard.
  uint8_t reserved;
};

static_assert(sizeof(BackgroundState) <= 64 && sizeof(BackgroundPart) == 64 && sizeof(BackgroundApp) <= 64, "kaiHEN's limit");
