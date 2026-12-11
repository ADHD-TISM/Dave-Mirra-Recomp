#!/bin/sh
# Pack a release of the launcher with its recomplauncher.json beside it, for this system (RecompLauncher installs from
# these; their names say the system and processor). Attach what it makes to the GitHub release. <File> and <Program>:
# DaveMirraFreestyleBMX and "Dave Mirra Freestyle BMX" (this repo's releases), or with PRODUCT=maxremix
# DaveMirraMaximumRemix and "Dave Mirra Maximum Remix" (released on ADHD-TISM/Dave-Mirra-Maximum-Remix-Recomp, with
# products/maxremix/recomplauncher.json).
#   Windows: <File>-<version>-Windows-x64.zip: one folder "<Program>" with the official embeddable Python (signed;
#            its pythonw.exe named "<Program>.exe"), dmlauncher.py and recomplauncher.json (launcher/mkrelease.py):
#            no program of ours, which virus scanners flagged. Give PY_EMBED_ZIP=<python.org's
#            python-3.12.8-embed-amd64.zip>; every file in it is checked.
#   Linux:   <File>-<version>-Linux-x86_64.tar.xz (one folder "<Program>" with the program and recomplauncher.json),
#            and with APPIMAGE_RUNTIME=<the AppImage type 2 runtime
#            (github.com/AppImage/type2-runtime)> also <File>-<version>-Linux-x86_64.AppImage of the same
#            files (needs mksquashfs). Build it on an old system (Ubuntu 22.04: glibc 2.35) so it runs on newer ones too.
# usage: [PRODUCT=maxremix] sh launcher/release.sh v1.2.3 [out folder]
#        (out folder: launcher/dist, or launcher/dist-maxremix; a relative one is taken from here). One at a time.
# Linux needs what build_exe.sh needs.
set -e
V=${1:?usage: sh launcher/release.sh <version, like v1.2.3> [out folder]}
case "$V" in   # exactly the form the packed launcher takes (release_tag in dmlauncher.py: v, a digit, then 0-9 A-Z a-z . -)
    *[!0-9A-Za-z.-]*) echo "the version must look like v1.2.3, not $V" >&2; exit 2 ;;
    v[0-9]*) ;;
    *) echo "the version must look like v1.2.3, not $V" >&2; exit 2 ;;
esac
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
# PRODUCT=maxremix packs Maximum Remix's own launcher (its RecompLauncher entry, released on its own repo):
#   DaveMirraMaximumRemix-<version>-... with "Dave Mirra Maximum Remix(.exe)" and products/maxremix/recomplauncher.json
case "${PRODUCT:-dmbmx}" in
    dmbmx) NAME="Dave Mirra Freestyle BMX" FILE=DaveMirraFreestyleBMX JSON="$HERE/../recomplauncher.json" ;;
    maxremix) NAME="Dave Mirra Maximum Remix" FILE=DaveMirraMaximumRemix JSON="$HERE/../products/maxremix/recomplauncher.json" ;;
    *) echo "unknown PRODUCT $PRODUCT (dmbmx or maxremix)" >&2; exit 2 ;;
esac
SUFFIX=; [ "${PRODUCT:-dmbmx}" = dmbmx ] || SUFFIX=-$PRODUCT
OUT=${2:-$HERE/dist$SUFFIX}
mkdir -p "$OUT"
OUT=$(CDPATH= cd -- "$OUT" && pwd)
case "$(uname -s)" in
    Linux*) ;;
    *)  w() { cygpath -w "$1" 2>/dev/null || echo "$1"; }   # Windows paths for Windows' Python
        # players' setup downloads the project at this tag: it must be the commit packed (TRY_RELEASE=1: a test zip only)
        if [ "$TRY_RELEASE" != 1 ] && [ "$(git -C "$HERE/.." rev-parse -q --verify "$V^{commit}")" != "$(git -C "$HERE/.." rev-parse HEAD)" ]; then
            echo "tag $V is not on HEAD: tag the commit to release first (TRY_RELEASE=1 packs a test zip)" >&2; exit 2
        fi
        [ -n "$PY_EMBED_ZIP" ] || { echo "set PY_EMBED_ZIP to python.org's python-3.12.8-embed-amd64.zip (the Python the zip ships)" >&2; exit 2; }
        ${PYTHON:-python} -I "$(w "$HERE/mkrelease.py")" "${PRODUCT:-dmbmx}" "$V" "$(w "$OUT")" --python-zip "$(w "$PY_EMBED_ZIP")"
        exit 0 ;;
esac
RELEASE_TAG="$V" DIST="$OUT" sh "$HERE/build_exe.sh"   # the launcher's setup step then installs exactly this project version
pack() {   # pack <archive> <files or folders...>: each at the top of a .zip (a folder with all in it) or .tar.xz
    ${PYTHON:-python} -c '
import os, sys, tarfile, zipfile
out, files = sys.argv[1], sys.argv[2:]
if out.endswith(".zip"):
    with zipfile.ZipFile(out + ".tmp", "w", zipfile.ZIP_DEFLATED) as z:
        for f in files:
            if not os.path.isdir(f):
                z.write(f, os.path.basename(f))
                continue
            n = 0
            for r, ds, fs in os.walk(f):
                ds.sort()
                for name in sorted(fs):
                    p = os.path.join(r, name)
                    z.write(p, os.path.basename(f) + "/" + os.path.relpath(p, f).replace(os.sep, "/"))
                    n += 1
            if not n:
                sys.exit("%s is empty" % f)
else:
    with tarfile.open(out + ".tmp", "w:xz") as t:
        for f in files:
            t.add(f, os.path.basename(f))
os.replace(out + ".tmp", out)
' "$@"
    echo "packed $1"
}
# The .zip and .tar.xz hold one folder named after the program, so the two packages unpacked by hand never share a
# folder (their _internal would mix). RecompLauncher unwraps a single folder at the top of a release, as it always has.
# The folder is put together here, in this shell (set -e stops at a failed copy), and removed however the script ends.
STAGE=$(mktemp -d)
trap 'rm -rf "$STAGE"' EXIT
F=$STAGE/$NAME
mkdir "$F"
chmod 755 "$F"   # the folder players unpack, whatever this shell's umask
case "$(uname -s)" in
    Linux*)
        cp -Rp "$OUT/$NAME" "$JSON" "$F/"   # -p: the program keeps its exec bit in the .tar.xz whatever the umask
        pack "$OUT/$FILE-$V-Linux-x86_64.tar.xz" "$F"
        if [ -n "$APPIMAGE_RUNTIME" ]; then
            A=$(mktemp -d)/AppDir
            mkdir -p "$A"
            cp "$OUT/$NAME" "$JSON" "$A/"
            ${PYTHON:-python} "$HERE/../tools/make_icon.py" "$A/.icon.ico" "$A/dmrecomp.png" > /dev/null
            rm -f "$A/.icon.ico"
            ln -s dmrecomp.png "$A/.DirIcon"
            printf '[Desktop Entry]\nType=Application\nName=%s\nExec=AppRun\nIcon=dmrecomp\nCategories=Game;\nTerminal=false\n' "$NAME" > "$A/dmrecomp.desktop"
            printf '#!/bin/sh\n# the launcher keeps its tools, project, builds and games next to itself, in this folder\nexec "$(dirname "$(readlink -f "$0")")/%s" "$@"\n' "$NAME" > "$A/AppRun"
            chmod +x "$A/AppRun" "$A/$NAME"
            IMG="$OUT/$FILE-$V-Linux-x86_64.AppImage"
            mksquashfs "$A" "$IMG.squashfs" -root-owned -noappend -comp gzip -quiet
            cat "$APPIMAGE_RUNTIME" "$IMG.squashfs" > "$IMG.tmp"
            rm -f "$IMG.squashfs"
            chmod +x "$IMG.tmp"
            mv "$IMG.tmp" "$IMG"
            rm -rf "$(dirname "$A")"
            echo "packed $IMG"
        fi ;;
    *)  echo "Windows releases are packed above (mkrelease.py)" >&2; exit 2 ;;
esac
