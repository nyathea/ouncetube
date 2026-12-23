#!/bin/sh
# Builds only FFmpeg's AAC decoder, from deps/FFmpeg (the Switch 2
# port, github.com/ouncebrew/FFmpeg), for the console and the test bed, or only for
# the one named. Nothing is written there.
# Without --enable-gpl, so LGPL 2.1 or later. Run once, and after an update of it.
set -e
cd "$(dirname "$0")/.."; W=$PWD; F=$(cd "${FFMPEG_SOURCE:-deps/FFmpeg}" && pwd)
ARGS="--disable-everything --disable-autodetect --disable-programs --disable-doc --disable-debug
  --disable-avdevice --disable-avformat --disable-avfilter --disable-swscale --disable-swresample --disable-network
  --enable-static --disable-shared --enable-pic --enable-decoder=aac"
ARGS=$(echo $ARGS)  # One line.
mkdir -p build/ffmpeg-switch build/ffmpeg-linux
[ "$1" = switch ] || docker run --rm --network none -v "$W:/w" -v "$F:/ffmpeg:ro" -w /w/build/ffmpeg-linux ouncevk:latest sh -c \
  "git config --global --add safe.directory /ffmpeg; /ffmpeg/configure --prefix=/w/build/ffmpeg-linux/out $ARGS && make -j4 && make install" > build/ffmpeg-linux.txt 2>&1 & P=$!
D=${DEVKITPRO:-/opt/devkitpro}
[ "$1" = linux ] || (cd build/ffmpeg-switch && PATH="$D/devkitA64/bin:$PATH" && "$F/configure" --prefix="$W/build/ffmpeg-switch/out" $ARGS \
  --cross-prefix=aarch64-none-elf- --enable-cross-compile --arch=aarch64 --cpu=cortex-a78c --target-os=horizon --disable-runtime-cpudetect \
  --extra-cflags="-D__SWITCH__ -D__SWITCH2__ -D_GNU_SOURCE -mcpu=cortex-a78c+crypto -mtp=soft -fPIC -ffunction-sections -I$D/libounce/include" \
  --extra-ldflags="-specs=$D/libounce/switch.specs -fPIE -mtp=soft -L$D/libounce/lib" && make -j4 && make install) > build/ffmpeg-switch.txt 2>&1 \
  && echo "switch: ok" || { echo "switch: FAILED"; tail -5 build/ffmpeg-switch.txt; exit 1; }
[ "$1" = switch ] || { wait $P && echo "linux: ok" || { echo "linux: FAILED, see build/ffmpeg-linux.txt"; exit 1; }; }
