#!/usr/bin/env python3
"""Pack the Windows release zip of a launcher package (launcher/release.sh calls this):

    <File>-<tag>-Windows-x64.zip, one folder "<Program>" with:
      python/                 the official Windows embeddable Python (signed by the Python Software Foundation),
                              unchanged, except that pythonw.exe is named "<Program>.exe" (RecompLauncher's Play refuses
                              to start a game whose program name is already running, and pythonw.exe is common), and
                              that python312._pth (named after its DLL; Python reads no file named after the program)
                              turns "import site" on, for sitecustomize.py: started with nothing at all (a double
                              click, or Play with RecompLauncher's setup skipped), the program says how to play
      dmlauncher.py           the launcher, started by python/<Program>.exe (no console window)
      icon.ico                its icon
      release_tag.txt         the project version the setup step installs
      product.txt             which package it is (dmbmx, maxremix)
      recomplauncher.json     the package's own file: RecompLauncher installs from it
      LICENSE.txt             this project's licence
      THIRD_PARTY_NOTICES.txt Python's licence

No program of ours is in it: the PyInstaller program it replaces drew generic virus-scanner detections. The Linux
packages stay PyInstaller programs (build_exe.sh); recomplauncher.json starts both ("-I {install}/dmlauncher.py"
first, which the Linux program leaves out).

Every file of this repository in the zip (dmlauncher.py, icon.ico, recomplauncher.json, LICENSE), and the Python pin
checked, is taken as committed (git show HEAD:...), so an edit not committed never ships. release.sh checks that the
version's tag is on HEAD.

usage: python -I launcher/mkrelease.py <product> <tag> <out folder> (--python-zip ZIP | --python-dir DIR)
  --python-zip: the embeddable zip from python.org; its SHA-256 must be the one dmlauncher.py pins (PY_SHA256).
  --python-dir: that zip unpacked, with a file python-version.txt in it naming python-3.12.8-embed-amd64.
  Either way every file must be one of PY_FILES, byte for byte, and none may be missing.
"""
import hashlib
import io
import json
import os
import re
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PY_NAME = "python-3.12.8-embed-amd64"
MARK = "python-version.txt"
# the packages (build_exe.sh and release.sh say the same): program name, file name, recomplauncher.json
# and the repository its README and releases are on
PACKAGES = {
    "dmbmx": ("Dave Mirra Freestyle BMX", "DaveMirraFreestyleBMX", "recomplauncher.json", "ADHD-TISM/Dave-Mirra-Recomp"),
    "maxremix": ("Dave Mirra Maximum Remix", "DaveMirraMaximumRemix", "products/maxremix/recomplauncher.json",
                 "ADHD-TISM/Dave-Mirra-Maximum-Remix-Recomp"),
}

# Every file of python-3.12.8-embed-amd64.zip and its SHA-256 (the same table as WRC-Recomp's mkrelease.py): a folder or
# zip that differs in any file, or lacks one (_ssl.pyd: no HTTPS downloads), is refused. Update with PY_SHA256.
PY_FILES = {
    "LICENSE.txt": "e502c6b880ff58d614901495a9009c136539cd0b1e2a2abb8fc00b934c203419",
    "_asyncio.pyd": "bac2870d61a72be50cabc968be924147132036185b3b538aa3b1b43d8c828a2e",
    "_bz2.pyd": "178c6eeb30843e656cc407aaf53ae6d0f170966e4e0bdd2ee1bede73962275cd",
    "_ctypes.pyd": "9ffdedd0f1f09f21870bd75c08d05c32994a1193be3955e367f260690a36cbd0",
    "_decimal.pyd": "847e2b2c69ca623e0f96bbda0f421ca978fbb5925beec4cc5e4c5d9c966c4bbc",
    "_elementtree.pyd": "9dead134ccd6c3c2e2bdbed8a02b5853200deb11aa2a22b926f9f2955d3f5143",
    "_hashlib.pyd": "823717926adce6b36f9c13b6555eaeaf5714c4756828f11cffc1ce0bef970a7e",
    "_lzma.pyd": "f6e0c786395ccc7b22f4c435b19f7073eb5974eb29e09f4c91060cab10450e6a",
    "_msi.pyd": "d0e1b18b94fadaf35d087e37fce5c74e6fd43184fb3bca8ffd18bb5f1b30c5c9",
    "_multiprocessing.pyd": "b66a5a1a4aa1f187cc349e7548c3cf6d815552937a6a1d33ecc87b76794a1939",
    "_overlapped.pyd": "0e6081da5bbf8fcd756b02153ab7fca12bd0bc04842abe5765f7409af4987b17",
    "_queue.pyd": "37622ca591fb8e45a894db9c0da99bfcb18a820a48f028e4949d9256b69247e3",
    "_socket.pyd": "0e2c1089974a2757426dac3295201a33c990c36f3c09593f8a2b6e07fd36b99c",
    "_sqlite3.pyd": "c135f756acf749cb5bac4c4eb48adc06a22a6c5318399ea26763530bd73df5f6",
    "_ssl.pyd": "81344e3e16cf6f2d5b24cc0cf92e95c5fd0592e4a3859bb00c3f5891e2482128",
    "_uuid.pyd": "20557961ac93ae00829b0865018bcc565e41b52b103d2aa58405a0208ada148f",
    "_wmi.pyd": "af1077d6377d5a0aea123f0c324cc6d151ac4a29a84aae23a6936b6d1c64b70a",
    "_zoneinfo.pyd": "265c280dd685af8782b1d632e2bec47cd83dc0e945a59a7cedeffa45943a3220",
    "libcrypto-3.dll": "4e5d5d20d6d31e72ab341c81e97b89e514326c4c861b48638243bdf0918cfa43",
    "libffi-8.dll": "eff52743773eb550fcc6ce3efc37c85724502233b6b002a35496d828bd7b280a",
    "libssl-3.dll": "2e4d35b681a172d3298caf7dc670451be7a8ba27c26446efc67470742497a950",
    "pyexpat.pyd": "fb0be386ab5bc1695e47e49220f52beee99239bbe85c1749694a8a696054865f",
    "python.cat": "9d83dc2cf38bf37f3d75d9a88f4b096a9fd9a0f6fe0b2fe9a4c915b81a941967",
    "python.exe": "1a078825122b059f04b6c1545909f1d3ed0838dd24ab80d1c7fa60ca68ff9af5",
    "python3.dll": "7c3e2956271eff4949145d14635c0ca659db5ed19215201d2d8b3a4a3d3006f9",
    "python312._pth": "2820f241bc9d6810d4db21c21cca3845799367fbdf0199620fb37c86a74b945c",
    "python312.dll": "3b56fa10d3797c231468cee42caeaaaff40dbede7bc0d142ec4878493f48e07d",
    "python312.zip": "9b3697310fa506b4a098adf7a037342b1112b10fa036d378cc9420e68768f6a6",
    "pythonw.exe": "2689aa613159a76df109a11ebf0f278300511cf477ab449436e2f7353ab63ada",
    "select.pyd": "fcac4646ff709ac07aee532c4612a19b7070f2dd6ef67ba09c743644e92f7376",
    "sqlite3.dll": "272c41fb992490d32a1b4904b28ef3fad7fbbd07bbdcee625d849960809cf0bd",
    "unicodedata.pyd": "e7fe7ae7342b1dec8dfe52a95d768039a46189209b9f42a21c4d2473faaa1753",
    "vcruntime140.dll": "36585912e5eaf83ba9fea0631534f690ccdc2d7ba91537166fe53e56c221e153",
    "vcruntime140_1.dll": "82a2f9ae1e6146ae3cb0f4bc5a62b7227e0384209d9b1aef86bbcc105912f7cd",
    "winsound.pyd": "5bca86870468ecac2da9234c7157007e59bf5697b1ab86c5d0f4d85ffc2f0ab8",
}


# Run by every Python in python/ at start (python312._pth's "import site"). Only the program named after the game, started
# with nothing at all (a double click, or RecompLauncher's Play after its setup was skipped), shows a message and ends,
# with 4: RecompLauncher's exit_codes says the game is not set up. Anything else goes on: RecompLauncher's
# "-I {install}/dmlauncher.py ...", the code translator (python.exe), python.exe by hand. __PROG__ and __REPO__ are filled
# in when packed.
SITECUSTOMIZE = """# Added by launcher/mkrelease.py: the release's program started with nothing at all says how to play.
import os
import sys
if (sys.argv == [""] and len(getattr(sys, "orig_argv", ())) == 1
        and os.path.splitext(os.path.basename(sys.executable))[0].lower() == "__PROG__".lower()):
    try:
        import ctypes
        ctypes.windll.user32.MessageBoxW(None, "Add __PROG__ in RecompLauncher (recomplauncher.com), pick your disc image "
                                         "there and let it set the game up, then press Play. This program has no window "
                                         "of its own. To play without RecompLauncher, see the README on "
                                         "github.com/__REPO__.", "__PROG__", 0x40)
    except Exception:
        pass
    os._exit(4)
"""


def sitecustomize(prog, repo):
    return SITECUSTOMIZE.replace("__PROG__", prog).replace("__REPO__", repo)


def committed(rel):
    """A file of this repository as committed at HEAD."""
    try:
        return subprocess.run(["git", "-C", ROOT, "show", "HEAD:" + rel], check=True, capture_output=True).stdout
    except (OSError, subprocess.CalledProcessError) as e:
        sys.exit("%s could not be read from git (%s): pack from a checkout" % (rel, e))


def launcher_pins(read=committed):
    """PY_SHA256 from the dmlauncher.py that ships, read as text (importing it would read this package's product.txt)."""
    text = read("launcher/dmlauncher.py").decode("utf-8")
    sha = re.search(r'^PY_SHA256 = "([0-9a-f]{64})"', text, re.M).group(1)
    url = re.search(r'^PY_URL = "([^"]+)"', text, re.M).group(1)
    if not url.endswith("/%s.zip" % PY_NAME):
        sys.exit("dmlauncher.py pins %s, not %s: update PY_FILES and PY_NAME here too" % (url, PY_NAME))
    return sha


def python_files(args, pinned=PY_FILES, read=committed):
    """{name: bytes} of the embeddable Python, every file checked against pinned."""
    if args[0] == "--python-zip":
        with open(args[1], "rb") as f:
            data = f.read()                   # hashed and unpacked from the same bytes
        if hashlib.sha256(data).hexdigest() != launcher_pins(read):
            sys.exit("%s is not the pinned %s (SHA-256 differs)" % (args[1], PY_NAME))
        with zipfile.ZipFile(io.BytesIO(data)) as z:
            files = {i.filename: z.read(i) for i in z.infolist() if not i.is_dir()}
    elif args[0] == "--python-dir":
        d = args[1]
        try:
            with open(os.path.join(d, MARK), encoding="utf-8") as f:
                mark = f.read().strip()
        except OSError:
            mark = ""
        if mark != PY_NAME:
            sys.exit("%s has no %s naming %s (or use --python-zip)" % (d, MARK, PY_NAME))
        files = {}
        for n in sorted(os.listdir(d)):
            if n != MARK and os.path.isfile(os.path.join(d, n)):
                with open(os.path.join(d, n), "rb") as f:
                    files[n] = f.read()
    else:
        sys.exit(__doc__)
    miss = sorted(set(pinned) - set(files))
    extra = sorted(set(files) - set(pinned))
    bad = sorted(n for n in set(files) & set(pinned) if hashlib.sha256(files[n]).hexdigest() != pinned[n])
    if miss or extra or bad:
        sys.exit("the embeddable Python is not the pinned %s: missing %s, extra %s, changed %s"
                 % (PY_NAME, miss or "none", extra or "none", bad or "none"))
    return files


def main(argv, pinned=PY_FILES, read=committed):
    if len(argv) < 5:
        sys.exit(__doc__)
    product, tag, out = argv[0], argv[1], argv[2]
    if product not in PACKAGES:
        sys.exit("unknown product %s (%s)" % (product, ", ".join(PACKAGES)))
    if not re.fullmatch(r"v[0-9][0-9A-Za-z.\-]*", tag) or not tag.isascii():
        sys.exit("the version must look like v1.2.3, not %s" % tag)
    prog, file_stem, manifest, repo = PACKAGES[product]
    shipped = read(manifest)
    try:
        m = json.loads(shipped)
    except ValueError as e:
        sys.exit("%s is not JSON: %s" % (manifest, e))
    run = "python/%s.exe" % prog
    for step in ("start", "prepare"):
        if m[step]["program"][:1] != [run] or m[step]["args"][:2] != ["-I", "{install}/dmlauncher.py"]:
            sys.exit("%s: %s does not run %s -I {install}/dmlauncher.py" % (manifest, step, run))
    files = python_files(argv[3:5], pinned, read)
    pth = files.get("python312._pth", b"")
    if b"\n#import site" not in pth.replace(b"\r\n", b"\n"):
        sys.exit("python312._pth has no '#import site' line to turn on")
    files["python312._pth"] = pth.replace(b"#import site", b"import site", 1)
    files["sitecustomize.py"] = sitecustomize(prog, repo).replace("\n", "\r\n").encode()
    lic = files["LICENSE.txt"].decode("utf-8", "replace").strip()
    notices = ("This release contains the Windows embeddable Python %s (in python/) from python.org, with these changes: "
               "its pythonw.exe is named %s.exe; its python312._pth has \"import site\" turned on; and sitecustomize.py "
               "(this project's, MIT licence) is added, which says how to play when the program is started with nothing "
               "at all.\r\n" % (PY_NAME.split("-")[1], prog)
               + "\r\n" + "=" * 78 + "\r\nPython\r\n" + "=" * 78 + "\r\n\r\n"
               + lic.replace("\r\n", "\n").replace("\n", "\r\n") + "\r\n")
    os.makedirs(out, exist_ok=True)
    zpath = os.path.join(out, "%s-%s-Windows-x64.zip" % (file_stem, tag))
    top = prog + "/"
    with zipfile.ZipFile(zpath + ".tmp", "w", zipfile.ZIP_DEFLATED) as z:
        for n in sorted(files):
            z.writestr(top + "python/" + (prog + ".exe" if n == "pythonw.exe" else n), files[n])
        z.writestr(top + "dmlauncher.py", read("launcher/dmlauncher.py"))
        z.writestr(top + "icon.ico", read("launcher/icon.ico"))
        z.writestr(top + "release_tag.txt", tag + "\n")
        z.writestr(top + "product.txt", product + "\n")
        z.writestr(top + "recomplauncher.json", shipped)
        z.writestr(top + "LICENSE.txt", read("LICENSE"))
        z.writestr(top + "THIRD_PARTY_NOTICES.txt", notices)
    os.replace(zpath + ".tmp", zpath)
    print("packed %s (%d bytes)" % (zpath, os.path.getsize(zpath)))


if __name__ == "__main__":
    main(sys.argv[1:])
