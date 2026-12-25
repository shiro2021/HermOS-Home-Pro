#!/bin/sh
# Host test of Shiro's knowledge: is it complete, and does it answer real questions? run.sh [-v]
set -e
dir=$(cd "$(dirname "$0")" && pwd); repo="$dir/../../.."
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
python3 "$dir/kb_test.py" "$repo"
python3 "$repo/tools/shiro-brain/build_kb.py" "$repo" "$tmp"
g++ -std=gnu++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra "$dir/test.cc" -o "$tmp/test"
"$tmp/test" "$tmp/kb.txt" "$dir/questions.txt" "$@"
