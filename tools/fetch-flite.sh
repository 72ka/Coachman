#!/bin/sh
# Fetches the speech engine Coachman bundles into third_party/flite, at a fixed commit.
set -eu
commit=6c9f20dc915b17f5619340069889db0aa007fcdc
dir=$(cd "$(dirname "$0")/.." && pwd)/third_party/flite
[ "$(cat "$dir/.coachman-commit" 2>/dev/null)" = "$commit" ] && exit 0
rm -rf "$dir"
mkdir -p "$dir"
cd "$dir"
git init -q
git fetch -q --depth 1 https://github.com/festvox/flite "$commit"
git checkout -q FETCH_HEAD
[ "$(git rev-parse HEAD)" = "$commit" ]
rm -rf .git
echo "$commit" > .coachman-commit
