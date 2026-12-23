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

## Installing

Unpack the zip from [Releases](https://github.com/nyathea/ouncetube/releases) onto the
root of the SD card, then start OunceTube from the homebrew menu. To update, do the
same again. The sign-in stays.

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

To publish a release, run `tools/release.sh 0.13.0` with the new version. For tests and
debugging, see [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

## License

Copyright (C) 2026 nyathea. OunceTube is free software under the GNU General Public
License, version 3 only (`LICENSE`), without any warranty.

What is in `third_party` keeps its own licenses, which are there with it: Cobalt's
Starboard, Opus and libvpx (BSD), and the fonts (`LICENSES.txt`). FFmpeg is LGPL 2.1 or
later and TizenTube GPL-3.0-only; `tools/deps.sh` says where from.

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
