#!/bin/sh
# Publishes a version: tools/release.sh 0.13.0, or tools/release.sh 0.13.0 --jitless
# if V8 should not compile JavaScript (slower) in it.
# Sets the version, commits, tags and pushes; GitHub then builds and publishes it.
set -e
cd "$(dirname "$0")/.."; V=$1
fail() { echo "$1" >&2; exit 1; }
echo "$V" | grep -qE '^[0-9]+\.[0-9]+(\.[0-9]+)?$' && [ $# -le 2 ] || fail "Usage: tools/release.sh 0.13.0 [--jitless]"
case "$2" in
  "") JIT=on ;;
  --jitless) JIT=off ;;
  *) fail "Not an option: $2. There is only --jitless." ;;
esac
[ -z "$(git status --porcelain)" ] || fail "Commit your changes first."
[ "$(git branch --show-current)" = main ] || fail "Not on the main branch."
git fetch -q origin main --tags
git merge-base --is-ancestor origin/main HEAD || fail "GitHub has newer commits. Pull first."
! git rev-parse -q --verify "refs/tags/v$V" >/dev/null || fail "v$V exists already."
if [ "$(cat VERSION)" != "$V" ] || [ "$(cat JIT)" != "$JIT" ]; then
  echo "$V" > VERSION
  echo "$JIT" > JIT
  git commit -q -m "Version $V, JIT $JIT" VERSION JIT
fi
git tag "v$V"
git push --atomic origin main "v$V"
echo "Building $V with JIT $JIT: https://github.com/nyathea/ouncetube/actions"
