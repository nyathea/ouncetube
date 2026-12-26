#!/bin/sh
# Builds and runs all tests in the test bed, at the same time. Output of each: build/tests/.
cd "$(dirname "$0")/.." && mkdir -p build/tests
docker run --rm --network none -e LD_LIBRARY_PATH=/w/build/mesa/lib -v "$PWD:/w" -w /w ouncevk:latest sh -c '
T="background settings rom_files platform_error keyboard microphone leave jit egl clock aac sound video input storage root memory waiter redact quiet forwarder update size"; B=build/linux
make -j5 PLATFORM=linux $(for t in $T; do echo $B/${t}_test; done) > build/tests/build.txt 2>&1 || { grep -E "error|undefined" build/tests/build.txt; exit 1; }
for t in $T; do (timeout 100 $B/${t}_test > build/tests/$t.txt 2>&1; echo "$t: exit $?") & done; wait'
