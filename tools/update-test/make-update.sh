#!/bin/bash
# make-update.sh SYSTEM.img VERSION FILENAME NEWS.txt OUTDIR
# The two release files of the online update: the system partition of the installed-system image, and
# its description. NEWS.txt: up to three lines, 87 characters each, shown on System > Updates.
set -euo pipefail
img=$1 ver=$2 name=$3 news=$4 out=$5
read -r first count < <(python3 - "$img" <<'P'
import struct, sys
f = open(sys.argv[1], "rb"); f.seek(512); h = f.read(92); assert h[:8] == b"EFI PART"
lba, n, size = struct.unpack_from("<QII", h, 72); f.seek(lba * 512)
for _ in range(n):
    e = f.read(size)
    if e[56:128].decode("utf-16-le").rstrip("\0") == "GENODE":
        a, b = struct.unpack_from("<QQ", e, 32); print(a, b - a + 1); break
else: sys.exit("no partition named GENODE")
P
)
mkdir -p "$out"
dd if="$img" of="$out/$name" bs=1M iflag=skip_bytes,count_bytes skip=$((first * 512)) count=$((count * 512)) status=none
{ echo "HERMOS-UPDATE 1"; echo "version=$ver"; echo "file=HermOS-V$ver/$name"
  echo "size=$(stat -c %s "$out/$name")"; echo "sha256=$(sha256sum "$out/$name" | cut -d' ' -f1)"
  head -3 "$news" | sed 's/^/news=/'; } > "$out/hermos-update.txt"
cat "$out/hermos-update.txt"
