#!/bin/sh
# Publishes a version: tools/release.sh 0.13.0
# Sets the version, commits, tags and pushes; GitHub then builds and publishes it.
set -e
cd "$(dirname "$0")/.."; V=$1
fail() { echo "$1" >&2; exit 1; }
echo "$V" | grep -qE '^[0-9]+\.[0-9]+(\.[0-9]+)?$' && [ $# = 1 ] || fail "Usage: tools/release.sh 0.13.0"
[ -z "$(git status --porcelain)" ] || fail "Commit your changes first."
[ "$(git branch --show-current)" = main ] || fail "Not on the main branch."
git fetch -q origin main --tags
git merge-base --is-ancestor origin/main HEAD || fail "GitHub has newer commits. Pull first."
! git rev-parse -q --verify "refs/tags/v$V" >/dev/null || fail "v$V exists already."
if [ "$(cat VERSION)" != "$V" ]; then
  echo "$V" > VERSION
  git commit -q -m "Version $V" VERSION
fi
git tag "v$V"
git push --atomic origin main "v$V"
echo "Building $V: https://github.com/nyathea/ouncetube/actions"
