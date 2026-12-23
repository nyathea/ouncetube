#!/bin/sh
# Builds everything for the SD card: dist/ouncetube-VERSION.zip. The first time it
# also downloads what it needs, into deps/. Uses the Switch 2 devkit and npm if they
# are installed, else Docker. DOCKER=1 always uses Docker. JIT=on or JIT=off overrides
# the file JIT.
set -e
cd "$(dirname "$0")"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
if [ "$DOCKER" ] || [ ! -e "$DEVKITPRO/libounce/switch2_rules" ] || ! command -v npm >/dev/null; then
  [ "$IN_DOCKER" ] && { echo "The image lacks the devkit or npm"; exit 1; }
  command -v docker >/dev/null || { echo "Install Docker, or the Switch 2 devkit and Node.js. See README.md."; exit 1; }
  IMAGE=${IMAGE:-ouncetube-build}
  [ "$IMAGE" = ouncetube-build ] && docker build -t "$IMAGE" - < tools/Dockerfile
  exec docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -e IN_DOCKER=1 -e JIT -v "$PWD:/w" -w /w "$IMAGE" ./build.sh
fi
JOBS=$(getconf _NPROCESSORS_ONLN)
tools/fetch.sh
[ -e build/ffmpeg-switch/out/lib/libavcodec.a ] || tools/build-ffmpeg.sh switch
make -j"$JOBS" PLATFORM=switch
make zip PLATFORM=switch
