#!/bin/sh
# Build the launcher, with the icon launcher/icon.ico (drawn by tools/make_icon.py) as the file's icon and packed in
# for the window. Windows: launcher/dist/Dave Mirra Freestyle BMX.exe with its _internal folder (Python and the
# packed files) next to it, one-folder mode: a one-file program unpacks itself to a temporary folder at every start,
# which virus scanners read as a dropper. Linux: the one file launcher/dist/Dave Mirra Freestyle BMX, as before (the
# AppImage and the .tar.xz carry one program file).
# Needs Python 3 with Tk and PyInstaller 6 or later (python -m pip install pyinstaller).
# DIST=<folder> builds into another folder; a relative one is taken from the folder this is run from.
# RELEASE_TAG=<version> (launcher/release.sh sets it) packs that project version in: RecompLauncher's setup step
# ("prepare") then installs exactly it, not the newest one.
# PYI_SRC=<a PyInstaller source tree> builds with that PyInstaller and its bootloader, built from source by
# launcher/build_bootloader.sh (fewer false alarms from virus scanners than the prebuilt one). Without it, the
# installed PyInstaller is used, as before. Windows releases only; it replaces any PYTHONPATH.
set -e
if [ -n "$PYI_SRC" ]; then
    SRC_DIR=$(CDPATH= cd -- "$PYI_SRC" 2>/dev/null && pwd) || { echo "no folder $PYI_SRC" >&2; exit 2; }
    PYI_SRC=$SRC_DIR   # absolute: the build below runs from another folder
    [ -f "$PYI_SRC/PyInstaller/bootloader/Windows-64bit-intel/runw.exe" ] || { echo "no bootloader in $PYI_SRC (run launcher/build_bootloader.sh)" >&2; exit 2; }
    PYTHONPATH=$(cygpath -w "$PYI_SRC" 2>/dev/null || echo "$PYI_SRC")
    export PYTHONPATH
    # fail rather than quietly build with the installed PyInstaller and its prebuilt bootloader
    ${PYTHON:-python} -c 'import os, sys, PyInstaller; sys.exit(not os.path.samefile(os.path.dirname(PyInstaller.__file__), os.path.join(sys.argv[1], "PyInstaller")))' "$PYTHONPATH" \
      || { echo "PyInstaller is not taken from $PYI_SRC" >&2; exit 2; }
fi
OUT=${DIST:-$(dirname "$0")/dist}
mkdir -p "$OUT"
OUT=$(CDPATH= cd -- "$OUT" && pwd)   # CDPATH off: the folder itself, and cd prints nothing
CDPATH= cd -- "$(dirname -- "$0")"
WORK=../build/launcher_pyi
mkdir -p "$WORK"
WORK=$(CDPATH= cd -- "$WORK" && pwd)
printf '%s\n' "$RELEASE_TAG" > "$WORK/release_tag.txt"   # empty without RELEASE_TAG: then the launcher takes the newest
PROG="Dave Mirra Freestyle BMX"
case "$(uname -s)" in
    Linux*)
        ${PYTHON:-python} -m PyInstaller --onefile --windowed --noconfirm --clean --name "$PROG" \
          --icon "$(pwd)/icon.ico" --add-data "$(pwd)/icon.ico:." --add-data "$WORK/release_tag.txt:." \
          --distpath "$OUT" --workpath "$WORK" --specpath "$WORK" dmlauncher.py ;;
    *)
        rm -rf "$WORK/onedir"
        ${PYTHON:-python} -m PyInstaller --onedir --windowed --noconfirm --clean --name "$PROG" \
          --icon "$(pwd)/icon.ico" --add-data "$(pwd)/icon.ico:." --add-data "$WORK/release_tag.txt:." \
          --distpath "$WORK/onedir" --workpath "$WORK" --specpath "$WORK" dmlauncher.py
        # PyInstaller makes <dist>/<name>/<name>.exe + _internal; put both at the top of OUT, replacing an older build
        [ -f "$WORK/onedir/$PROG/$PROG.exe" ] && [ -d "$WORK/onedir/$PROG/_internal" ] || { echo "PyInstaller made no $PROG.exe with _internal" >&2; exit 2; }
        rm -rf "$OUT/_internal" "$OUT/$PROG.exe"
        mv "$WORK/onedir/$PROG/$PROG.exe" "$WORK/onedir/$PROG/_internal" "$OUT/" ;;
esac
echo "built in $OUT"
