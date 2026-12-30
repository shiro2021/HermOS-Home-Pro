#!/bin/sh -e
# Host test of the downloads (needs g++, libcurl, python3)
cd "$(dirname "$0")"; W=$(mktemp -d); P=${PORT:-18431}
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -Wall test.cc -o "$W/test" -lcurl
python3 server.py $P & S=$!; trap 'kill $S; rm -r "$W"' EXIT; sleep 1; mkdir "$W/out"
ASAN_OPTIONS=detect_leaks=0 "$W/test" $P "$W/out"
