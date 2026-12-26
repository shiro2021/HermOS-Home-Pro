#!/bin/bash
#
# Put HermOS's own GRUB EFI binary and boot-partition configuration onto a HermOS system
# disk image (in place):
#
#   hermos-grub.sh IMAGE
#
# Genode's image/disk tool writes a GRUB 2.12 EFI binary (alex-ab/g2fg) whose built-in
# module set has no `search` and no `chain`. Its boot-partition grub.cfg therefore loads
# HermOS from partition number 3 of the boot disk, and nothing else can be offered. For
# installing next to other systems (V10.6) HermOS needs both:
#
#   - search: find the GENODE partition by its boot loader file, at any partition number
#   - chain:  offer Windows Boot Manager in the menu when one is on a disk
#
# This script builds an x86_64 EFI GRUB 2.12 with those modules from Ubuntu 24.04's
# grub-efi-amd64-bin (unpacked, not installed), and replaces efi/boot/bootx64.efi and
# boot/grub/grub.cfg on the image's ESP (partition named GRUB2) with mtools. The legacy
# BIOS path (BIOSBOOT core.img + i386-pc modules) is unchanged; esp-grub.cfg keeps
# Genode's original branch for it. Every other byte of the image stays as it was.
#
# Needs: apt-get (download only), dpkg-deb, mtools, python3.
#
set -euo pipefail

img=${1:?usage: hermos-grub.sh IMAGE}
here=$(cd "$(dirname "$0")" && pwd)
cfg=$here/esp-grub.cfg

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# GRUB 2.12 EFI tools and modules from Ubuntu's archive (no root needed)
(cd "$work" && apt-get download grub-efi-amd64-bin grub-common >/dev/null)
for d in "$work"/*.deb; do dpkg-deb -x "$d" "$work/root"; done
mkimage=$work/root/usr/bin/grub-mkimage
mods=$work/root/usr/lib/grub/x86_64-efi
version=$(dpkg-deb -f "$work"/grub-efi-amd64-bin_*.deb Version)

"$mkimage" -d "$mods" -O x86_64-efi -p /boot/grub -o "$work/bootx64.efi" \
	part_gpt part_msdos fat ext2 normal configfile search search_fs_file regexp \
	multiboot2 gzio all_video efi_gop efi_uga gfxterm gfxterm_background png font \
	chain echo test sleep loadenv

# byte offset of the ESP (GPT partition named GRUB2)
esp=$(python3 - "$img" <<'EOF'
import struct, sys
with open(sys.argv[1], "rb") as f:
    f.seek(512); h = f.read(92)
    if h[:8] != b"EFI PART": sys.exit("no GPT")
    lba, n, size = struct.unpack_from("<QII", h, 72)
    f.seek(lba * 512)
    for _ in range(n):
        e = f.read(size)
        if e[56:128].decode("utf-16-le").rstrip("\0") == "GRUB2":
            print(struct.unpack_from("<Q", e, 32)[0] * 512); break
    else: sys.exit("no partition named GRUB2")
EOF
)

mcopy -o -i "$img@@$esp" "$work/bootx64.efi" ::efi/boot/bootx64.efi
mcopy -o -i "$img@@$esp" "$cfg"              ::boot/grub/grub.cfg
# GRUB's environment block, exactly 1024 bytes: which system area to start (see esp-grub.cfg).
# The installer and the updater find it by its first line and rewrite it in place.
python3 -c 'import sys; b=b"# GRUB Environment Block\nactive=a\n"; sys.stdout.buffer.write(b.ljust(1024,b"#"))' > "$work/grubenv"
mcopy -o -i "$img@@$esp" "$work/grubenv"     ::boot/grub/grubenv

# read back
mcopy -i "$img@@$esp" ::efi/boot/bootx64.efi "$work/check.efi"
mcopy -i "$img@@$esp" ::boot/grub/grub.cfg   "$work/check.cfg"
cmp "$work/bootx64.efi" "$work/check.efi"
cmp "$cfg" "$work/check.cfg"
echo "hermos-grub: GRUB $version (search, chain) on the ESP of $img, $(stat -c %s "$work/bootx64.efi") bytes"
