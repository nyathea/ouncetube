// Background play: a kaiHEN plugin (src/background) has the sound output. When
// the console suspends or closes the app, it plays the sound of the video on.
// The app installs and starts it, gives it its sound, tells it what it shows,
// and takes the video back when it is in front again.
#pragma once
#include <stdint.h>

#include <string>

// After SettingsLoad().
void BackgroundStart();
// The address to open, if the background player has a video. "": the usual one.
std::string BackgroundUrl();
// Installs or removes it, as the setting says now. Does not wait.
void BackgroundApply();
// The app ends, though its process may go on. The video goes on if `play`.
void BackgroundLeave(bool play);
// Whether the app's sound goes through the background player.
bool BackgroundHasSound();
struct BackgroundSoundState;
enum BackgroundSoundKind : uint32_t;
// One period or nullptr, see src/background/protocol.h. False: it is gone.
bool BackgroundSound(const int16_t* samples, BackgroundSoundKind kind, BackgroundSoundState* state);
void BackgroundSoundFailed();  // From now on the app has an output of its own.

// The page's part is mods/features/backgroundPlay.js in OunceTube Injector. The
// first line of a message is one of these, others are "name=value".
//   start   whether it is on, and the video that the page has to take
//   now     what the page plays: video, title, author, position, duration (ms),
//           playing, list, index, whole_list, playlist, language
//   none    no video
//   where   the video that the background player has, its position, and whether it is playing. `ready`: the page's video could play
//   take    the page's `video` plays from `at` on, and the background player until there. Answers with its video, position and repeat
//   stop    the user does not want what the background player has
//   action  what the overlay wants from the page: action (BackgroundAction) and value. Or `moved`: the background player has
//           the video, as the console had suspended the app. Now the page has to take it, as after `start`
//   leave   the app ends in a moment. The background player goes on from the last "now", and the app is silent
//   status  how BackgroundApply() went: "starting", "ready", "off", or "error" with a message
constexpr char kBackgroundService[] = "com.nyathea.ouncetube.Background";
std::string BackgroundMessage(const std::string& message);
void BackgroundWait();  // Until BackgroundApply() is done.
