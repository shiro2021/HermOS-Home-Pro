#!/usr/bin/env bash
#
# Build the HermOS beta release files (currently V10 Beta) on the development laptop.
#
#   HERMOS_GENODE_DIR=<Genode 26.11 tree> \
#   HERMOS_BRAIN_MODEL=<shiro-mini .gguf> \
#     tools/build-hermos-v9-beta.sh [OUTDIR]
#
# OUTDIR defaults to release/V10-beta. The script refuses to overwrite an
# existing OUTDIR, so every build is kept. It runs tools/build-hermos-v5.sh
# (the V8 build) and renames the results:
#
#   HermOS-V10-beta.iso             live system + installer (installs only when the user chooses to)
#   HermOS-V10-beta-look-only.iso   with HERMOS_NO_INSTALL=1: all disks read-only, installer refuses
#   HermOS-V10-beta-system.img      installed-system disk image
#   SHA256SUMS                         checksums of both        -> attach to the release
#   build-*.log                        build logs
#
# The Shiro Brain is part of V9 Beta, as it was of V8, so HERMOS_BRAIN_MODEL
# is required. Set HERMOS_ALLOW_NO_BRAIN=1 to build without it; the release
# notes must then say so.
set -euo pipefail

here=$(cd -- "$(dirname -- "$0")" && pwd)
repo=$(cd -- "$here/.." && pwd)
ver=V10-beta
out=${1:-$repo/release/$ver}
kind=live
[[ ${HERMOS_NO_INSTALL:-0} == 1 ]] && kind=look-only

: "${HERMOS_GENODE_DIR:?set HERMOS_GENODE_DIR to the Genode 26.11 tree (see repos/hermos/doc/BUILD.md)}"
if [[ -z ${HERMOS_BRAIN_MODEL:-} && ${HERMOS_ALLOW_NO_BRAIN:-0} != 1 ]]; then
	echo "error: HERMOS_BRAIN_MODEL is not set. V9 Beta ships the Shiro Brain;" >&2
	echo "       point it at the Shiro-Mini .gguf (tools/shiro-brain/train_shiro.py makes one)," >&2
	echo "       or set HERMOS_ALLOW_NO_BRAIN=1 for a build without it." >&2
	exit 2
fi
if [[ -n ${HERMOS_BRAIN_MODEL:-} && ! -f $HERMOS_BRAIN_MODEL ]]; then
	echo "error: HERMOS_BRAIN_MODEL=$HERMOS_BRAIN_MODEL does not exist" >&2
	exit 2
fi
if [[ -e $out ]]; then
	echo "error: $out already exists; remove it or pass another OUTDIR" >&2
	exit 2
fi

grep -q '#define HERMOS_VERSION "11\.[0-9]*"' "$repo/repos/hermos/src/app/desktop_builder/updates.h" || {
	echo "error: the desktop's version string is not 'HermOS V11'; wrong branch?" >&2
	exit 2
}

work=$(mktemp -d "${TMPDIR:-/tmp}/hermos-$ver.XXXXXX")
# keep the build logs next to OUTDIR when the build fails
trap 'if [[ ! -e $out/SHA256SUMS ]]; then mkdir -p "$out.logs"; cp "$work"/build-*.log "$out.logs/" 2>/dev/null; fi; rm -rf "$work"' EXIT

"$here/build-hermos-v5.sh" "$work"

mkdir -p "$out"
iso="HermOS-$ver.iso"; [[ $kind == look-only ]] && iso="HermOS-$ver-look-only.iso"
mv "$work/HermOS-installer.iso" "$out/$iso"
mv "$work/HermOS-system.img"    "$out/HermOS-$ver-system.img"
cp "$work"/build-*.log "$out/"
(cd "$out" && sha256sum "$iso" "HermOS-$ver-system.img" > SHA256SUMS)

{
	echo "commit:      $(git -C "$repo" rev-parse HEAD)"
	echo "dirty:       $(git -C "$repo" status --porcelain --untracked-files=no | wc -l) changed files"
	echo "genode tree: $HERMOS_GENODE_DIR ($(git -C "$HERMOS_GENODE_DIR" rev-parse HEAD 2>/dev/null || echo 'not a git tree'))"
	echo "variant:     $kind ($( [[ $kind == live ]] && echo "live system + installer" || echo "all disks read-only, installer refuses"))"
	if [[ -n ${HERMOS_MYKEE_URL:-} ]]; then echo "ai route:    mykee $HERMOS_MYKEE_URL (model ${HERMOS_MYKEE_MODEL:-auto})"
	elif [[ -n ${HERMOS_AI_URL:-} ]]; then echo "ai route:    direct $HERMOS_AI_URL (model ${HERMOS_AI_MODEL:-default})"
	else echo "ai route:    none (local AI only)"; fi
	echo "brain model: ${HERMOS_BRAIN_MODEL:-none} $( [[ -n ${HERMOS_BRAIN_MODEL:-} ]] && sha256sum "$HERMOS_BRAIN_MODEL" | cut -d' ' -f1)"
	echo "built:       $(date -u +%Y-%m-%dT%H:%M:%SZ) on $(uname -n)"
	[[ ! -f $repo/.github/update-test ]] || echo "UPDATE TEST BUILD: trusts a test server, never publish"
} > "$out/BUILD-INFO.txt"

echo
cat "$out/SHA256SUMS"
cat "$out/BUILD-INFO.txt"
echo
echo "Built ($kind). NOT boot-tested yet: boot the ISO (dist/README.md has the QEMU command) before publishing."
