#!/bin/sh
# Uses a package as its reader would, on a system that has nothing but a Vulkan driver.
# usage: check.sh <archive>
set -eu
mkdir /tmp/new && cd /tmp/new
tar -xzf "$1"
cd kiln-*
export PATH="$PWD:$PATH" HOME=/tmp/home
# All that a new user does, following the README
kiln new games/orbit
kiln validate --project games/orbit
kiln test --project games/orbit
kiln capture /tmp/shot.png --size 320x180 --project games/orbit
kiln export /tmp/orbit --project games/orbit
test -x /tmp/orbit/orbit
test -s /tmp/orbit/licenses.txt
for game in games/*/; do
    kiln validate --project "$game"
done
kiln test --project games/blocks
