<img src="assets/icon.svg" width="128" alt="">

# OunceTube

A YouTube Smart TV client for a Switch 2 using kaiHEN. It runs YouTube's official Cobalt
25 LTS (`libcobalt.so`, Evergreen arm64) as homebrew, with a loader and a Starboard
15 port. Not made or endorsed by Google or Nintendo.

- 4K when docked, if the TV and the console's TV settings have it, and 1080p handheld;
  a playing video changes with it;
- VP9 up to 4K30 or 1440p60, and H.264 up to 1080p60, SDR, on the video hardware; Opus and
  AAC sound;
  live streams.
- Voice search with the console's microphone: the button next to the search bar. YouTube asks
  first, as it gets the recording.
- "Use on-screen keyboard" for a comment, next to YouTube's phone and voice: it opens the
  console's own keyboard.
- TizenTube, as [OunceTube Injector](https://github.com/nyathea/OunceTube-Injector): ad blocking, SponsorBlock, DeArrow (off at first), playback speed and more.

## Installing

Unpack the zip from [Releases](https://github.com/nyathea/ouncetube/releases) onto the
root of the SD card, then start OunceTube from the homebrew menu. The sign-in stays when
you do the same with a newer version.

From 0.15.0 on it updates itself: it asks GitHub for a newer version when it starts, tells
you, and installs it if you want. "Check for updates" is also at the end of the settings.

It is two files in `switch/ouncetube`: `ouncetube.nro` and `libcobalt.img`. The folders
`content` and `licenses` there are from 0.14.1 and before, and can be deleted. To run
without TizenTube, put an empty file `no_tizentube` next to them.

## Using it

Press the left stick for the settings, which are TizenTube's and some more. In Video Player
Settings are the highest quality when docked (handheld has up to 1080p) and a sound delay for
headphones or a TV whose sound is late.

Press + to close OunceTube and go back to the homebrew menu. It asks first.

The touch screen works for taps: on videos, buttons and a video's progress bar.

## Building

With [Docker](https://docs.docker.com/get-docker/) and git, on Linux, macOS or WSL:

```sh
git clone https://github.com/nyathea/ouncetube
cd ouncetube
./build.sh
```

The result is `dist/ouncetube-VERSION.zip`. The first build downloads the toolchain and
everything else, and takes a while. If the
[Switch 2 devkit](https://github.com/ouncebrew/ounce-devkit) and Node.js are installed,
it uses those instead of Docker.

For tests and debugging, see [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

## License

Copyright (C) 2026 nyathea. OunceTube is free software under the GNU General Public
License, version 3 only (`LICENSE`), without any warranty.

What is in `third_party` keeps its own licenses, which are there with it: Cobalt's
Starboard, Opus and libvpx (BSD), and the fonts (`LICENSES.txt`). FFmpeg is LGPL 2.1 or
later and OunceTube Injector, our TizenTube, GPL-3.0-only; `tools/deps.sh` and `.gitmodules` say where from. The NRO has all of
these texts inside, in `licenses`.

## Credits

- nyathea: OunceTube developer
- The Cobalt Authors (Google): Cobalt and Starboard
- reisxd and contributors: TizenTube
- The FFmpeg developers: the AAC decoder; and Souldbminer whose FFmpeg ounce port was used for this project
- Xiph.Org and contributors: Opus
- The WebM project: libvpx, in the test bed only
- Ouncebrew contributors: for KaiHEN, which makes this all possible
- Ajay Ramachandran and contributors: SponsorBlock, DeArrow and their data
