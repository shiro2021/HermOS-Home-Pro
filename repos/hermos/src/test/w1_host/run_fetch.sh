#!/bin/sh
# Host test of page_fetch's download code (needs g++, python3, and libcurl's headers)
set -e
dir=$(cd "$(dirname "$0")" && pwd)
bin=$(mktemp -d); trap 'kill $srv 2>/dev/null; rm -rf "$bin"' EXIT
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra \
    -I"$dir/../../../include" "$dir/fetch.cc" -lcurl -o "$bin/fetch"
python3 "$dir/fetch_server.py" & srv=$!
sleep 1
"$bin/fetch" "$@"
