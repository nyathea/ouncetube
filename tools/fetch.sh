#!/bin/sh
# Gets FFmpeg, libultrahand and Cobalt into deps/, at the versions in tools/deps.sh, and the
# submodule, OunceTube Injector. What is already there stays.
set -e
cd "$(dirname "$0")/.."; . tools/deps.sh; mkdir -p deps

checkout() {  # name url commit
  [ "$(git -C "deps/$1" rev-parse HEAD 2>/dev/null)" = "$3" ] && [ -e "deps/$1/.git" ] && return
  echo "Getting $1"
  [ -e "deps/$1/.git" ] || git init -q "deps/$1"
  git -C "deps/$1" fetch -q --depth 1 "$2" "$3"
  git -C "deps/$1" -c advice.detachedHead=false checkout -q FETCH_HEAD
}
checkout FFmpeg "$FFMPEG_URL" "$FFMPEG_COMMIT"
checkout libultrahand "$ULTRAHAND_URL" "$ULTRAHAND_COMMIT"
git submodule update --init || { echo "OunceTube Injector is missing. Get OunceTube with git clone, not as a zip." >&2; exit 1; }

if [ "$(cat deps/cobalt/SHA256 2>/dev/null)" != "$COBALT_SHA256" ]; then
  echo "Getting Cobalt"
  curl -fsSL --retry 3 -o deps/cobalt.crx "$COBALT_URL"
  python3 -I - deps/cobalt.crx "$COBALT_SHA256" <<'PY'
import hashlib, shutil, sys, zipfile
path, expected = sys.argv[1:]
actual = hashlib.sha256(open(path, "rb").read()).hexdigest()
if actual != expected: sys.exit(f"Cobalt's checksum is wrong: {actual}")
shutil.rmtree("deps/cobalt", ignore_errors=True)
zipfile.ZipFile(path).extractall("deps/cobalt")
open("deps/cobalt/SHA256", "w").write(expected)
PY
  rm deps/cobalt.crx
fi
