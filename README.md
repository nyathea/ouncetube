<img src="assets/icon.svg" width="128" alt="">

# OunceTube

A YouTube TV client for a Switch 2 with kaiHEN. It runs YouTube's official Cobalt
25 LTS (`libcobalt.so`, Evergreen arm64) as homebrew, with a loader and a Starboard
15 port. Not made or endorsed by YouTube, Google or Nintendo.

- VP9 and H.264 up to 1080p60, SDR, on the video hardware; Opus and AAC sound;
  live streams. H.264 has run in the test bed only so far.
- Sign-in, which stays; controllers.
- TizenTube: ad blocking, SponsorBlock, playback speed and more.

| Button | Does |
| --- | --- |
| A, B | Select, back |
| D-pad, sticks | Move |
| Left stick pressed in | TizenTube's settings |
| Right stick pressed in | Playback speed |

HOME closes it. `sdmc:/switch/ouncetube/storage/` holds the sign-in, unencrypted:
do not share that folder, nor the logs, which can hold your IP address.

## Building

These go next to this folder, and are not part of it:

| Folder | What |
| --- | --- |
| `../cobalt-prebuilt/crx` | The official Cobalt 5.60.2 build, unpacked (arm64, sbversion 15, qa) |
| `../FFmpeg` | FFmpeg's port to Switch 2 |
| `../TizenTube` | TizenTube 1.15.2 |
| `../ai-refs/ouncevk` | OunceVK, for the test bed's OpenGL ES |

It also takes the ounce devkit, and Docker with an image named `ouncevk:latest`.

- `tools/build-mesa-linux.sh`, once, builds the OpenGL ES of the test bed from
  `../ai-refs/ouncevk`.
- `tools/build-ffmpeg.sh`, once, builds FFmpeg's AAC decoder from `../FFmpeg`, the
  Switch 2 port. LGPL 2.1 or later: who shares the NRO must also offer FFmpeg's
  source and what it takes to relink.
- `tools/build-tizentube.sh` builds TizenTube from `../TizenTube`, which it does not
  change. `make dist` does so too. NPM's packages come from its cache; `NPM_ONLINE=1`
  downloads them.
- `tools/build.sh` builds the NRO and the Linux test bed (Docker).
- `make dist` fills `dist/ouncetube`, which goes to `sdmc:/switch/`.
- `Late frame` lines in the log say what the drawing thread did in a frame that
  came late during a video (`src/sb/frame_time.cc`). A long time that is neither
  running nor in a listed call means that it waited.
- `tools/run-linux.sh 20` runs Cobalt in the test bed; `NET=1` gives it network.
  Pictures and sound go to `build/run-out`. `RUN=name` uses another SD card,
  so that several can run at once. `H264=1` allows only H.264, and checks its form;
  `AAC=1` allows only AAC sound.
  `KEYS=8:A,10:Down/2000` presses buttons.
  Files follow the SD card's rules there (`src/linux/files.cc`).
- `tools/test.sh` runs the tests.

The console writes `sdmc:/switch/ouncetube/cobalt.log` and keeps the one
before as `cobalt-previous.log`. `storage/` holds the sign-in, unencrypted. To name an address
from a crash report (`libcobalt+0x...`):

    aarch64-none-elf-addr2line -Cfie ../cobalt-prebuilt/symbols/libcobalt.so 0x...

TizenTube runs in the page from `content/web/debug_backend/tizentube.js`; without
that file nothing of it is active. The left stick, pressed in, opens its settings,
and the right one the playback speed. `src/loader/page_script.cc` starts it, and
lets it reach SponsorBlock's servers, which the page's policy refuses. The
addresses there are for Cobalt 5.60.2 only; another build runs without it.
TizenTube is GPL-3.0-only: who shares the package must offer its source, with
the changes `tools/build-tizentube.sh` makes.

Up to 0.11 the folder was `/switch/cobalt-ounce`. The first start moves its sign-in
and settings over; nothing else there is used.

| Path | Contents |
| --- | --- |
| `assets` | The icon: 256x256 JPEG for the NRO, and the SVG it was drawn from |
| `src/loader` | Maps, links and starts the image |
| `src/sb` | Starboard parts that both platforms share |
| `src/switch`, `src/linux` | Platform parts |
| `third_party/cobalt25/starboard/content/fonts` | Cobalt's fonts, for the package |
| `third_party/opus` | Unchanged Opus from there |
| `third_party/libvpx` | The same; for the test bed only, where it stands in for the hardware |
| `third_party/cobalt25` | Unchanged Starboard sources from `25.lts.stable` (BSD) |

## License

Copyright (C) 2026 nyathea. OunceTube is free software under the GNU General Public
License, version 3 only (`LICENSE`), without any warranty.

What is in `third_party` keeps its own licenses, which are there with it: Cobalt's
Starboard, Opus and libvpx (BSD), and the fonts (`LICENSES.txt`). FFmpeg is LGPL 2.1 or
later and TizenTube GPL-3.0-only; both come from their own folders.

## Credits

- nyathea: OunceTube
- The Cobalt Authors (Google): Cobalt and Starboard
- reisxd and contributors: TizenTube
- The FFmpeg developers: the AAC decoder; and who ported FFmpeg to Switch 2
- Xiph.Org and contributors: Opus
- The WebM project: libvpx, in the test bed only
- The kaiHEN, libounce and libnx developers: what homebrew on Switch 2 stands on
- Ajay Ramachandran and contributors: SponsorBlock and its data

None of them made or endorse OunceTube, nyathea aside.
