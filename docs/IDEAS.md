# Ideas

Additions and fixes for OunceTube, from easy to hard. Written for 0.14.1, after reading
its code, libounce's headers (20261127), TizenTube 1.15.2 and Cobalt 25's source. Ideas
marked "built" are in the code since then; the console test is still to come.

- **Easy**: a small change in one or two files.
- **Medium**: several files, or a few rounds of testing on the console.
- **Hard**: something is unknown, or other projects have to change too.

## Where to start

1. **A settings file** (8). Many of the other ideas need a place for their switch.
2. **The console's keyboard for search** (9). The comment keyboard already does most of it.
3. **Joy-Con mouse** (15). The most "Switch 2" thing on this list.
4. **120 Hz in handheld** (16). Smoother films and menus.

## Easy

### 1. Say when there is no internet (built)

Without a connection at the start, OunceTube showed the splash screen forever, also when
Wi-Fi came back. Now the splash screen says why, and YouTube loads once the console is
online. See "Starting without internet" in `DEVELOPMENT.md`.

Not the console's error window (`errorApplicationShow`): it saves an error report on the
console each time.

### 2. More memory for thumbnails (built)

128 MB instead of the 16 MB that Cobalt chose for a start in handheld, which is about a
dozen thumbnails at 1280x720. To compare on the console: scrolling back, and the
`Late frame` lines in the log.

### 3. Protect against closing by accident

One press of + closes the app, also in the middle of a video. Options: hold + for half a
second, or press it twice during a video. Better as a setting, as the single press was
wanted. In `InputUpdate()` in `src/loader/application.cc`.

### 4. Accept any controller (built)

All controllers work, not only player 1 and handheld. Still open: a single Joy-Con held
sideways needs its buttons turned.

### 5. Better logs for bug reports (built)

The log has the firmware, whether it is kaiHEN, the loader, and "guest mode" or "signed in"
at the first video. Still open: a GitHub issue template that asks for the version, the log,
and guest or signed in.

### 6. Make DeArrow work (built)

TizenTube has a setting for it, but its check is written wrong, so it skips every video.
Now titles and thumbnails work, also in search and in the player, and it is off until
someone turns it on. See "TizenTube" in `DEVELOPMENT.md`. Still open: Shorts, and the title
in the long-press menu, which stay YouTube's.

### 7. Small things

- `hidSetTouchScreenOutputRanges(1920, 1080)` before the touch screen starts. Then
  `src/loader/input.h` does not have to guess the units.
- YouTube is told the names "Cobalt homebrew" and "CobaltOunce" (`src/sb/system.cc`).
  "OunceTube" would be nicer. Test sign-in, guest mode and voice search after it, as
  YouTube may treat an unknown name differently.
- Our own texts ("Use on-screen keyboard", "Add a comment...") are only in English. The
  console's language is known already.

## Medium

### 8. Settings

First a file, `sdmc:/switch/ouncetube/settings.ini`, read at the start. Later a page in
TizenTube's settings panel, which we patch anyway. The keyboard's service
(`src/sb/keyboard.cc`) shows how the page can talk to our code. Worth having there:

| Setting | For |
| --- | --- |
| Buttons | Any button to any action: seek, captions, speed, next video |
| What + does | Close at once, hold, press twice, or nothing |
| Highest quality, handheld and docked | Slow internet, data limits, battery |
| Sound delay | Idea 10 |
| 120 Hz, mouse | Ideas 15 and 16 |
| JIT | Instead of the `no_jit` file, which should still work |
| Splash screen | YouTube's, none, or an own picture |

### 9. The console's keyboard for search

Typing on YouTube's grid of letters is slow. `src/loader/keyboard.js` already opens the
console's keyboard for comments, and search needs the same with another button. That
keyboard also has word suggestions and other languages. `ShowKeyboard()` needs its own hint
text and a shorter limit for it.

### 10. Sound options

`src/sb/audio_sink.cc` mixes all sound itself, so these stay in one place:

- **Sound delay** for Bluetooth headphones and TVs, where the voice comes after the lips.
  The video follows the clock that this file reports, so reporting later delays the video.
- **Night mode**: quiet parts louder, loud parts quieter.
- **Volume boost** for quiet videos, with a limiter so that it does not crackle.

### 11. Sound that goes on in the HOME Menu

Good for music. `appletSetFocusHandlingMode(AppletFocusHandlingMode_NoSuspend)` keeps an app
running there. To find out on the console: whether sound is still allowed, and whether the
GPU and the video decoder accept work while another screen is in front. A setting, off by
default.

### 12. After sleep

Not tested so far: putting the console to sleep in a video and waking it later. The
connections are dead by then. We do not tell Cobalt about sleep at all. The applet hooks
(`OnFocusState`, `OnResume`) can pause the video before and reload it at the same position
after, if it does not go on by itself.

### 13. USB keyboard

`hidGetKeyboardStates()` gives the keys, and Cobalt understands a normal keyboard already.
Typing in search, space to pause, arrows to move. Mostly a table from one set of key codes
to the other. The keys must not reach the log.

### 14. Tell about updates

Once a day, ask GitHub for the latest release and show "0.15 is out" in the app. TizenTube
has a finished window for this, but only looks for it when `window.h5vcc.tizentube` exists.
We could provide that object and point the window at our repository.
`https://api.github.com/` must be added to `kAllowed` in `src/loader/page_script.cc`.

Installing from inside the app is a second step: unpack next to the old files, check them,
and swap at the next start, so that a lost connection cannot leave half an update.

## Taking more from the Switch 2

### 15. Joy-Con mouse (medium)

Slide a Joy-Con on the table to point, press to click, use its stick to scroll.

- libounce: `padPointerInitialize()` and `padPointerUpdate()` give position, buttons and
  scrolling. A USB mouse comes through the same service (`hidGetStandardMouseNmouseHandle()`).
- Cobalt: it knows mouse movement and the wheel. We only send touch now
  (`SendTouch()` in `src/loader/application.cc`).
- YouTube: its page has code for TVs with a pointer remote, behind settings that seem to be
  off for us. Whether it can be switched on is the open question, and the test bed can
  answer it.
- We have to draw the pointer, and hide it when the mouse is not in use.

### 16. 120 Hz and VRR in handheld (medium)

Films have 24 pictures a second, which do not divide evenly into 60, so they judder
slightly. At 120 Hz each one stays for exactly 5 refreshes. Menus could move twice as
smoothly.

- `nwindowSetFrameRates(window, 0, 0, true)` asks for it. libounce says it works on the
  console's screen, and the OunceVK build we use already follows that setting.
- Cobalt limits itself to one picture per 16 ms. Its graphics extension
  (`GetMinimumFrameIntervalInMilliseconds`) can lower that to 8.
- `src/sb/video_decoder.cc` tells the player that the screen has 60 Hz. It must give the
  real rate (`vi2QueryDisplayRefreshRate`).
- It costs battery. One way is 120 Hz only for 24 and 25 fps videos, as TizenTube's "Auto
  Frame Rate" does. That setting also waits for `window.h5vcc.tizentube` (idea 14).

120 fps for the videos themselves is not possible: the decoder stops at 60.

### 17. AV1 (medium)

libounce's decoder takes it, and it needs less data than VP9 at the same quality. That is
mainly good for slow Wi-Fi. It needs the tiled output that we already use for 4K VP9, a
line in `src/sb/media_support.cc`, and the codec added to the decoder and the test bed. The
speed limit is the same as for VP9, so it does not bring 4K60.

### 18. Faster and steadier network (medium)

libounce's default lets each TCP connection hold 256 KB. With 100 ms to the server that is
about 20 Mbit/s, close to what 4K needs. Larger values for `tcp_rx_buf_max_size` in
`src/switch/platform.cc` may help far from a server; the UDP buffer matters if YouTube uses
QUIC. Measure with "Stats for nerds" before and after, as the console may refuse large
values.

### 19. Faster start (medium)

Measure first: the log has times for each step. Then try:

- **Larger disk cache.** Cobalt gets 24 MB in total, with 3 MB for compiled scripts and
  nothing for images. YouTube's scripts alone are several MB. The page can change the
  shares through `h5vcc.storage`, and the total is one constant of ours.
- **CPU boost** (`appletSetCpuBoostMode`) until the home page shows. It slows the GPU down
  meanwhile, and it is not known what it does on a Switch 2.

### 20. Video without copies (hard)

Each picture goes from the decoder to our memory and then to the GPU. On the console the
first copy takes 0.6 ms at 1080p and 4 ms at 4K. If the GPU read the decoder's memory
directly, both would go away, which saves battery and leaves more time for menus over a 4K
video.

The driver has code to import memory, but nobody has tried it with the decoder's pictures.
Start with a small separate program that shows one decoded picture this way.

### 21. HDR (hard)

The decoder can output HDR for VP9 and AV1, and libounce can ask whether the screen has it.
In the way: OunceVK's window only offers normal colors, libounce has no known call that
switches the display to HDR, and Cobalt would have to draw menus and video together in HDR.
OunceVK comes first here, and OunceTube last.

### 22. GameShare: watch together (hard)

libounce can host a session (`gameshareHostCreate`) that shows our screen on up to three
other consoles nearby. Guests' buttons could pause and skip too. Unknown: whether the
service accepts homebrew, how it goes together with 4K and the decoder's memory, and whether
our sound is included or has to be sent separately (`stplWriteGuestAudio`).

### 23. 5.1 sound (hard)

We tell YouTube that there are two channels. A docked console can output more, but whether
`audout` gives an app six channels on a Switch 2 has to be tried. The mixer, the Opus and
AAC parts and `SbAudioSinkGetMaxChannels()` are all written for two. Few videos have it.

### 24. 360° videos with motion controls (hard)

Cobalt can draw 360° video, and the port does not turn it off. First see whether YouTube
offers it to us. If so, the right stick or the console's motion sensors could look around.

## Larger projects

### 25. Casting from the phone (hard)

"Link with TV code" is YouTube's own way and should be tried first. What is missing is
OunceTube showing up by itself under the cast button on the same Wi-Fi. This Cobalt build
has no server for that (DIAL), so we would have to write one and connect it to the page.

### 26. Tests on GitHub (medium)

The workflow only builds. The tests need the arm64 Linux image, and GitHub has arm64
machines for public projects. A run once a week could also check what breaks when YouTube
changes something: the comment button, the Android version in `drm.js`, and TizenTube's
patches. YouTube may block GitHub's addresses, so a failure there has to be only a warning.

### 27. Easier Cobalt updates (medium)

`src/loader/page_script.cc` has addresses that fit only Cobalt 5.60.2. With any other
build, TizenTube, the keyboard and the guest fix are off. A tool could look up the same
names in the unstripped library, which Google publishes, and write the table. Then an
update is one command and a test.

## Known leftovers

From earlier console logs; none of them stops anything:

- About 0.3 s without a new picture when changing videos.
- A few dropped frames about a second after a live stream starts.
- The "running" value in `Late frame` lines is always 0 on the console.

## Not worth trying

- **4K60 and 8K**: the video hardware takes 4K30 or 1440p60 at most.
- **Movies with DRM**: they need Widevine, which we do not have.
- **Swipes**: tried, felt bad, removed.
- **A clock, dimming, hiding watched videos, theme colors, chapters**: TizenTube has them.
