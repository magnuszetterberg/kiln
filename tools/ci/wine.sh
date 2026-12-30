#!/bin/sh
# Runs a program for Windows for ctest. The first one also starts helpers of Wine, which keep its
# output open after it ends, and ctest would wait for them. So they get a file instead.
output=$(mktemp)
wine "$@" >"$output" 2>&1
code=$?
cat "$output"
rm -f "$output"
exit $code
