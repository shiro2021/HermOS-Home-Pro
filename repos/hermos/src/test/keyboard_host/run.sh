#!/bin/sh
# Host test of the keyboard layouts: run.sh <genode source tree>
H=$(cd "$(dirname "$0")/../../.." && pwd); G=${1:?genode source tree}; T=$(mktemp -d); mkdir -p "$T/input" "$T/util"
# Genode's own list of key codes, without the parts that need base
python3 - "$G/repos/os/include/input/keycodes.h" > "$T/input/keycodes.h" <<'P'
import re, sys
s = open(sys.argv[1]).read()
names = list(dict.fromkeys(re.findall(r'\bKEY_[A-Z0-9_]+\b', s)))
print('#pragma once\nnamespace Input { enum Keycode {', ', '.join(names), '}; }')
P
printf '#pragma once\n#include <cstring>\nnamespace Genode { using ::strcmp; }\n' > "$T/util/string.h"
g++ -std=gnu++20 -Wall -I"$T" -I"$H/include" "$(dirname "$0")/test.cc" -o "$T/t" && "$T/t"
