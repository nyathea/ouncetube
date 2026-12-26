#!/bin/sh
# Runs the test bed for $1 seconds, without network unless NET=1. The
# buttons in $KEYS are pressed (see src/linux/keys.cc). $RUN (default "run")
# names the SD card in build/, so that several can run at the same time. The
# picture of each second (or $FRAME_MS) in which Cobalt drew goes to build/$RUN-out/frames, as PNG, and the sound to sound.wav next to it.
# $FILES is a folder to use in place of build/romfs, the files inside the NRO.
# $MIC is a file for the microphone (see src/linux/media.cc), $TYPE what is typed on
# the keyboard (see src/linux/keys.cc). $UPDATE is a folder in place of GitHub and $RATE
# its speed (see src/linux/fetch.cc). $BACKGROUND is what the background player has, $OVERLAY what the overlay sends $HOME_AT when the HOME Menu is open and $SLEEP_AT when the console sleeps (see src/linux/background.cc). $HZ is the refresh rate that the player is told.
cd "$(dirname "$0")/.."; T=$1; shift; R=${RUN:-run}; O=build/$R-out
[ "$NET" ] && N= || N="--network none"
mkdir -p build/$R $O/frames && rm -f $O/frames/*
[ -e build/$R/libcobalt.img ] || { ln -s ../run/libcobalt.img build/$R/; }
docker run --rm $N -e LD_LIBRARY_PATH=/w/build/mesa/lib -v "$PWD:/w" -e "COBALT_KEYS=$KEYS" -e COBALT_ROM_FILES=/w/${FILES:-build/romfs} -e COBALT_ROOT=/w/build/$R -e COBALT_FRAMES=/w/$O/frames -e COBALT_SOUND=/w/$O/sound.wav \
  ${FRAME_MS:+-e COBALT_FRAME_MS=$FRAME_MS} ${SIZES:+-e COBALT_SIZES=$SIZES} ${BIG:+-e COBALT_4K=$BIG} ${H264:+-e COBALT_H264=1} ${AAC:+-e COBALT_AAC=1} ${MIC:+-e COBALT_MICROPHONE=/w/$MIC} ${TYPE+-e "COBALT_KEYBOARD=$TYPE"} ${RELEASE:+-e COBALT_RELEASE=1} ${UPDATE:+-e COBALT_UPDATE=/w/$UPDATE} ${HZ:+-e COBALT_HZ=$HZ} ${BACKGROUND:+-e COBALT_BACKGROUND=$BACKGROUND} ${OVERLAY:+-e COBALT_OVERLAY=$OVERLAY} ${HOME_AT:+-e COBALT_HOME=$HOME_AT} ${SLEEP_AT:+-e COBALT_SLEEP=$SLEEP_AT} ${POWER_MENU:+-e COBALT_POWER_MENU=1} ${BACKGROUND_FAILS:+-e COBALT_BACKGROUND_FAILS=1} ${RATE:+-e COBALT_RATE=$RATE} ouncevk:latest timeout -s KILL "$T" /w/build/linux/cobalt "$@" 2>&1
echo "exit $?"
for f in $O/frames/*.ppm; do [ -f "$f" ] && sips -s format png "$f" --out "${f%.ppm}.png" >/dev/null && rm "$f"; done
