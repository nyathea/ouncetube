#!/bin/sh
# Builds both platforms: the test bed in the ounce-devkit container, and the NRO.
cd "$(dirname "$0")/.." && mkdir -p build
docker run --rm --network none -v "$PWD:/w" -w /w ouncevk:latest make -k -j5 PLATFORM=linux > build/linux.txt 2>&1 &
make -k -j5 PLATFORM=switch > build/switch.txt 2>&1 && echo "switch: ok" || echo "switch: FAILED, see build/switch.txt"
wait $! && echo "linux: ok" || echo "linux: FAILED, see build/linux.txt"
