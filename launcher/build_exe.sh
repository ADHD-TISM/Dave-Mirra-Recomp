#!/bin/sh
# Build the launcher, with the icon launcher/icon.ico (drawn by tools/make_icon.py) as the file's icon and packed in
# for the window. Windows: launcher/dist/Dave Mirra Freestyle BMX.exe with its _internal folder (Python and the
# packed files) next to it, one-folder mode: a one-file program unpacks itself to a temporary folder at every start,
# which virus scanners read as a dropper. Linux: the one file launcher/dist/Dave Mirra Freestyle BMX, as before (the
# AppImage and the .tar.xz carry one program file).
# Needs Python 3 with Tk and PyInstaller 6 or later (python -m pip install pyinstaller).
# DIST=<folder> builds into another folder; a relative one is taken from the folder this is run from. Build the
# packages (PRODUCT) one at a time.
# RELEASE_TAG=<version> (launcher/release.sh sets it) packs that project version in: RecompLauncher's setup step
# ("prepare") then installs exactly it, not the newest one.
# PYI_SRC=<a PyInstaller source tree> builds with that PyInstaller and its bootloader, built from source by
# launcher/build_bootloader.sh (fewer false alarms from virus scanners than the prebuilt one). Without it, the
# installed PyInstaller is used, as before. Windows only (releases from v1.2.12 ship no PyInstaller program on Windows); it replaces any PYTHONPATH.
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
# PRODUCT=<id> packs that package of the launcher (PRODUCTS in dmlauncher.py): dmbmx (the default) is Freestyle BMX with
# both games, maxremix is Maximum Remix alone, with its own program name
case "${PRODUCT:-dmbmx}" in
    dmbmx) PROG="Dave Mirra Freestyle BMX" ;;
    maxremix) PROG="Dave Mirra Maximum Remix" ;;
    *) echo "unknown PRODUCT $PRODUCT (dmbmx or maxremix)" >&2; exit 2 ;;
esac
SUFFIX=; [ "${PRODUCT:-dmbmx}" = dmbmx ] || SUFFIX=-$PRODUCT   # the default package keeps the folders it always had
OUT=${DIST:-$(dirname "$0")/dist$SUFFIX}   # another package: dist-<id>, never the other package's folder
mkdir -p "$OUT"
OUT=$(CDPATH= cd -- "$OUT" && pwd)   # CDPATH off: the folder itself, and cd prints nothing
CDPATH= cd -- "$(dirname -- "$0")"
WORK=../build/launcher_pyi$SUFFIX   # each package its own staging folder (product.txt, release_tag.txt)
mkdir -p "$WORK"
WORK=$(CDPATH= cd -- "$WORK" && pwd)
PYINSTALLER_CONFIG_DIR="$WORK/pyi-config"   # PyInstaller's cache too: --clean must not empty the other package's
export PYINSTALLER_CONFIG_DIR
printf '%s\n' "$RELEASE_TAG" > "$WORK/release_tag.txt"   # empty without RELEASE_TAG: then the launcher takes the newest
printf '%s\n' "${PRODUCT:-dmbmx}" > "$WORK/product.txt"
case "$(uname -s)" in
    Linux*)
        ${PYTHON:-python} -m PyInstaller --onefile --windowed --noconfirm --clean --name "$PROG" \
          --icon "$(pwd)/icon.ico" --add-data "$(pwd)/icon.ico:." --add-data "$WORK/release_tag.txt:." --add-data "$WORK/product.txt:." \
          --distpath "$OUT" --workpath "$WORK" --specpath "$WORK" dmlauncher.py ;;
    *)
        # Windows version info (product, company, version) in the exe: without it, CrowdStrike flagged both programs on
        # VirusTotal. The numbers are RELEASE_TAG's first three (v1.2.10 -> 1.2.10.0), each 65535 at most (Windows' limit);
        # without a tag, 0.0.0.0.
        NUMS=$(printf '%s\n' "$RELEASE_TAG" | sed 's/^v//; s/[^0-9.].*//' | awk -F. '{for (i = 1; i <= 3; i++) if ($i > 65535) exit 1; printf "%d, %d, %d, 0", $1, $2, $3}') \
          || { echo "$RELEASE_TAG: Windows version numbers go up to 65535" >&2; exit 2; }
        VER=$(printf '%s\n' "$NUMS" | sed 's/, /./g')
        cat > "$WORK/version_info.txt" <<EOF
VSVersionInfo(
  ffi=FixedFileInfo(filevers=($NUMS), prodvers=($NUMS), mask=0x3f, flags=0x0, OS=0x40004, fileType=0x1, subtype=0x0, date=(0, 0)),
  kids=[
    StringFileInfo([StringTable('040904B0', [
      StringStruct('CompanyName', 'RJ45'),
      StringStruct('FileDescription', '$PROG'),
      StringStruct('FileVersion', '$VER'),
      StringStruct('InternalName', '$PROG'),
      StringStruct('LegalCopyright', 'Copyright (c) 2026 RJ45. MIT License.'),
      StringStruct('OriginalFilename', '$PROG.exe'),
      StringStruct('ProductName', '$PROG'),
      StringStruct('ProductVersion', '$VER')])]),
    VarFileInfo([VarStruct('Translation', [1033, 1200])])
  ]
)
EOF
        rm -rf "$WORK/onedir"
        ${PYTHON:-python} -m PyInstaller --onedir --windowed --noconfirm --clean --name "$PROG" \
          --version-file "$WORK/version_info.txt" \
          --icon "$(pwd)/icon.ico" --add-data "$(pwd)/icon.ico:." --add-data "$WORK/release_tag.txt:." --add-data "$WORK/product.txt:." \
          --distpath "$WORK/onedir" --workpath "$WORK" --specpath "$WORK" dmlauncher.py
        # PyInstaller makes <dist>/<name>/<name>.exe + _internal; put both at the top of OUT, replacing an older build
        [ -f "$WORK/onedir/$PROG/$PROG.exe" ] && [ -d "$WORK/onedir/$PROG/_internal" ] || { echo "PyInstaller made no $PROG.exe with _internal" >&2; exit 2; }
        for f in "$OUT"/*.exe; do   # _internal holds product.txt: two packages in one folder would share it
            [ -e "$f" ] && [ "$f" != "$OUT/$PROG.exe" ] && { echo "$OUT holds $(basename "$f"), another package: build each in its own folder (DIST)" >&2; exit 2; }
        done
        rm -rf "$OUT/_internal" "$OUT/$PROG.exe"
        mv "$WORK/onedir/$PROG/$PROG.exe" "$WORK/onedir/$PROG/_internal" "$OUT/" ;;
esac
echo "built in $OUT"
