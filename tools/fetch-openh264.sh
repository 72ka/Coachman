#!/bin/sh
# Fetches the H.264 encoder Coachman bundles into third_party/openh264, at a fixed commit.
set -eu
commit=652bdb7719f30b52b08e506645a7322ff1b2cc6f # v2.6.0
dir=$(cd "$(dirname "$0")/.." && pwd)/third_party/openh264
[ "$(cat "$dir/.coachman-commit" 2>/dev/null)" = "$commit" ] && exit 0
rm -rf "$dir"
mkdir -p "$dir"
cd "$dir"
git init -q
git fetch -q --depth 1 https://github.com/cisco/openh264 "$commit"
git checkout -q FETCH_HEAD
[ "$(git rev-parse HEAD)" = "$commit" ]
rm -rf .git
echo "$commit" > .coachman-commit
