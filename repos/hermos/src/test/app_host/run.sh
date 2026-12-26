#!/bin/sh -e
# Host test of the small apps (calculator, clock, calendar, notes with PDF output). Needs only g++.
# The PDF viewer is tested on NOVA by run/hermos_app, and on the host with -DWITH_PDF and MuPDF's objects.
cd "$(dirname "$0")/../../.."
W=$(mktemp -d)
g++ -std=gnu++20 -O2 -g -fsanitize=address,undefined -Wall -Wno-misleading-indentation -Wno-unused-function \
    -Iinclude -Isrc/app/hermos_app -Isrc/app/desktop_builder -Isrc/app/desktop_builder/vendor/stb src/test/app_host/test.cc -o "$W/test"
ASAN_OPTIONS=detect_leaks=0 "$W/test" src/app/desktop_builder/assets "$W/out"
rm -r "$W"
