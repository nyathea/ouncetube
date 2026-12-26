# Development

`./build.sh` builds the package. After that, `make PLATFORM=switch` rebuilds only the
NRO, in `build/switch/`. `tools/deps.sh` pins what is downloaded to `deps/`; other
copies work too: `RELEASE` (Cobalt, unpacked) and `FFMPEG_SOURCE`.

## Files inside the NRO

Cobalt's `content` (fonts, certificates, splash screen), our page scripts, TizenTube and the
licenses are in the NRO, as its RomFS. The Makefile collects them in `build/romfs`. Cobalt
wants paths that start with a slash, so it knows them as `/romfs/...`, and
`src/sb/rom_files.cc` sends those to `romfs:/...`. Nothing can write there. Only
`libcobalt.img` is a file of its own.

## OunceTube Injector

Our TizenTube has [a repository of its own](https://github.com/nyathea/OunceTube-Injector),
which is a submodule: `third_party/OunceTube-Injector`. `./build.sh` gets it if the clone does
not have it, and every build includes what is in that folder.

To change it, commit and push there first, then commit the folder here, which saves the new
commit. `git submodule update --init` goes back to the commit that this repository names.

## Settings

`src/loader/settings.cc` has the settings that the app needs itself, and saves them in
`storage/settings`. In the app they are in `mods/ui/ounceTube.js` in OunceTube Injector,
which asks for them and changes them through the service `com.nyathea.ouncetube.Settings`.
All count at once except JIT and 120 Hz. The files `no_jit` and `jit` come before the setting.

When + is pressed, `src/loader/exit.cc` sends the page the yellow key of a remote, and
`mods/ui/exitPrompt.js` asks. If there is no page that can ask, or it does not answer in 1.5
seconds, the app closes at once.

## 120 Hz

With the setting, `PlatformOpenWindow` asks the console for 120 Hz, and Cobalt may draw every 6
ms and not every 16 (`kGraphics120Hz` in `src/sb/system.cc`). The console decides: the log has
`Screen: 120 Hz` or `60`. The player counts in the rate that the screen really has, so
that a film with 24 pictures a second shows each for 5 refreshes. Scrolling and other CSS animations get smoother.
Layout and `requestAnimationFrame` stay at 60 a second, which is fixed in `libcobalt.img`.
`Frame 600, usually every 8.3 ms` in the log says how often it drew while something moved.

## Updates

`src/loader/update.cc` asks GitHub for the latest release, downloads its zip, compares it
with the SHA-256 that GitHub gives, and unpacks it to `update/` next to the app. Nothing of
the installed version changes until the app has closed. Then `UpdateInstall()` moves the new
files into their place, or all old ones back if one cannot be moved. If the app was closed
from the HOME Menu, that happens at the next start. `mods/ui/update.js` in OunceTube Injector
shows it. The page cannot choose what is installed.

A release has to have the tag `v1.2.3` and the file `ouncetube-1.2.3.zip` with
`switch/ouncetube/ouncetube.nro` and `libcobalt.img` in it, as the workflow makes it. Versions
in between, such as `0.15.0-test1`, count as older than `0.15.0`.

The console's TLS checks GitHub's servers with the certificates that `UPDATE_CERTIFICATES` in
the Makefile lists. In the test bed, `UPDATE=folder` stands in for GitHub, with a file `latest`
(the answer of GitHub's API) and the zip. To try it on the console, build a version that is
older than the latest release: `make zip PLATFORM=switch VERSION=0.14.0-test1`.

## Releases

`tools/release.sh 0.13.0` sets the version, commits, tags and pushes. The workflow in
`.github/workflows` then builds and publishes it. Every push to main is built as well,
and its zip is on the run's page.

JIT is on. For a build without it, use `JIT=off ./build.sh` or `make JIT=off`. On the
console, an empty file `jit` or `no_jit` in `sdmc:/switch/ouncetube/` overrides the build;
`no_jit` wins. JIT needs kaiHEN 20261127.1 or newer; without it OunceTube runs without JIT.

OunceTube Injector is GPL-3.0 and FFmpeg's decoder LGPL-2.1, so
who shares a build must also offer their source: `licenses/SOURCES.txt` in the NRO
says where it is.

## Test bed

The same code runs in an arm64 Linux container, with Cobalt itself. It needs a Docker
image named `ouncevk:latest`, from `switch2/toolchain/Dockerfile` of
[OunceVK](https://github.com/ouncebrew/ouncevk), whose source goes to `deps/ouncevk`.

- `tools/build-mesa-linux.sh` and `tools/build-ffmpeg.sh linux`, once each.
- `tools/build-dev.sh` builds the NRO and the test bed.
- `tools/test.sh` runs the tests.
- `tools/run-linux.sh 20` runs Cobalt for 20 seconds. Pictures and sound go to
  `build/run-out`. `build/run` is its SD card: put `libcobalt.img` from
  `dist/ouncetube` there. The files inside the NRO come from `build/romfs`.

| Setting | Does |
| --- | --- |
| `NET=1` | Gives it network |
| `RUN=name` | Uses another SD card, so that several can run at once |
| `FILES=folder` | Uses that in place of `build/romfs` |
| `H264=1`, `AAC=1` | Allows only that video or sound format |
| `SIZES=0:3840x2160,8:1920x1080` | Changes the size of the screen: second, size. A `d` after it means docked, as larger ones always are |
| `FRAME_MS=200` | Saves pictures more often than each second |
| `BIG=1`, `BIG=only` | Allows the videos that the console can play, or only 4K |
| `KEYS=8:A,10:Down/2000` | Presses buttons: second, name, milliseconds |
| `BACKGROUND=dQw4w9WgXcQ,90000` | What the background player has at the start: video, milliseconds. It needs `background_play=on` in `build/run/storage/settings` |
| `HOME_AT=9:5` | When the HOME Menu is open, as second:seconds. The app stands still meanwhile |
| `SLEEP_AT=9.4:3` | When the console sleeps, as second:seconds. For the app to stand still, too, use `HOME_AT`. With `POWER_MENU=1` it stays awake |
| `OVERLAY=14:3/0,20:6/60000` | What the overlay sends, as second:action/value: here pause, then go to 1:00. See `src/background/protocol.h` |

## Logs

The console writes `cobalt.log` and `gpu.log` to `sdmc:/switch/ouncetube/`, and keeps the
log before as `cobalt-previous.log`. `src/loader/redact.cc`
hides IP addresses, video IDs, the names of video servers, and what follows `?` or `#` in
links. Logs from 0.12.2 and before still have all of it, so do not post those.

`src/loader/quiet.cc` lists messages of Cobalt that come at every start and mean nothing here.
They are not in the log.

`Late frame` lines say what the drawing thread did in a frame that came late during a
video (`src/sb/frame_time.cc`). A long time that is in no listed call means it waited.

To name an address from a crash report (`libcobalt+0x...`), get the unstripped library
of the same build from Cobalt's release page:

    aarch64-none-elf-addr2line -Cfie libcobalt.so 0x...

## Closing

+ stops Cobalt, then `Leave()` in `src/switch/platform.cc` gives back threads, memory and
the GPU and returns to hbloader, which opens the homebrew menu. `src/sb/leave.cc` ends
the threads that Cobalt leaves asleep. If a step hangs for 5 seconds or crashes, the
HOME Menu comes instead. kaiHEN writes what a program left behind to
`sdmc:/kaihen/nro-cleanup.txt`.

A [forwarder](https://github.com/ImDella/sw2-nro-forwarder) has its own copy of hbloader. That
one ends the process when the app returns, which the console reports as a crash. Its settings
are in the process's memory: `src/loader/forwarder.cc` looks there, and then `Leave()` asks the
console to close the app (`__nx_applet_exit_mode`). With "Return to hbmenu on exit" in the
forwarder, or from the homebrew menu, OunceTube returns as before.

## Background play

A kaiHEN plugin (`src/background`) plays the sound of the video when the app is suspended by
the HOME Menu or closed, from YouTube's HLS as a guest. Only one program has a sound output at
a time, as SW2Tide does it: while background play is on, the app sends its sound to the plugin,
1024 frames at a time (`src/sb/audio_output.cc`). When nothing has come for 45 ms, the app is
suspended, and the plugin plays its own stream from there on. Its log is `background.log` next to the app's.

When the app is back, the page (`mods/features/backgroundPlay.js`) opens the video about where the plugin
will be once it can play, by how long that took last time. The place that YouTube has saved for an account
counts more than the address. So the page changes that in YouTube's answer, and where the answer comes
another way, as it does with an account, it jumps before anything of the video is loaded. After less than
2 s in the HOME Menu it need not jump. If the video is ahead, the plugin plays exactly until there. If it is
behind, the plugin takes the app's sound without playing it (`Player::Sound`), and joins when the app has
caught up and has enough buffered. `src/sb/refill.h` makes that faster.

Nobody should see the video race there. So the picture stands still while the plugin plays another place than
the app (`AudioOutputAway`), and then dissolves into the one that belongs to the sound (`src/sb/video_decoder.cc`).
"The picture stood still" in `cobalt.log` tells for how long.

A plugin is not suspended when the console sleeps, and the console's audio puts its volume
control away before it stops the sound. So the plugin registers with `psc:m`, before audio in
the order, closes its sound output when asked, and waits 2 s after the console is awake. The
sound gets loud before that already, so it also closes it as soon as the power button is down,
and opens it again if the console stays awake. It lives in the memory of the system, where kaiHEN
needs room to reload itself: it takes 12 MB at most and leaves 16 MB. The log has both.

The sound processor has 256 buffers for all that plays on the console, and stops the console (2153-1543,
"audio") when it runs out. That was seen twice, with games that were opened and closed while the plugin played.
Why is not known. `auddmg:u` could tell how many are free, but closes the connection when it is asked (0xf601).

The plugin's server has 16 connections (`third_party/libkaihen/source/plugin_server.cpp`). An overlay
and an app that returns to the homebrew menu leave their process running, so they must close theirs, or
the 16 run out and nobody reaches the plugin any more. As others may forget it, the plugin closes the one
that was quiet for longest when they are all taken ("Connections" in the log), and `client.cc` connects again.

`src/overlay` has the controls for Ultrahand. Both are in the NRO, and the setting installs and
removes them (`src/loader/background.cc`).

## Undocking

`src/loader/screen.js` is in the NRO's `content/web/debug_backend/` and runs in the page. When the screen gets smaller, or the
limit in the settings does, it changes a playing video above that to it, and takes the larger sizes out of the quality menu;
docked again, both come back.

## Touch

Cobalt gets a tap as a press and release of a pointer, which YouTube's page understands.
It does not know swipes, so they do nothing. In the test bed, `KEYS="9:900x500"` taps.

## Voice search

YouTube's page shows its microphone button when Cobalt has a microphone
(`src/sb/microphone.cc`) and a "SoftMic" service (`src/sb/platform_service.cc`). It gets
the sound itself, 16 kHz, while it listens. `src/switch/microphone.cc` reads it through
`audin`, where the built-in one of a Switch 2 is "BuiltInHeadset"; the log lists the console's microphones and how loud each recording was. In the
test bed, `MIC=file` is what the microphone hears.

## Keyboard for comments

`src/loader/keyboard.js`, in the NRO like `screen.js`, adds "Use on-screen keyboard"
to YouTube's page for a new comment and for changing one, where the old text is there already. It asks a service of ours (`src/sb/keyboard.cc`), and the
main thread shows the console's keyboard (`src/switch/keyboard.cc`). The text then goes where
that of the voice goes. If YouTube changes that page, the button may be missing; the rest
stays. In the test bed, `TYPE=text` is what is typed.

## Starting without internet

When YouTube's page does not load, Cobalt asks through `SbSystemRaisePlatformError` what to
do. `src/sb/platform_error.cc` answers "try again" as soon as the console is online, and
now and then without that, in case the console is wrong. The splash screen stays meanwhile.

`tools/make_splash.py` makes a copy of YouTube's splash screen with `src/loader/offline.js`
in it, which shows the message (after 4 seconds offline, or 15 seconds online without an
answer). Cobalt does not run our other page scripts there. In the test bed, a run without
`NET=1` is offline.

## DRM-only formats

In guest mode YouTube can give the TV client only Widevine formats for ordinary
videos (an experiment, yt-dlp issue #12563). OunceTube has no Widevine, so
`src/loader/drm.js`, in the NRO like `screen.js`, asks YouTube for each
video a guest opens also as an Android client (`ANDROID 20.05.46`), which still
gets clear formats with URLs. The page's own request waits for that for at most
two seconds. If the page's response has only DRM formats, the clear ones go in
their place. Without them it tries the other clients, and loads the video again
when one has them; the page's error shows for a moment then. If `ANDROID` has only
DRM formats too, the video itself is protected (a movie), and it stops.

With an account signed in it does nothing. Who is watching is in the page's
storage, `yt.leanback.default::last-identity-used`; no entry means a guest.

Confirmed on the console with a long video, past 2 minutes and after skips up to
14 minutes in. Marking the page's responses as DRM-only in the test bed does not
show this: there the player stops with the error `auth`. If YouTube stops accepting
the clients, update their versions in `src/loader/drm.js`.

## TizenTube

It runs in the page from the NRO's `content/web/debug_backend/tizentube.js`. With an
empty file `no_tizentube` next to `libcobalt.img` nothing of it is active. `src/loader/page_script.cc` starts it, and lets it reach
SponsorBlock's servers, which the page's policy refuses. The addresses there are for
Cobalt 5.60.2 only; with another build OunceTube runs without it.

`tools/build-tizentube.sh` builds it. DeArrow is ours, `mods/features/deArrow.js`, as TizenTube's skips every video. It is off until someone turns it on in the settings
(`deArrow`; TizenTube's `enableDeArrow` is stored as on for people who never saw it work).
It hides a title or thumbnail until its answer is there, for at most 2.5 seconds, and never
changes one that YouTube's tile already shows on the screen. Cobalt gives a `background-image`
with a gradient back without `linear-gradient(...)`, and does not take that as a value.
It asks only for the tiles near the screen and the start of the first rows, 8 at a time, and
sends the first 4 characters of the ID's hash, which fit many videos. Thumbnails have a
setting of their own, as their server needs the video's ID.

## Files

| Path | Contents |
| --- | --- |
| `assets` | The icon: 256x256 JPEG for the NRO, and the SVG it was drawn from |
| `src/loader` | Maps, links and starts the image |
| `src/background` | The background player, a kaiHEN plugin |
| `src/overlay` | Its controls, an Ultrahand overlay |
| `src/sb` | Starboard parts that both platforms share |
| `src/switch`, `src/linux` | Platform parts |
| `third_party/cobalt25/starboard/content/fonts` | Cobalt's fonts, for the package |
| `third_party/opus` | Unchanged Opus from there |
| `third_party/libvpx` | The same; for the test bed only, where it stands in for the hardware |
| `third_party/cobalt25` | Unchanged Starboard sources from `25.lts.stable` (BSD) |
