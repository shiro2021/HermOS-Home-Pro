#!/usr/bin/env bash
#
# Build the HermOS V5 installer ISO and the installed-system disk image.
#
#   tools/build-hermos-v5.sh OUTDIR
#
# 1. system image : GPT/EFI disk image of the desktop composition (image/disk).
#                   This is what ends up on the target disk after installation.
# 2. installer ISO: the same composition with (1) embedded as the installer
#                   payload, made bootable under BIOS and UEFI.
#
# Environment: HERMOS_GENODE_DIR (Genode 26.11 tree with repos/hermos linked in,
# see repos/hermos/doc/BUILD.md) and CROSS_DEV_PREFIX. Needs debugfs (e2fsprogs).
set -euo pipefail
[[ $# -eq 1 ]] || { echo "usage: $0 OUTDIR" >&2; exit 2; }
out=$(mkdir -p "$1" && cd "$1" && pwd)
here=$(cd -- "$(dirname -- "$0")" && pwd)
genode=${HERMOS_GENODE_DIR:?set HERMOS_GENODE_DIR to the Genode 26.11 tree}
export CROSS_DEV_PREFIX=${CROSS_DEV_PREFIX:-/usr/local/genode/tool/current/bin/genode-x86-}
export PATH=$(dirname "$CROSS_DEV_PREFIX"):$PATH
build=$genode/build/x86_64
# the kernel: nova (HermOS 11) or hw, Genode's own (HermOS 12); everything above it is the same source
kernel=${HERMOS_KERNEL:-nova}
brain_opt=""
model_opt=""
# The Shiro model goes into the system image only (the installed HermOS). With it also in the
# live ISO's boot modules the model is in the image twice (~1 GB) and Bender stops with "no
# memory for relocation found" (V10.7 test); the live session runs without Shiro.
[[ -n ${HERMOS_BRAIN_MODEL:-} ]] && model_opt="--hermos-brain-model $HERMOS_BRAIN_MODEL"
# look-only build: all disks read-only, installer refuses (default: live + installer)
[[ ${HERMOS_NO_INSTALL:-0} == 1 ]] && brain_opt="$brain_opt --hermos-allow-install no"
[[ ${HERMOS_HARDWARE_CELL:-0} == 1 ]] && brain_opt="$brain_opt --hermos-hardware-cell yes"
# Sculpt-style networking: wifi driver + firmware next to the wired NIC (nic_router uplink)
[[ ${HERMOS_WIFI:-0} == 1 ]] && brain_opt="$brain_opt --hermos-wifi yes"
# packages from depot.genode.org (doc/COMPONENTS_PLAN.md); the self-test fetches one small package at boot
[[ ${HERMOS_PACKAGES:-0} == 1 ]] && brain_opt="$brain_opt --hermos-packages yes"
[[ ${HERMOS_PACKAGE_SELFTEST:-0} == 1 ]] && brain_opt="$brain_opt --hermos-package-selftest yes"
[[ -n ${HERMOS_PACKAGE_SELFTEST_PKG:-} ]] && brain_opt="$brain_opt --hermos-package-selftest-pkg $HERMOS_PACKAGE_SELFTEST_PKG"
[[ ${HERMOS_AUDIO:-0} == 1 ]] && brain_opt="$brain_opt --hermos-audio yes"
[[ ${HERMOS_AUDIO_SELFTEST:-0} == 1 ]] && brain_opt="$brain_opt --hermos-audio-selftest yes"
[[ ${HERMOS_NETSURF_CELL:-0} == 1 ]] && brain_opt="$brain_opt --hermos-netsurf yes"
[[ ${HERMOS_NETSURF_SELFTEST:-0} == 1 ]] && brain_opt="$brain_opt --hermos-netsurf-selftest yes"
[[ ${HERMOS_W1_BROWSER_SELFTEST:-0} == 1 ]] && brain_opt="$brain_opt --hermos-w1-browser-selftest yes"
[[ -n ${HERMOS_W1_BROWSER_START:-} ]] && brain_opt="$brain_opt --hermos-w1-browser-start $HERMOS_W1_BROWSER_START"
# extra run-tool options, e.g. --depot-auto-update (CI builds missing depot archives itself)
[[ -n ${HERMOS_RUN_OPT_EXTRA:-} ]] && brain_opt="$brain_opt $HERMOS_RUN_OPT_EXTRA"
run=(make -C "$build" run/hermos_monolith KERNEL=$kernel BOARD=pc -j"$(nproc)")

echo "== 1/3 system disk image"
"${run[@]}" RUN_OPT="--include image/disk --include boot_dir/$kernel --hermos-build-only yes $brain_opt $model_opt" \
  > "$out/build-system-image.log" 2>&1
cp "$build/var/run/hermos_monolith.img" "$out/HermOS-system.img"
# Genode's image/disk writes "set gfxpayload=auto"; give the installed system the
# same video-mode list as the live ISO (repos/hermos/tools/iso/grub.cfg).
python3 "$here/../repos/hermos/tools/disk/set-grub-gfxpayload.py" "$out/HermOS-system.img"
# HermOS's own EFI GRUB (search + chain) and boot-partition config: HermOS at any partition
# number next to other systems, and a Windows Boot Manager entry when one is present (V10.6)
bash "$here/../repos/hermos/tools/disk/hermos-grub.sh" "$out/HermOS-system.img"
sgdisk -p "$out/HermOS-system.img" | tail -4

echo "== 2/3 installer ISO (payload = system image)"
"${run[@]}" RUN_OPT="--include image/iso --include boot_dir/$kernel --hermos-build-only yes --hermos-system-image $out/HermOS-system.img $brain_opt" \
  > "$out/build-installer-iso.log" 2>&1

echo "== 3/3 hybrid BIOS/UEFI ISO"
"$here/../repos/hermos/tools/iso/make-hybrid-iso.sh" "$build/var/run/hermos_monolith.iso" "$out/HermOS-installer.iso"
(cd "$out" && sha256sum HermOS-installer.iso HermOS-system.img > SHA256SUMS && cat SHA256SUMS)
