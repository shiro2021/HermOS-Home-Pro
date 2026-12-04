#!/usr/bin/env python3
"""Set the GRUB video mode of a HermOS system disk image (in place).

  set-grub-gfxpayload.py IMAGE [MODES]

Genode's image/disk tool writes /boot/grub/grub.cfg with "set gfxpayload=auto"
onto the ext2 partition named GENODE. Under UEFI that keeps the firmware's
default mode (QEMU/OVMF: 1280x800), so an installed HermOS came up smaller than
the live ISO, whose grub.cfg asks for 1536x1024 first. This tool replaces the
gfxpayload line with the same mode list as repos/hermos/tools/iso/grub.cfg.

It edits only that one file, with debugfs (e2fsprogs), inside the GENODE
partition of the image; the partition table and every other byte stay as they
were. Exit status 0 = changed and read back, 1 = error.
"""
import os, re, shutil, struct, subprocess, sys, tempfile, uuid

ISO_CFG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "iso", "grub.cfg")


def iso_modes():
    for line in open(ISO_CFG):
        m = re.match(r"\s*set\s+gfxpayload=(\S+)", line)
        if m:
            return m.group(1)
    raise SystemExit(f"no gfxpayload line in {ISO_CFG}")


def genode_partition(img):
    with open(img, "rb") as f:
        f.seek(512)
        hdr = f.read(92)
        if hdr[:8] != b"EFI PART":
            raise SystemExit(f"{img}: no GPT header")
        lba, count, size = struct.unpack_from("<QII", hdr, 72)
        f.seek(lba * 512)
        for _ in range(count):
            e = f.read(size)
            if e[:16] == b"\0" * 16:
                continue
            name = e[56:128].decode("utf-16-le").rstrip("\0")
            first, last = struct.unpack_from("<QQ", e, 32)
            if name == "GENODE":
                return first * 512, (last - first + 1) * 512
    raise SystemExit(f"{img}: no partition named GENODE")


def debugfs(part, request, write=False):
    args = ["debugfs"] + (["-w"] if write else []) + ["-R", request, part]
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit(f"debugfs {request!r} failed: {r.stderr.strip()}")
    return r.stdout


def main():
    if len(sys.argv) not in (2, 3):
        raise SystemExit(__doc__)
    img = sys.argv[1]
    modes = sys.argv[2] if len(sys.argv) == 3 else iso_modes()
    if not shutil.which("debugfs"):
        raise SystemExit("debugfs not found (install e2fsprogs)")
    off, size = genode_partition(img)
    tmp = tempfile.mkdtemp(prefix="hermos-grub-")
    try:
        part = os.path.join(tmp, "genode.ext2")
        with open(img, "rb") as f, open(part, "wb") as o:
            f.seek(off)
            o.write(f.read(size))
        cfg = debugfs(part, "cat /boot/grub/grub.cfg")
        if "gfxpayload" not in cfg:
            raise SystemExit("grub.cfg has no gfxpayload line; refusing to guess")
        new = re.sub(r"(?m)^\s*set\s+gfxpayload=\S*", f"set gfxpayload={modes}", cfg)
        if "insmod all_video" not in new:
            new = "insmod all_video\n" + new
        if new == cfg:
            print("grub.cfg already up to date")
            return
        cfg_file = os.path.join(tmp, "grub.cfg")
        open(cfg_file, "w").write(new)
        debugfs(part, "rm /boot/grub/grub.cfg", write=True)
        debugfs(part, f"write {cfg_file} /boot/grub/grub.cfg", write=True)
        r = subprocess.run(["e2fsck", "-fn", part], capture_output=True, text=True)
        if r.returncode != 0:
            raise SystemExit(f"e2fsck reports errors after the edit:\n{r.stdout}{r.stderr}")
        if debugfs(part, "cat /boot/grub/grub.cfg") != new:
            raise SystemExit("read-back of grub.cfg differs")
        with open(part, "rb") as p, open(img, "r+b") as f:
            f.seek(off)
            f.write(p.read())
        print(f"{img}: grub.cfg now sets gfxpayload={modes}")
    finally:
        shutil.rmtree(tmp)


if __name__ == "__main__":
    main()
