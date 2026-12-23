#!/bin/sh
#
# Test the web engine on the development host, no Genode tool chain needed
#
#   run.sh               unit tests with memory and undefined-behavior checks
#   run.sh fuzz [secs]   fuzzing, needs clang++ with libFuzzer
#
set -e
dir=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp -d)
flags="-Wall -Wextra -g -I$dir/../../../include"

${CXX:-g++} -std=gnu++20 $flags -Werror -O1 -fsanitize=address,undefined "$dir/test.cc" -o "$out/test"
"$out/test"
${CXX:-g++} -std=gnu++20 $flags -O2 "$dir/distill.cc" -o "$out/distill"
"$out/distill" "$dir/../../../run/w1_sample.html" https://shop.example/ "Was kostet Holzfaser?"

if [ "$1" = fuzz ]; then
	clang++ -std=c++20 $flags -O2 -fsanitize=fuzzer,address,undefined \
	        -fno-sanitize-recover=all "$dir/fuzz.cc" -o "$out/fuzz"
	mkdir "$out/corpus"
	"$out/fuzz" -max_total_time="${2:-60}" -max_len=8000 "$out/corpus"
fi
