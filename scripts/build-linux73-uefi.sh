#!/bin/sh
# Maintained PAL-based Kotl Linux port; UEFI + DTB platform discovery.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
if [ ! -d third_party/linux-7.3.6 ] || [ ! -f downloads/musl-1.2.5-elf.h ]; then
    sh scripts/fetch-linux73-sources.sh --kernel-only
fi
SOURCE="$ROOT/build/linux73-uefi-source"
OUT="$ROOT/build/linux73-uefi"
CROSS="$ROOT/toolchain/bin/alpha-linux-gnu-"
GMAKE="$ROOT/toolchain/host/bin/make"
if [ ! -d "$SOURCE" ]; then
    if [ "$(uname -s)" = Darwin ]; then cp -cR third_party/linux-7.3.6 "$SOURCE"
    else cp -a third_party/linux-7.3.6 "$SOURCE"; fi
fi
python3 scripts/prepare-linux73-uefi.py
export PATH="/opt/homebrew/opt/gnu-sed/libexec/gnubin:$PATH"
export KBUILD_BUILD_USER=alpha KBUILD_BUILD_HOST=kotl-uefi KBUILD_BUILD_VERSION=1
export KBUILD_BUILD_TIMESTAMP='2026-11-28 00:00:00 UTC'
HOSTFLAGS=-O2
if [ "$(uname -s)" = Darwin ]; then
    HOSTFLAGS="$HOSTFLAGS -I$ROOT/linux/host-include -include $ROOT/linux/host-include/host.h"
fi
kernel_make() {
    "$GMAKE" -C "$SOURCE" O="$OUT" ARCH=alpha CROSS_COMPILE="$CROSS" HOSTCFLAGS="$HOSTFLAGS" "$@"
}
mkdir -p "$OUT"
CONFIG_HASH=$(python3 -c 'from pathlib import Path; import hashlib; print(hashlib.sha256(Path("linux73/uefi/kernel.config").read_bytes()).hexdigest())')
if [ ! -f "$OUT/.config" ] || [ ! -f "$OUT/.kotl-config-sha256" ] || [ "$(cat "$OUT/.kotl-config-sha256")" != "$CONFIG_HASH" ]; then
    kernel_make KCONFIG_ALLCONFIG="$ROOT/linux73/uefi/kernel.config" allnoconfig
    kernel_make olddefconfig
    printf '%s' "$CONFIG_HASH" > "$OUT/.kotl-config-sha256"
fi
kernel_make -j"${JOBS:-8}" vmlinux
if [ ! -f "$OUT/vmlinux.elf" ] || [ "$OUT/vmlinux" -nt "$OUT/vmlinux.elf" ]; then
    "${CROSS}strip" -o "$OUT/vmlinux.elf" "$OUT/vmlinux"
fi
