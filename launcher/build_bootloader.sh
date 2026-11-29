#!/bin/sh
# Build PyInstaller's Windows bootloader (the small program that starts the packed launcher) from source, so a
# release does not carry the prebuilt one that virus scanners know from many other programs.
# Downloads the PyInstaller source package from PyPI (about 4.4 MB) after asking nothing: run it only when you mean
# to. Checks its SHA-256, unpacks it into OUT (default ../build/pyinstaller-src) and builds the 64-bit Windows
# bootloader there with MinGW-w64 gcc (put its bin folder first in PATH). Then build with that source tree:
#   PYI_SRC=<OUT>/pyinstaller-6.22.3 sh launcher/release.sh v1.2.5
# usage: sh launcher/build_bootloader.sh [OUT]
set -e
V=6.22.3
SHA=05eb2f5615503e72939a7224d68b4aff572c6b0438ee4a17d0a4b481f399362d
URL=https://files.pythonhosted.org/packages/63/41/f90302845945abd4ed647933ff5ee7c6ac93983187be67f897b6cb613331/pyinstaller-$V.tar.gz
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
OUT=${1:-$HERE/../build/pyinstaller-src}
mkdir -p "$OUT"
OUT=$(CDPATH= cd -- "$OUT" && pwd)
cd "$OUT"
[ -f "pyinstaller-$V.tar.gz" ] || curl -sS -L -o "pyinstaller-$V.tar.gz.part" "$URL"
[ -f "pyinstaller-$V.tar.gz.part" ] && mv "pyinstaller-$V.tar.gz.part" "pyinstaller-$V.tar.gz"
echo "$SHA  pyinstaller-$V.tar.gz" | sha256sum -c -
rm -rf "pyinstaller-$V"
tar -xzf "pyinstaller-$V.tar.gz"
gcc --version | head -1
cd "pyinstaller-$V/bootloader"
${PYTHON:-python} ./waf --gcc distclean all --target-arch=64bit > ../../waf.log 2>&1 || { tail -30 ../../waf.log; exit 1; }
ls -l ../PyInstaller/bootloader/Windows-64bit-intel/run*.exe
echo "built: PYI_SRC=$OUT/pyinstaller-$V"
