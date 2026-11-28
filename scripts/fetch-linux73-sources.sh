#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
mkdir -p downloads third_party
fetch() { [ -f "downloads/$1" ] || curl --fail --location --retry 2 "$2" -o "downloads/$1"; }
fetch linux-7.3.6.tar.xz https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-7.3.6.tar.xz
fetch musl-1.2.5-elf.h 'https://git.musl-libc.org/cgit/musl/plain/include/elf.h?h=v1.2.5'
if [ "${1:-}" = --kernel-only ]; then
  awk '/downloads\/(linux-7.3.6.tar.xz|musl-1.2.5-elf.h)$/' linux73/sources.sha256 | shasum -a 256 -c -
  [ -d third_party/linux-7.3.6 ] || tar -xf downloads/linux-7.3.6.tar.xz -C third_party
  exit 0
fi
fetch glibc-2.44.tar.xz https://ftp.gnu.org/gnu/glibc/glibc-2.44.tar.xz
fetch busybox-1.37.0.tar.bz2 https://busybox.net/downloads/busybox-1.37.0.tar.bz2
fetch nano-9.0.tar.xz https://www.nano-editor.org/dist/latest/nano-9.0.tar.xz
fetch ncurses-6.6.tar.gz https://ftp.gnu.org/pub/gnu/ncurses/ncurses-6.6.tar.gz
fetch bison-3.8.2.tar.xz https://ftp.gnu.org/gnu/bison/bison-3.8.2.tar.xz
shasum -a 256 -c linux73/sources.sha256
for name in linux-7.3.6 glibc-2.44 busybox-1.37.0 nano-9.0 ncurses-6.6 bison-3.8.2; do
  if [ ! -d "third_party/$name" ]; then
    case "$name" in busybox-*) ext=tar.bz2;; ncurses-*) ext=tar.gz;; *) ext=tar.xz;; esac
    tar -xf "downloads/$name.$ext" -C third_party
  fi
done
