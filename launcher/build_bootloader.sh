#!/bin/sh
# Build PyInstaller's Windows bootloader (the small program that starts the packed launcher) from source, so a
# release does not carry the prebuilt one that virus scanners know from many other programs.
# Downloads the PyInstaller source package from PyPI (about 4.4 MB) after asking nothing: run it only when you mean
# to. Checks its SHA-256, unpacks it into OUT (default ../build/pyinstaller-src-msvc) and builds the 64-bit Windows
# bootloader there with Microsoft's compiler (Visual Studio or its Build Tools, with the C++ tools; PyInstaller's build
# finds it). COMPILER=gcc builds with MinGW-w64 gcc instead, as before (put its bin folder first in PATH), into
# ../build/pyinstaller-src. Then build with that source tree:
#   PYI_SRC=<OUT>/pyinstaller-6.22.3 sh launcher/release.sh v1.2.5
# usage: [COMPILER=gcc] sh launcher/build_bootloader.sh [OUT]
set -e
V=6.22.3
SHA=05eb2f5615503e72939a7224d68b4aff572c6b0438ee4a17d0a4b481f399362d
URL=https://files.pythonhosted.org/packages/63/41/f90302845945abd4ed647933ff5ee7c6ac93983187be67f897b6cb613331/pyinstaller-$V.tar.gz
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
# a separate folder for MSVC: ../build/pyinstaller-src may still hold an old bootloader built with gcc
case "${COMPILER:=msvc}" in
    msvc) SUFFIX=-msvc WAF_CC= ;;
    gcc) SUFFIX= WAF_CC=--gcc
         command -v gcc >/dev/null || { echo "gcc (MinGW-w64) is not in PATH" >&2; exit 1; } ;;
    *) echo "unknown COMPILER $COMPILER (msvc or gcc)" >&2; exit 2 ;;
esac
OUT=${1:-$HERE/../build/pyinstaller-src$SUFFIX}
mkdir -p "$OUT"
OUT=$(CDPATH= cd -- "$OUT" && pwd)
cd "$OUT"
# only a download that matches the checksum gets the final name, so a failed one is fetched again next time
if [ ! -f "pyinstaller-$V.tar.gz" ]; then
    rm -f "pyinstaller-$V.tar.gz.part"
    curl -fsSL -o "pyinstaller-$V.tar.gz.part" "$URL"
    echo "$SHA  pyinstaller-$V.tar.gz.part" | sha256sum -c -
    mv "pyinstaller-$V.tar.gz.part" "pyinstaller-$V.tar.gz"
fi
echo "$SHA  pyinstaller-$V.tar.gz" | sha256sum -c -
rm -rf "pyinstaller-$V"
tar -xzf "pyinstaller-$V.tar.gz"
# the source package also carries the prebuilt Windows bootloaders: remove them, so the tree has one only if the
# build below made it (build_exe.sh checks for it)
rm -rf "pyinstaller-$V"/PyInstaller/bootloader/Windows-*
cd "pyinstaller-$V/bootloader"
# CC and CXX unset: waf takes them as the compiler to use (for MSVC, CXX)
(unset CC CXX; exec ${PYTHON:-python} ./waf $WAF_CC distclean all --target-arch=64bit --color=no) > ../../waf.log 2>&1 || { tail -30 ../../waf.log; exit 1; }
# without Visual Studio, waf may take another compiler: fail, and leave no bootloader for build_exe.sh to find
if [ "$COMPILER" = gcc ]; then
    gcc --version | head -1
elif ! grep -i "^Checking for 'msvc' (C compiler) .*[\\/]cl\.exe *\$" ../../waf.log; then
    rm -rf ../PyInstaller/bootloader/Windows-*
    echo "Microsoft's C compiler was not used (see $OUT/waf.log): install Visual Studio's C++ tools, or use COMPILER=gcc" >&2
    exit 1
fi
ls -l ../PyInstaller/bootloader/Windows-64bit-intel/run*.exe
echo "built: PYI_SRC=$OUT/pyinstaller-$V"
