"""Checks that the launcher saves settings as they are chosen, and then that it keeps the run log. It opens the launcher's real window on a scratch folder (two
made-up games, no disc, no files downloaded), makes choices in it and reads the settings files back. The window shows for
about 20 seconds; do not click in it meanwhile. The launcher asks GitHub for the latest version, as it always does.

    python tools/launchertest.py launcher/dmlauncher.py <an empty scratch folder> [window position such as +100+100]

The scratch folder must be new, empty, or one this test made before (it leaves a file named .launchertest in it);
then it is deleted and made again. Any other folder is refused. Prints one line per check and "N of N checks passed"; exit
code 0 when all pass."""
import sys, os, json, shutil, time, importlib.util
import tkinter as tk
from tkinter import ttk

SRC, T = sys.argv[1], os.path.abspath(sys.argv[2])
MARK = os.path.join(T, ".launchertest")
if os.path.exists(T) and (not os.path.isdir(T) or (os.listdir(T) and not os.path.isfile(MARK))):
    sys.exit("%s is a file, or a folder this test did not make: not touched. Name an empty or new folder." % T)
shutil.rmtree(T, ignore_errors=True)
os.makedirs(T)
open(MARK, "w").close()
A_INI = "# my note\nscale = 1\nrenderer = gl\nwindow_size = auto\nkey_cross = Z, K\nfoo = bar\n"
for g in ("dmbmx", "maxremix"):
    os.makedirs(os.path.join(T, "game", g))
    open(os.path.join(T, "game", g, "dmrecomp.ini"), "w", newline="\n").write(A_INI if g == "dmbmx" else "scale = 4\n")
json.dump({"game": "dmbmx"}, open(os.path.join(T, "launcher.json"), "w"))

spec = importlib.util.spec_from_file_location("dml", SRC); dml = importlib.util.module_from_spec(spec); spec.loader.exec_module(dml)
res = []
RUNS = ["-I", "{install}/dmlauncher.py"]   # what recomplauncher.json gives first: the Windows release's Python runs this file

def ini(g="dmbmx"):
    return open(os.path.join(T, "game", g, "dmrecomp.ini")).read()

def val(g, k):
    for line in ini(g).splitlines():
        if line.startswith(k + " ="): return line.split("=", 1)[1].strip()
    return None

def check(name, ok, extra=""):
    res.append(ok); print(("ok   " if ok else "FAIL ") + name + (" : " + extra if extra else ""))

def driver(win, n=0):
    if len(sys.argv) > 3: win.geometry(sys.argv[3])
    def pump(secs):
        end = time.time() + secs
        while time.time() < end:
            win.update(); time.sleep(0.02)
    def walk(w):
        yield w
        for c in w.winfo_children(): yield from walk(c)
    def field(label):
        for w in walk(win):
            if isinstance(w, ttk.Label) and str(w.cget("text")) == label:
                gi = w.grid_info()
                if not gi: continue
                for sib in [x for top in w.master.grid_slaves(row=int(gi["row"]), column=1) for x in walk(top)]:   # a key field is inside a frame
                    for opt in ("variable", "textvariable"):
                        try:
                            name = str(sib.cget(opt))
                            if name: return sib, name
                        except tk.TclError: pass
        raise SystemExit("no widget for " + label)
    def pick(label, value):            # a box or a list: the choice itself
        win.setvar(field(label)[1], value)
    def type_in(label, value, done):   # a typed field: the letters, then (done) the field is left
        w, name = field(label)
        win.setvar(name, value)
        if done: w.event_generate("<FocusOut>")
    def texts():
        return [str(w.cget("text")) for w in walk(win) if isinstance(w, ttk.Label)]
    pump(1.5)
    check("the window has the launcher's name", win.title() == dml.APP_NAME == "Dave Mirra Freestyle BMX", repr(win.title()))
    icon = dml.icon_file()
    check("the icon is found next to the script", icon == os.path.join(os.path.dirname(os.path.abspath(SRC)), "icon.ico"), repr(icon))
    png = dml.icon_png(icon) if icon else None
    check("the icon's largest picture is a 256-pixel PNG", bool(png) and png[16:24] == (256).to_bytes(4, "big") * 2)
    check("nothing is written before a choice", ini() == A_INI)
    check("no Save button", not any(isinstance(w, ttk.Button) and str(w.cget("text")) == "Save" for w in walk(win)))
    pick("Skip the intro movies", "never")
    pump(0.15)
    check("not written at once (the timer)", val("dmbmx", "skip_intro") is None)
    pump(1.0)
    check("a picked choice is saved by itself", val("dmbmx", "skip_intro") == "never", repr(val("dmbmx", "skip_intro")))
    check("the file keeps its comment and its unknown line", "# my note" in ini() and val("dmbmx", "foo") == "bar")
    check("the label says Saved", "Saved" in texts())
    # typed fields: nothing is written letter by letter
    type_in("Key: CROSS", "l", False)                       # the first letter of "lshift", then a pause
    pump(1.0)
    check("a half-typed key is not written", val("dmbmx", "key_cross") == "Z, K", repr(val("dmbmx", "key_cross")))
    pick("Rumble", "0")                                     # another choice is saved meanwhile
    pump(1.0)
    check("nor when another choice is saved meanwhile", val("dmbmx", "rumble") == "0" and val("dmbmx", "key_cross") == "Z, K",
          "rumble %r key_cross %r" % (val("dmbmx", "rumble"), val("dmbmx", "key_cross")))
    type_in("Key: CROSS", "lshift", True)
    pump(1.0)
    check("the finished key is written", val("dmbmx", "key_cross") == "lshift", repr(val("dmbmx", "key_cross")))
    # a key field's two buttons save by themselves
    def key_button(label, text):
        return [b for b in field(label)[0].master.winfo_children() if isinstance(b, ttk.Button) and str(b.cget("text")) == text][0]
    def press_in_dialog(label, keysym):   # "Press a key...", then the key in the small window it opens
        key_button(label, "Press a key...").invoke()
        pump(0.3)
        tops = [w for w in win.winfo_children() if isinstance(w, tk.Toplevel)]
        if tops: tops[-1].event_generate("<KeyPress>", keysym=keysym)
        pump(1.0)
        return len(tops)
    key_button("Key: SQUARE", "Clear").invoke()
    pump(1.0)
    check("Clear writes none", val("dmbmx", "key_square") == "none", repr(val("dmbmx", "key_square")))
    n_tops = press_in_dialog("Key: SQUARE", "F5")
    check("Press a key: the key is written", n_tops == 1 and val("dmbmx", "key_square") == "f5", "%d windows, %r" % (n_tops, val("dmbmx", "key_square")))
    press_in_dialog("Key: SQUARE", "g")
    check("Press a key: a second key is added", val("dmbmx", "key_square") == "f5, G", repr(val("dmbmx", "key_square")))
    press_in_dialog("Key: fullscreen", "F12"); press_in_dialog("Key: fullscreen", "F4")
    check("Press a key: a display key holds one key", val("dmbmx", "key_fullscreen") == "f4", repr(val("dmbmx", "key_fullscreen")))
    type_in("Key: in-game menu", "f1", True)
    pump(1.0)
    check("the menu key is saved", val("dmbmx", "key_menu") == "f1", repr(val("dmbmx", "key_menu")))
    type_in("Key: in-game menu", "f1, f2", True)
    pump(1.0)
    check("the menu key holds one key", val("dmbmx", "key_menu") == "f1", repr(val("dmbmx", "key_menu")))
    type_in("Key: in-game menu", "f1", True)                # a valid value again, so that the checks below see only their own field
    pump(1.0)
    check("Press a key: its window is gone", not [w for w in win.winfo_children() if isinstance(w, tk.Toplevel)])
    pick("Pad: in-game menu", "L3+R3")   # as the box shows it (PlayStation names); the file gets the Xbox-style spelling
    pump(1.0)
    check("the gamepad menu controls are saved", val("dmbmx", "pad_menu") == "ls+rs", repr(val("dmbmx", "pad_menu")))
    for k, v, want in (("volume", "55", True), ("volume", "101", False), ("volume", "x", False), ("pad_menu", "a+b", True),
                       ("pad_menu", "Back + Start", True), ("pad_menu", "none", True), ("pad_menu", "a+a", False),
                       ("pad_menu", "none+a", False), ("pad_menu", "ls+", False), ("pad_menu", "a+b+x", False)):
        check("valid_setting %s = %s is %s" % (k, v, want), dml.valid_setting(k, v) == want)
    pick("Volume (percent)", "50")
    pump(1.0)
    check("the volume is saved", val("dmbmx", "volume") == "50", repr(val("dmbmx", "volume")))
    pick("Mouse: left button", "circle")
    pump(1.0)
    check("a mouse button is saved", val("dmbmx", "mouse_left") == "circle", repr(val("dmbmx", "mouse_left")))
    type_in("Window size", "12", True)
    pump(1.0)
    check("a value that is not valid is not written", val("dmbmx", "window_size") == "auto", repr(val("dmbmx", "window_size")))
    check("and is named", any(t.startswith("Saved, except window_size") for t in texts()))
    type_in("Window size", "1280x960", True)
    pump(1.0)
    check("the corrected value is written", val("dmbmx", "window_size") == "1280x960")
    # another game is chosen while a save is waiting: it must go to the first game's file
    pick("Internal 3D resolution", "2")
    box = [w for w in walk(win) if isinstance(w, ttk.Combobox) and "Maximum Remix" in " ".join(map(str, w.cget("values")))]
    if not box:
        check("found the game list", False); win.destroy(); return
    names = list(box[0].cget("values")); want = [x for x in names if "Maximum Remix" in x][0]
    box[0].set(want); box[0].event_generate("<<ComboboxSelected>>")
    pump(1.5)
    check("a waiting save goes to the game it was made for", val("dmbmx", "scale") == "2" and val("maxremix", "scale") == "4",
          "dmbmx %r maxremix %r" % (val("dmbmx", "scale"), val("maxremix", "scale")))
    check("the other game's file is not written by showing it", ini("maxremix") == "scale = 4\n")
    pick("Rumble", "0")
    pump(1.0)
    check("a line only the first game's file has does not reach the second", val("maxremix", "rumble") == "0" and val("maxremix", "foo") is None,
          "rumble %r foo %r" % (val("maxremix", "rumble"), val("maxremix", "foo")))
    # a save writes only what was changed here, so these two lines are not in the second file at all
    check("nor the first game's typed values", val("maxremix", "key_cross") in (None, "Z, K") and val("maxremix", "window_size") in (None, "auto"),
          "key_cross %r window_size %r" % (val("maxremix", "key_cross"), val("maxremix", "window_size")))
    check("a save writes only the changed setting", ini("maxremix") == "scale = 4\nrumble = 0\n", repr(ini("maxremix")))
    # the game writes this file too (its in-game menu): what it changed must survive the launcher's next save
    time.sleep(0.05)
    open(os.path.join(T, "game", "maxremix", "dmrecomp.ini"), "w", newline="\n").write("scale = 2\nrumble = 0\nfilter = smooth\n")
    pick("Rumble", "1")
    pump(1.0)
    check("a change made by the game survives a save here", val("maxremix", "scale") == "2" and val("maxremix", "filter") == "smooth" and val("maxremix", "rumble") == "1",
          repr(ini("maxremix")))
    check("and is shown", win.getvar(field("Internal 3D resolution")[1]) == "2" and win.getvar(field("Picture filter")[1]) == "smooth",
          "%r %r" % (win.getvar(field("Internal 3D resolution")[1]), win.getvar(field("Picture filter")[1])))
    time.sleep(0.05)
    open(os.path.join(T, "game", "maxremix", "dmrecomp.ini"), "w", newline="\n").write("scale = 1\nrumble = 1\nfilter = nearest\n")
    pick("Internal 3D resolution", "4")                      # changed in both places: the choice made here counts
    pump(1.0)
    check("a setting changed in both places keeps the launcher's value", val("maxremix", "scale") == "4" and val("maxremix", "filter") == "nearest",
          repr(ini("maxremix")))
    pick("Internal 3D resolution", "2")
    pump(1.0)
    # a .chd picked with Browse after the window is open: its "Disc written out" row shows, nothing raises; a .cue
    # picked after it hides the row again
    import struct
    from tkinter import filedialog
    errors = []
    real_report, real_ask = win.report_callback_exception, filedialog.askopenfilename
    win.report_callback_exception = lambda *a: errors.append("%s: %s" % (a[0].__name__, a[1]))
    fake_chd = os.path.join(T, "picked.chd")
    open(fake_chd, "wb").write(b"MComprHD" + struct.pack(">II", 124, 5) + b"cdlz" + b"cdzl" + bytes(8)
                               + struct.pack(">QQQ", 19584, 124, 0) + struct.pack(">II", 19584, 2448) + bytes(60))
    fake_cue = os.path.join(T, "picked.cue")
    open(fake_cue, "w").write('FILE "picked.bin" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n')
    open(os.path.join(T, "picked.bin"), "wb").write(bytes(2352 * 20))
    browse_btn = [w for w in walk(win) if isinstance(w, ttk.Button) and str(w.cget("text")) == "Browse..."]
    def shown_row():
        # packed on the Play tab (on screen once that tab is the one shown)
        return any(isinstance(w, ttk.Label) and "Disc written out" in str(w.cget("text")) and w.winfo_manager() == "pack" for w in walk(win))
    try:
        filedialog.askopenfilename = lambda **kw: fake_chd
        browse_btn[0].invoke(); pump(0.5)
        check("a .chd picked after the window opens raises nothing", not errors, repr(errors))
        check("and shows its 'Disc written out' row", shown_row())
        filedialog.askopenfilename = lambda **kw: fake_cue
        browse_btn[0].invoke(); pump(0.5)
        check("a .cue picked after it hides that row again", not shown_row() and not errors, repr(errors))
    finally:
        filedialog.askopenfilename, win.report_callback_exception = real_ask, real_report
    pick("Graphics API", "vulkan")
    type_in("Window size", "800x600", False)                 # typed in full, the cursor still in the field
    win.tk.call(win.protocol("WM_DELETE_WINDOW"))            # the window is closed before the timer runs out
    check("closing the window saves a waiting choice", val("maxremix", "renderer") == "vulkan", repr(val("maxremix", "renderer")))
    check("and a typed value still in its field", val("maxremix", "window_size") == "800x600", repr(val("maxremix", "window_size")))
    check("and leaves the first game alone", val("dmbmx", "renderer") == "gl" and val("dmbmx", "window_size") == "1280x960")
    try:
        win.winfo_exists(); closed = False
    except tk.TclError:
        closed = True
    check("the window is closed", closed)

def run_log():
    """The run log, through the launcher's own play(): a small script stands in for the game (python runs it where the
    game's exe would run the disc). It says one line, waits for a file named stop, says another and ends. It lets go of
    the log (and with it the lock) before it makes its done file, so a done file means the log is free."""
    g = os.path.join(T, "game", "dmbmx")
    game = os.path.join(T, "standin.py")
    open(game, "w").write("import os, sys, time\nprint('[game] started %d' % os.getpid(), flush=True)\n"
                          "for i in range(300):\n    if os.path.exists('stop'): break\n    time.sleep(0.1)\n"
                          "print('[game] ended', flush=True)\nos.close(1); os.close(2)\nopen('done.%d' % os.getpid(), 'w').close()\n")
    P = dml.Paths(T); P.use("dmbmx"); P.exe = sys.executable
    C = {"debug_console": False, "debug_flags": []}
    cur, old, stop = (os.path.join(g, n) for n in (dml.RUN_LOG, dml.RUN_LOG_BEFORE, "stop"))
    said = []
    def rd(p):
        return open(p, "rb").read().decode() if os.path.isfile(p) else None
    def wait(cond, secs=15):
        end = time.time() + secs
        while time.time() < end and not cond(): time.sleep(0.05)
        return cond()
    def done():
        return len([n for n in os.listdir(g) if n.startswith("done.")])
    dml.play(P, C, game, said.append)
    wait(lambda: "[game] started" in (rd(cur) or ""))
    a = rd(cur) or ""
    check("run log: it has the launcher's line, then the game's", a.startswith("[launcher] version") and "[game] started" in a, repr(a[:70]))
    check("run log: the launcher says where it is", any(dml.RUN_LOG in s for s in said), repr(said[-1:]))
    check("run log: no log of a run before yet", rd(old) is None)
    n = len(said)
    dml.play(P, C, game, said.append)                        # a second game while the first still writes its log
    check("run log: a start while a game runs gets no log, and says so", any("no run log this time" in s for s in said[n:]), repr(said[n:]))
    time.sleep(0.5)
    check("run log: the running game's log is left alone", rd(cur) == a and rd(old) is None, repr(rd(cur)))
    open(stop, "w").close()
    check("run log: both stand-in games ended", wait(lambda: done() == 2), "%d of 2" % done())
    os.remove(stop)
    a = rd(cur) or ""
    check("run log: the game's last line is in it", a.rstrip().endswith("[game] ended"), repr(a[-40:]))
    dml.play(P, C, game, said.append)
    wait(lambda: "[game] started" in (rd(cur) or ""))
    b = rd(cur) or ""
    check("run log: the next start moves it to the log of the run before", rd(old) == a)
    check("run log: and starts a new one", b.startswith("[launcher] version") and "[game] started" in b and "[game] ended" not in b, repr(b[:70]))
    open(stop, "w").close()                                 # stays: the games started below end at once
    check("run log: the third stand-in game ended", wait(lambda: done() == 3), "%d of 3" % done())
    # Two launchers at the same moment, without timing: the other launcher's step is put inside this one's.
    def put(text):
        open(cur, "w", newline="\n").write(text)
    if os.name != "nt":
        # the other launcher moves the log and makes its own between this launcher's open and its lock
        real_lock, calls = dml._log_lock, []
        def lock(f):
            if not calls:
                os.rename(cur, old); put("the other launcher's log 1\n")
            calls.append(1); real_lock(f)
        dml._log_lock = lock; n = len(said)
        try: dml.play(P, C, game, said.append)
        finally: dml._log_lock = real_lock
        check("run log: a log moved away under this launcher: the new one at its name is not moved",
              rd(cur) == "the other launcher's log 1\n" and any("no run log this time" in s and "at the same moment" in s for s in said[n:]), repr((rd(cur), said[n:])))
    # the other launcher makes its log between this launcher's move and its own new log
    real_replace = os.replace
    def replace(a, b):
        real_replace(a, b); put("the other launcher's log 2\n")
    os.replace = replace; n = len(said)
    try: dml.play(P, C, game, said.append)
    finally: os.replace = real_replace
    check("run log: a log made by another launcher in the same moment is not opened or emptied",
          rd(cur) == "the other launcher's log 2\n" and any("no run log this time" in s and "exists" in s for s in said[n:]), repr((rd(cur), said[n:])))
    last = 4 if os.name == "nt" else 5
    check("run log: the last stand-in games ended", wait(lambda: done() == last), "%d of %d" % (done(), last))

def lone_script():
    """A launcher script without icon.ico next to it (as update-launcher leaves it) finds no icon and still opens."""
    d = os.path.join(T, "alone"); os.makedirs(d, exist_ok=True)
    shutil.copy(SRC, os.path.join(d, "dmlauncher.py"))
    sp = importlib.util.spec_from_file_location("dml_alone", os.path.join(d, "dmlauncher.py"))
    lone = importlib.util.module_from_spec(sp); sp.loader.exec_module(lone)
    check("a script without icon.ico finds no icon", lone.icon_file() is None, repr(lone.icon_file()))
    w = tk.Tk()
    try:
        lone.set_window_icon(w, tk)
        err = None
    except Exception as e:
        err = e
    finally:
        w.destroy()
    check("and setting up its window raises nothing", err is None, "" if err is None else repr(err))
    first = tk.Tk()   # a root made before: the picture must still belong to the window it is for
    w = tk.Tk(); real = dml.WINDOWS; dml.WINDOWS = False   # the Linux way, which Tk on Windows can do as well
    try:
        dml.set_window_icon(w, tk)
        img = getattr(w, "icon_image", None)
        mine = img is not None and str(img) in w.tk.call("image", "names")   # in this window's Tk, not the first root's
        check("off Windows the window gets the icon as a 256-pixel picture of its own", mine and img.width() == 256,
              repr((mine, img and img.width())))
    finally:
        dml.WINDOWS = real; w.destroy(); first.destroy()

def new_paths():
    """The paths RecompLauncher uses: damaged CHDs, --data, prepare's arguments and exit codes, run's words."""
    import struct
    R = os.path.join(T, "rl"); os.makedirs(R, exist_ok=True)
    # a CHD cut short (still being copied) or with a map past its end is refused with a Fail, never a crash
    disc = os.path.join(R, "Dave Mirra BMX"); os.makedirs(disc, exist_ok=True)
    short = os.path.join(disc, "short.chd")
    open(short, "wb").write(b"MComprHD" + bytes(32))
    head = b"MComprHD" + struct.pack(">II", 124, 5) + b"cdlz" + b"cdzl" + bytes(8) + struct.pack(">QQQ", 19584 * 4, 1 << 30, 0)
    head += struct.pack(">II", 19584, 2448) + bytes(60)
    nomap = os.path.join(disc, "nomap.chd")
    open(nomap, "wb").write(head)
    for name, p in (("cut short", short), ("map past its end", nomap)):
        try:
            dml.iso_root_files(p); ok, why = False, "no error"
        except dml.Fail as e:
            ok, why = "damaged or not complete" in str(e), str(e)
        except Exception as e:
            ok, why = False, "%s: %s" % (type(e).__name__, e)
        check("a .chd %s is refused with a message" % name, ok, why[:90])
    # a header with no unit size, and a track list that points back at itself, are messages (no crash, no hang)
    odd = os.path.join(R, "odd"); os.makedirs(odd, exist_ok=True)
    nounit = os.path.join(odd, "nounit.chd")
    open(nounit, "wb").write(head[:60] + struct.pack(">I", 0) + head[64:])
    track1 = b"TRACK:1 TYPE:MODE2_RAW SUBTYPE:NONE FRAMES:8 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0\0"
    loop = os.path.join(odd, "loop.chd")   # uncompressed, 1 hunk, map at 124, its one track entry at 128 points at 128
    open(loop, "wb").write(b"MComprHD" + struct.pack(">II", 124, 5) + bytes(16) + struct.pack(">QQQ", 19584, 124, 128)
                           + struct.pack(">II", 19584, 2448) + bytes(60) + bytes(4)
                           + b"CHT2" + struct.pack(">IQ", len(track1), 128) + track1)
    for name, p, said in (("with no unit size", nounit, "not a CD image"), ("whose track list loops", loop, "loops")):
        try:
            dml.iso_root_files(p); ok, why = False, "no error"
        except dml.Fail as e:
            ok, why = said in str(e), str(e)
        except Exception as e:
            ok, why = False, "%s: %s" % (type(e).__name__, e)
        check("a .chd %s is refused with a message" % name, ok, why[:90])
    P = dml.Paths(R); C = dml.Config(P.cfg)
    try:
        found = dml.find_discs(P, C); check("the disc folder with damaged .chd files is looked through", found == {}, repr(found))
    except Exception as e:
        check("the disc folder with damaged .chd files is looked through", False, "%s: %s" % (type(e).__name__, e))
    # --data: the cards are copied once, never moved, never replaced
    P.data = os.path.join(R, "recompdata"); P.use("dmbmx")
    os.makedirs(P.game, exist_ok=True)
    card = os.path.join(P.game, "memcard1.mcd"); open(card, "wb").write(b"A" * 128)
    said = []
    dml.bring_saves(P, said.append)
    copy = os.path.join(P.home, "memcard1.mcd")
    check("--data: the card is copied", os.path.isfile(copy) and open(copy, "rb").read() == b"A" * 128 and os.path.isfile(card))
    open(copy, "wb").write(b"B" * 128)
    dml.bring_saves(P, said.append)
    check("--data: a card already there is never replaced", open(copy, "rb").read() == b"B" * 128 and open(card, "rb").read() == b"A" * 128)
    # prepare: wrong words, no disc, and downloads needed but not allowed
    E = os.path.join(T, "rl-empty"); os.makedirs(E, exist_ok=True)
    fake = os.path.join(E, "fake.bin"); open(fake, "wb").write(bytes(2352 * 20))
    check("prepare: a word it does not know gives exit 1", dml.cli(["--root", E, "prepare", "--bogus"]) == 1)
    check("prepare: no disc gives exit 1", dml.cli(["--root", E, "prepare"]) == 1)
    check("prepare: an image with no game on it gives exit 2 (wrong-input)", dml.cli(["--root", E, "prepare", "--dmbmx=" + fake]) == 2)
    real_ident = dml.identify_disc
    dml.identify_disc = lambda P, C, path: "SLUS_010.26"   # the fake image read as Freestyle's disc
    try:
        check("prepare: downloads needed but not allowed give exit 3", dml.cli(["--root", E, "prepare", "--dmbmx=" + fake]) == 3)
    finally:
        dml.identify_disc = real_ident
    # run: the words after it go to the game, the game's exit code comes back, --data is where it runs
    open(P.exe, "wb").write(b"")
    seen = {}

    class FakeGame:
        def __init__(self, args, **kw):
            seen["args"], seen["cwd"] = args, kw.get("cwd")

        def wait(self):
            return 7
    real = dml.subprocess.Popen
    dml.subprocess.Popen = FakeGame
    try:
        rc = dml.cli(["--root", R, "run", "--game", "dmbmx", "--disc", fake, "--data", P.data, "--set", "volume=0"])
    finally:
        dml.subprocess.Popen = real
    check("run: the game's exit code comes back", rc == 7, repr(rc))
    check("run: the words after it go to the game", seen.get("args", [])[-2:] == ["--set", "volume=0"], repr(seen.get("args")))
    check("run: with --data the game runs in the data folder", os.path.normcase(seen.get("cwd") or "") == os.path.normcase(P.home),
          repr(seen.get("cwd")))
    check("run: the log is copied to the top of the data folder", os.path.isfile(os.path.join(P.data, dml.RUN_LOG)))
    # a game that cannot be started gives exit 4 (recomplauncher.json says what it means), never the game's own 1
    N = os.path.join(T, "rl-notbuilt"); os.makedirs(N, exist_ok=True)
    rc = dml.cli(["--root", N, "run", "--game", "dmbmx", "--disc", fake])
    check("run: a game not built yet gives exit 4", rc == dml.RUN_NOT_STARTED == 4, repr(rc))
    rc = dml.cli(["--root", N, "run", "--game", "dmbmx", "--disc", os.path.join(N, "moved", "gone.cue")])
    check("run: a disc image that has moved gives exit 4", rc == 4, repr(rc))
    rc = dml.cli(["--root", N, "status", "--game", "dmbmx", "--disc", os.path.join(N, "moved", "gone.cue")])
    check("other words with a disc that has moved still give exit 1", rc == 1, repr(rc))

def helpers():
    """The small helpers the release and the CHD write-out rest on."""
    import struct
    H = os.path.join(T, "helpers"); os.makedirs(H, exist_ok=True)
    # release_tag: the version a packaged launcher carries; nothing, empty or odd text gives None
    had = hasattr(sys, "_MEIPASS")
    try:
        check("release_tag: none outside a packaged launcher", (dml.release_tag() is None) if not had else True)
        sys._MEIPASS = H
        for text, want in (("v1.2.3\n", "v1.2.3"), ("\n", None), ("../x\n", None), ("1.2.3\n", None)):
            open(os.path.join(H, "release_tag.txt"), "w").write(text)
            check("release_tag: %r gives %r" % (text.strip(), want), dml.release_tag() == want, repr(dml.release_tag()))
    finally:
        if not had:
            del sys._MEIPASS
    # child_env: a packaged Linux launcher gives its programs the library path from before it started
    frozen, windows = dml.FROZEN, dml.WINDOWS
    try:
        dml.FROZEN, dml.WINDOWS = True, False
        e = dml.child_env({"LD_LIBRARY_PATH": "/bundle", "LD_LIBRARY_PATH_ORIG": "/usr/lib/x", "A": "1"})
        check("child_env: LD_LIBRARY_PATH back from LD_LIBRARY_PATH_ORIG", e.get("LD_LIBRARY_PATH") == "/usr/lib/x"
              and "LD_LIBRARY_PATH_ORIG" not in e and e.get("A") == "1", repr(e))
        e = dml.child_env({"LD_LIBRARY_PATH": "/bundle"})
        check("child_env: no LD_LIBRARY_PATH when there was none before", "LD_LIBRARY_PATH" not in e, repr(e))
        dml.FROZEN, dml.WINDOWS = True, True
        check("child_env: unchanged on Windows", dml.child_env({"X": "1"}) == {"X": "1"})
        dml.FROZEN = False
        check("child_env: unchanged when not packaged", dml.child_env(None) is None)
        # default_root: APPIMAGE counts only when this program is inside APPDIR
        dml.FROZEN, dml.WINDOWS = True, False
        exe_real, env_keep = sys.executable, {k: os.environ.get(k) for k in ("APPIMAGE", "APPDIR")}
        try:
            mine = os.path.join(H, "AppDir"); os.makedirs(mine, exist_ok=True)
            sys.executable = os.path.join(mine, "Dave Mirra Freestyle BMX")
            os.environ["APPIMAGE"] = os.path.join(H, "far", "Game.AppImage")
            os.environ["APPDIR"] = mine
            check("default_root: our own AppImage keeps its folders next to the AppImage file",
                  dml.default_root() == os.path.join(H, "far"), dml.default_root())
            os.environ["APPDIR"] = os.path.join(H, "OtherAppDir")
            check("default_root: an APPIMAGE inherited from another program is not ours",
                  dml.default_root() == mine, dml.default_root())
        finally:
            sys.executable = exe_real
            for k, v in env_keep.items():
                if v is None:
                    os.environ.pop(k, None)
                else:
                    os.environ[k] = v
    finally:
        dml.FROZEN, dml.WINDOWS = frozen, windows
    # CHD: a header that claims more than a CD holds is refused; the write-out folder follows the header's SHA-1
    head = lambda logical, sha: (b"MComprHD" + struct.pack(">II", 124, 5) + b"cdlz" + b"cdzl" + bytes(8)
                                 + struct.pack(">QQQ", logical, 124, 0) + struct.pack(">II", 19584, 2448) + bytes(20) + sha + bytes(20))
    huge = os.path.join(H, "huge.chd"); open(huge, "wb").write(head(1 << 62, b"\1" * 20))
    try:
        dml.Chd(huge); ok, why = False, "no error"
    except dml.Fail as e:
        ok, why = "not a CD image" in str(e), str(e)
    except Exception as e:
        ok, why = False, "%s: %s" % (type(e).__name__, e)
    check("a .chd header that claims more than a CD holds is refused", ok, why[:80])
    dml.CHD_CACHE[0] = os.path.join(H, "chd")
    a, b = os.path.join(H, "a.chd"), os.path.join(H, "moved", "b.chd")
    os.makedirs(os.path.dirname(b), exist_ok=True)
    open(a, "wb").write(head(19584, b"\2" * 20)); open(b, "wb").write(head(19584, b"\2" * 20))
    check("a moved or renamed .chd finds the same written-out copy", dml.chd_out_paths(a) == dml.chd_out_paths(b))
    check("not written out yet: chd_ready is False", not dml.chd_ready(a))
    d, cue, binp = dml.chd_out_paths(a)
    os.makedirs(d, exist_ok=True)
    for p in (cue, binp, os.path.join(d, "done")):
        open(p, "w").close()
    check("written out: chd_ready is True", dml.chd_ready(a) and dml.chd_ready(b))
    # the map reader on scripted bits (the Huffman codes and the bit fields), without a real CHD
    import io, binascii
    script = {}

    class FakeBits:
        def __init__(self, data):
            self.vals = list(script["bits"])

        def read(self, n):
            return self.vals.pop(0)

    class FakeHuff:
        def __init__(self, bits):
            self.codes = list(script["codes"])

        def decode(self, bits):
            return self.codes.pop(0)

    def read_map(codes, bits, firstoffs, stored, widths=(20, 16, 16)):
        script.update(codes=codes, bits=bits)
        raw = b"".join(bytes([c]) + l.to_bytes(3, "big") + (o & (2 ** 48 - 1)).to_bytes(6, "big") + k.to_bytes(2, "big")
                       for c, l, o, k in stored)
        mh = struct.pack(">I", 0) + firstoffs.to_bytes(6, "big") + struct.pack(">H", binascii.crc_hqx(raw, 0xFFFF)) + bytes(widths) + b"\0"
        c = dml.Chd.__new__(dml.Chd)
        c.path, c.f, c.size, c.hunks, c.hunkbytes, c.unitbytes = "x.chd", io.BytesIO(mh), 10 ** 9, len(codes), 19584, 2448
        c.codecs = [b"cdlz", b"cdzl", b"\0\0\0\0", b"\0\0\0\0"]
        return c._read_map(0)
    real_bits, real_huff = dml.ChdBits, dml.ChdHuffman
    dml.ChdBits, dml.ChdHuffman = FakeBits, FakeHuff
    try:
        m = read_map([4, 5, 5, 5], [7, 0, 1, 2], 1000, [(4, 19584, 1000, 7), (5, 0, 0, 0), (5, 0, 1, 0), (5, 0, 2, 0)])
        check("CHD map: a copy of a copy points at the stored hunk", [e[1] for e in m[1:]] == [0, 0, 0], repr(m))
        for name, args in (("a bit width too wide", ([0], [10, 1], 1000, [(0, 10, 1000, 1)], (25, 16, 16))),
                           ("an offset past 48 bits", ([0, 0], [10, 1, 10, 2], 2 ** 48 - 5, [(0, 10, 2 ** 48 - 5, 1), (0, 10, 2 ** 48 + 5, 2)]))):
            try:
                read_map(*args[:4], **({"widths": args[4]} if len(args) > 4 else {}))
                ok, why = name == "an offset past 48 bits", "read (its hunk fails when read)"
            except dml.Fail as e:
                ok, why = True, str(e)
            except Exception as e:
                ok, why = False, "%s: %s" % (type(e).__name__, e)
            check("CHD map: %s gives a message, never a crash" % name, ok, why[:80])
    finally:
        dml.ChdBits, dml.ChdHuffman = real_bits, real_huff
    P = dml.Paths(os.path.join(H, "root")); C = dml.Config(P.cfg)
    C.set("disc", a)
    keys = [k for k, _l, _ok, _t in dml.status(P, C)]
    check("a .chd disc adds the 'written out' row to the status", "chd" in keys, repr(keys))

def close_with_starter():
    """RecompLauncher's Close Game ends only the packed launcher's starter (PyInstaller's bootloader): the launcher
    under it asks the game to close then, and ends a game that does not close. A game that ends first is waited for."""
    if not dml.WINDOWS:
        return
    import subprocess, threading
    game = "import tkinter as tk; r = tk.Tk(); r.after(60000, r.destroy); r.mainloop()"
    stuck = ("import tkinter as tk; r = tk.Tk(); r.protocol('WM_DELETE_WINDOW', lambda: None); "
             "r.after(60000, r.destroy); r.mainloop()")
    old = (os.getppid, dml.FROZEN, dml.CLOSE_WAIT)
    dml.FROZEN, dml.CLOSE_WAIT = True, 3
    try:
        cases = (("a game that closes", game, 0, 1, "ends"),
                 ("a game that does not close", stuck, None, 2, "ends"),
                 ("a game that ends first", "import sys; sys.exit(3)", 3, 0, "stays"),
                 ("the starter gone before the wait", game, 0, 1, "gone"),
                 ("the starter gone, a game with no window", "import time; time.sleep(60)", None, 2, "gone"),
                 ("no one reads the output any more", game, 0, 0, "bad log"),
                 ("a game that does not close, no one reads the output", stuck, None, 0, "bad log"))
        for name, code, want_rc, want_lines, how in cases:
            starter = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
            proc = subprocess.Popen([sys.executable, "-c", code])
            os.getppid = (lambda: 0xFFFFFFF0) if how == "gone" else (lambda: starter.pid)   # no such process
            lines = []
            log = lines.append
            if how == "bad log":
                def log(_text):
                    raise OSError(22, "Invalid argument")
            if how in ("ends", "bad log"):
                time.sleep(2)   # its window is up ("gone": not yet, so the launcher must ask again once it is)
                threading.Timer(0.5, starter.kill).start()
            t0 = time.time()
            rc = dml.wait_for_game(proc, log)
            took = time.time() - t0
            game_gone = proc.poll() is not None
            starter.kill(); starter.wait()
            check("starter ended: %s" % name, len(lines) == want_lines and (want_rc is None or rc == want_rc) and took < 8
                  and game_gone, "rc %r, %.1f s, %r" % (rc, took, lines))
    finally:
        os.getppid, dml.FROZEN, dml.CLOSE_WAIT = old

def config_version():
    """config_version belongs to the game: a new file gets it, the settings never show it, and a save keeps its line."""
    d = os.path.join(T, "cfgver"); os.makedirs(d, exist_ok=True)
    p = os.path.join(d, "dmrecomp.ini")
    check("config_version: in a new file", ("config_version = %d" % dml.CONFIG_VERSION) in dml.default_ini_text().splitlines())
    open(p, "w", newline="\n").write("config_version = 7\nscale = 2\n")
    check("config_version: not among the settings", "config_version" not in dml.read_ini(p))
    dml.write_ini(p, {"scale": "4"})
    check("config_version: kept by a save", open(p).read().splitlines()[:2] == ["config_version = 7", "scale = 4"])
    os.remove(p)
    dml.write_ini(p, {"scale": "2"})
    check("config_version: a save with no file writes it", ("config_version = %d" % dml.CONFIG_VERSION) in open(p).read().splitlines())

def one_folder():
    """How the launcher tells a one-folder build (exe beside _internal) from a one-file one, and which game watches it."""
    H = os.path.join(T, "onefolder"); os.makedirs(os.path.join(H, "_internal"))
    old = (getattr(sys, "_MEIPASS", None), sys.executable, dml.FROZEN)
    try:
        dml.FROZEN, sys.executable, sys._MEIPASS = True, os.path.join(H, "Dave Mirra Freestyle BMX.exe"), os.path.join(H, "_internal")
        check("one-folder: _internal beside the exe", dml._one_folder())
        sys._MEIPASS = os.path.join(T, "_MEI12345")
        check("one-file: unpacked to a temporary folder", not dml._one_folder())
        dml.FROZEN = False
        check("from source: not one-folder", not dml._one_folder())
    finally:
        dml.FROZEN, sys.executable = old[2], old[1]
        if old[0] is None: del sys._MEIPASS
        else: sys._MEIPASS = old[0]
    P = dml.Paths(os.path.join(H, "root")); os.makedirs(os.path.join(P.project, "runtime"))
    check("a project without the front end: no watch", not dml._source_watches(P))
    with open(os.path.join(P.project, "runtime", "plat_win32.c"), "w") as f: f.write("/* old */\n")
    check("an older front end: no watch", not dml._source_watches(P))
    with open(os.path.join(P.project, "runtime", "plat_win32.c"), "w") as f: f.write('getenv("DMRECOMP_WATCH_PID")\n')
    check("a front end that watches DMRECOMP_WATCH_PID", dml._source_watches(P))
    with open(os.path.join(os.path.dirname(os.path.abspath(SRC)), "..", "runtime", "plat_win32.c"), "rb") as f:
        check("the project's own front end watches", b"DMRECOMP_WATCH_PID" in f.read())
    import inspect
    check("compile_game records whether the game watches, for this build only",
          'C.set("build_watch", bk if _source_watches(P) else None)' in inspect.getsource(dml.compile_game))

def sdl_and_settings():
    """A build never downloads SDL2 (only Download and prepare --accept-downloads do), a damaged SDL2.dll is not used,
    and the stick dead zone takes every value the game does."""
    P = dml.Paths(os.path.join(T, "sdlroot")); P.use("dmbmx"); os.makedirs(P.game, exist_ok=True)
    fetched, said = [], []
    real_fetch, real_win = dml.fetch, dml.WINDOWS
    dml.fetch = lambda *a, **k: fetched.append(a) or (_ for _ in ()).throw(dml.Fail("no network in the test"))
    dml.WINDOWS = True
    try:
        dml.place_sdl_win(P, said.append)
        check("a build without SDL2 does not download it, and says so",
              not fetched and any("not downloaded" in s for s in said) and not os.path.exists(os.path.join(P.game, "SDL2.dll")),
              "%r %r" % (fetched, said))
        os.makedirs(P.sdl_win, exist_ok=True)
        for f in dml.SDL_WIN_FILES: open(os.path.join(P.sdl_win, f), "wb").write(b"not the real one")
        said.clear()
        dml.place_sdl_win(P, said.append)
        check("a damaged SDL2.dll in tools is not put beside the game", not fetched and not os.path.exists(os.path.join(P.game, "SDL2.dll"))
              and not dml.sdl_win_ok(P), repr(said))
        # an SDL2.dll beside the game that is not the pinned build is taken away before the game can load it
        open(os.path.join(P.game, "SDL2.dll"), "wb").write(b"a foreign dll")
        said.clear()
        dml.sdl_dll_check(P, said.append)
        check("a foreign SDL2.dll beside the game is removed", not os.path.exists(os.path.join(P.game, "SDL2.dll"))
              and any("not the expected build" in s for s in said), repr(said))
    finally:
        dml.fetch, dml.WINDOWS = real_fetch, real_win
    ok = [v for v in ("0", "7", "30", "40", "50") if dml.valid_setting("stick_deadzone", v)]
    bad = [v for v in ("51", "-1", "960x720", "ten") if dml.valid_setting("stick_deadzone", v)]
    check("stick_deadzone takes 0..50 and nothing else", ok == ["0", "7", "30", "40", "50"] and not bad, "%r %r" % (ok, bad))
    check("skip_intro takes the old 0 and 1", dml.valid_setting("skip_intro", "0") and dml.valid_setting("skip_intro", "1"))
    check("the defaults are as before: intro skipped, no dead zone",
          dml.SCHEMA["skip_intro"][5] == "always" and dml.SCHEMA["stick_deadzone"][5] == "0")

def watch_or_job():
    """play() in a one-folder launcher: a game that watches gets DMRECOMP_WATCH_PID and no job; an older game gets the
    job and no variable, and a job that cannot be made is said; the window's own Play and a one-file launcher get neither."""
    if not dml.WINDOWS:
        return
    game = os.path.join(T, "standin.py")
    P = dml.Paths(T); P.use("dmbmx"); P.exe = sys.executable
    seen = {}

    class FakeGame:
        pid = 0
        def __init__(self, args, **kw):
            seen["env"] = kw.get("env")
            out = kw.get("stdout")
            if seen.get("hold", True) and hasattr(out, "fileno"):   # holds the log open as the real game does,
                seen["held"] = os.dup(out.fileno())                  # until the stand-in for wait_for_game returns

    def running(proc, log):   # stands in for wait_for_game: what the data folder's log is while the game runs
        try:
            if P.data:        # (Close Game may end the launcher at any moment now)
                top, cur = os.path.join(P.data, dml.RUN_LOG), os.path.join(P.home, dml.RUN_LOG)
                seen["top_is_ours"] = os.path.isfile(top) and os.path.samefile(top, cur)
                seen["top_text"] = open(top).read() if os.path.isfile(top) else None
        finally:
            if "held" in seen:
                os.write(seen["held"], b"[game] a line written while it ran\n")
                os.close(seen.pop("held"))
        return 0

    def let_go():   # a run that does not wait (the window's own Play) never reaches running(): the stand-in lets go here
        if "held" in seen:
            os.close(seen.pop("held"))
    old = (dml.subprocess.Popen, dml.end_with_us, dml.wait_for_game, dml.ONE_FOLDER, os.environ.get("DMRECOMP_WATCH_PID"))
    dml.subprocess.Popen, dml.wait_for_game = FakeGame, running
    os.environ["DMRECOMP_WATCH_PID"] = "999999"   # given to this launcher by someone: never passed on as it is
    try:
        # watch: build_watch, build_key; a stale flag (an older launcher rebuilt the game since) means no watch
        for name, one, watch, wait, job_made, want_env, want_job in (
                ("one-folder, a game that watches", True, ("k", "k"), True, True, True, False),
                ("one-folder, an older game", True, (None, "k"), True, True, False, True),
                ("one-folder, an older game, no job", True, (None, "k"), True, False, False, True),
                ("one-folder, rebuilt by an older launcher since", True, ("k", "k2"), True, True, False, True),
                ("one-folder, a v1.2.7 flag whose source cannot be read", True, (True, "k"), True, True, False, True),
                ("the window's own Play", True, ("k", "k"), False, True, False, False),
                ("a one-file launcher", False, ("k", "k"), True, True, False, False)):
            dml.ONE_FOLDER = one
            seen.clear(); calls = []; said = []
            dml.end_with_us = lambda proc: calls.append(proc) or (0x7FFFFFF3 if job_made else None)   # odd: never a real handle
            C = {"debug_console": False, "debug_flags": [], "build_watch": watch[0], "build_key": watch[1]}
            dml.play(P, C, game, said.append, wait=wait)
            let_go()
            env = seen.get("env") or {}
            got_env = env.get("DMRECOMP_WATCH_PID") == str(os.getpid())
            leaked = "DMRECOMP_WATCH_PID" in env and not got_env   # unwatched: no variable at all
            warned = any("could not be tied" in s for s in said)
            check("play: %s" % name, got_env == want_env and not leaked and bool(calls) == want_job
                  and warned == (want_job and not job_made), "env %r, leaked %r, job %r, said %r" % (got_env, leaked, bool(calls), said))
        # the log at the top of the data folder is this run's log from the start (Close Game may end us before a copy)
        dml.ONE_FOLDER = False
        P.data = os.path.join(T, "linkdata"); os.makedirs(P.data, exist_ok=True)
        top, cur = os.path.join(P.data, dml.RUN_LOG), os.path.join(P.home, dml.RUN_LOG)
        open(top, "w").write("an older run\n")
        seen.clear()
        dml.play(P, {"debug_console": False, "debug_flags": []}, game, said.append, wait=True)
        check("run: the data folder's log is this run's while the game runs", seen.get("top_is_ours") is True
              and "an older run" not in (seen.get("top_text") or ""), repr(seen.get("top_text"))[:60])
        entry = [e for e in os.scandir(P.data) if e.name == dml.RUN_LOG]
        check("run: the game's lines are in the data folder's log, and its listing shows their size",
              "written while it ran" in open(top).read() and entry and entry[0].stat().st_size == os.path.getsize(cur),
              "%r vs %r" % (entry[0].stat().st_size if entry else None, os.path.getsize(cur)))
        # a second start moves this run's log aside before it is linked: the other run's log is never published as ours
        os.remove(top); open(top, "w").write("an older run\n")
        real_link = dml.os.link
        def moved_aside_first(a, b):   # the second start moves the log aside just before this run links it
            os.replace(cur, cur + ".aside"); open(cur, "w").write("the second start's log\n")
            return real_link(a, b)
        dml.os.link = moved_aside_first
        seen.clear()
        seen["hold"] = False   # a log can only be moved aside once its game has let go of it (Windows refuses otherwise)
        try:
            dml.play(P, {"debug_console": False, "debug_flags": []}, game, said.append, wait=True)
        finally:
            dml.os.link = real_link
        check("run: a log moved aside by a second start is not published as this run's",
              "second start" not in (seen.get("top_text") or "") and "second start" not in open(top).read()
              and not [n for n in os.listdir(P.data) if n.endswith(".new")], repr(open(top).read()[:40]))
        os.remove(cur + ".aside")
        # a game that does not start leaves the last report alone
        os.remove(top); open(top, "w").write("an older run\n")
        def cannot_start(args, **kw):
            raise OSError(193, "not a valid program")
        dml.subprocess.Popen = cannot_start
        failed = ""
        try:
            dml.play(P, {"debug_console": False, "debug_flags": []}, game, said.append, wait=True)
            started_anyway = True
        except dml.Fail as e:   # a message for the window's Play dialog, not a raw OSError
            started_anyway, failed = False, str(e)
        finally:
            dml.subprocess.Popen = FakeGame
        check("run: a game that does not start leaves the last report", not started_anyway and open(top).read() == "an older run\n"
              and not [n for n in os.listdir(P.data) if n.endswith(".new")], open(top).read()[:40])
        check("run: a game that does not start is a Play message naming it", "could not start the game" in failed
              and "not a valid program" in failed, failed)
        # the launcher's own log handle fails to close after a good start: the game still counts as started (its exit
        # code, not "not started") and is still tied to the launcher
        real_fdopen = dml.os.fdopen
        made, closed = [], []
        class BadClose:   # only the run log (the first file play() opens this way); its close fails once it closed
            def __init__(self, f):
                self.f = f
            def __getattr__(self, k):
                return getattr(self.f, k)
            def close(self):
                self.f.close()
                closed.append(1)
                raise OSError(5, "the log could not be closed")
        def fdopen_once(*a, **kw):
            f = real_fdopen(*a, **kw)
            if made:
                return f
            made.append(1)
            return BadClose(f)
        dml.os.fdopen = fdopen_once
        dml.ONE_FOLDER = True
        seen.clear(); calls = []; rc = "raised"
        dml.end_with_us = lambda proc: calls.append(proc) or 0x7FFFFFF3
        try:
            rc = dml.play(P, {"debug_console": False, "debug_flags": []}, game, said.append, wait=True)
        except (dml.Fail, OSError) as e:
            rc = "raised: %s" % e
        finally:
            dml.os.fdopen = real_fdopen
            dml.ONE_FOLDER = False
            let_go()   # a play() that ended early never reached running(): the stand-in's copy of the handle goes here
        check("run: a log that cannot be closed after a good start: the game counts as started and is tied",
              rc == 0 and len(calls) == 1 and closed == [1], "rc %r, job %r, close failed %r" % (rc, len(calls), len(closed)))
        # a disk where a second name cannot be made: the last report stays during the run, then the copy replaces it
        os.remove(top); open(top, "w").write("an older run\n")
        real_link = dml.os.link
        def no_link(a, b):
            raise OSError(1, "links are not possible here")
        dml.os.link = no_link
        seen.clear()
        try:
            dml.play(P, {"debug_console": False, "debug_flags": []}, game, said.append, wait=True)
        finally:
            dml.os.link = real_link
        check("run: no links: the last report stays while the game runs", seen.get("top_text") == "an older run\n", repr(seen.get("top_text")))
        check("run: no links: the copy replaces it at the end", open(top).read() == open(cur).read() and not os.path.samefile(top, cur)
              and not [n for n in os.listdir(P.data) if n.endswith(".new")])
        # the link is made but cannot take the name (a reader holds the old report): the old report stays, no temporary is left
        os.remove(top); open(top, "w").write("an older run\n")
        real_replace = dml.os.replace
        refused = []
        def held(a, b):
            if os.path.normcase(os.path.abspath(b)) == os.path.normcase(os.path.abspath(top)):
                refused.append(os.path.samefile(a, cur))   # the first refused one is the link to this run's log
                raise PermissionError(13, "the report is open in another program")
            return real_replace(a, b)
        dml.os.replace = held
        seen.clear(); said = []
        try:
            dml.play(P, {"debug_console": False, "debug_flags": []}, game, said.append, wait=True)
        finally:
            dml.os.replace = real_replace
        check("run: the report cannot be replaced: it stays, no temporary left, said",
              refused[:1] == [True] and len(refused) == 2
              and seen.get("top_text") == "an older run\n" and open(top).read() == "an older run\n"
              and not [n for n in os.listdir(P.data) if n.endswith(".new")] and any("could not copy" in s for s in said),
              "%r %r" % (os.listdir(P.data), said[-1:]))
        P.data = None
        # v1.2.7's launcher stored build_watch = True: upgraded once when the game was built from the source there now
        class Cfg(dict):
            def set(self, k, v):
                self[k] = v
        real_bk, real_sw = dml.build_key, dml._source_watches
        dml.ONE_FOLDER = True
        try:
            # the flag afterwards: settled to the key (watches) or None (does not) when built from the source there now;
            # left as it is when the source changed since (the next build settles it)
            def probe(w):
                def source_watches(p, strict=False):
                    if w == "read error":
                        if strict:
                            raise OSError(5, "access denied for a moment")
                        return False
                    return w
                return source_watches
            for name, key_now, watches, want, want_flag in (("the same source, which watches", "k", True, True, "k"),
                                                            ("the source changed since", "k2", True, False, True),
                                                            ("a source that does not watch", "k", False, False, None),
                                                            ("a read error on the source: kept for the next Play",
                                                             "k", "read error", False, True)):
                dml.build_key, dml._source_watches = (lambda p, k=key_now: k), probe(watches)
                C = Cfg(debug_console=False, debug_flags=[], build_watch=True, build_key="k")
                seen.clear(); calls = []
                dml.end_with_us = lambda proc: calls.append(proc) or 0x7FFFFFF3
                dml.play(P, C, game, [].append, wait=True)
                let_go()
                got = (seen.get("env") or {}).get("DMRECOMP_WATCH_PID") == str(os.getpid())
                check("play: a v1.2.7 flag, %s" % name, got == want and bool(calls) != want
                      and C["build_watch"] == want_flag, "watch %r, job %r, flag %r" % (got, bool(calls), C["build_watch"]))
        finally:
            dml.build_key, dml._source_watches = real_bk, real_sw
    finally:
        P.data = None
        dml.subprocess.Popen, dml.end_with_us, dml.wait_for_game, dml.ONE_FOLDER = old[:4]
        if old[4] is None: os.environ.pop("DMRECOMP_WATCH_PID", None)
        else: os.environ["DMRECOMP_WATCH_PID"] = old[4]

def products():
    """The Maximum Remix package (PRODUCT=maxremix): only its game, in a folder whose launcher.json names the other one;
    prepare takes only its disc; the packed product.txt is read; each recomplauncher.json is one game for its own repo."""
    here = os.path.dirname(os.path.abspath(SRC))
    old = (dml.PRODUCT_GAMES, dml.APP_NAME, dml.RELEASES_REPO)
    root = os.path.join(T, "remixpkg"); os.makedirs(root, exist_ok=True)
    json.dump({"game": "dmbmx"}, open(os.path.join(root, "launcher.json"), "w"))   # a folder first used by the other package
    try:
        dml.APP_NAME, dml.PRODUCT_GAMES, dml.RELEASES_REPO = dml.PRODUCTS["maxremix"]
        P = dml.Paths(root); C = dml.Config(P.cfg)
        check("remix package: only its game, and it is the one chosen",
              [g[0] for g in dml.game_list(P)] == ["maxremix"] and P.gid == "maxremix" and C.game == "maxremix",
              "%r %r %r" % (dml.game_list(P), P.gid, C.game))
        try:
            dml.prepare(root, ["--dmbmx=" + os.path.join(T, "x.cue")])
            said = "accepted"
        except dml.Fail as e:
            said = str(e)
        check("remix package: prepare refuses Freestyle's disc and names its own option",
              "not understood" in said and "--maxremix=FILE" in said and "--dmbmx" not in said.split("(use", 1)[-1], said)
        try:
            dml.open_session(root, None, "dmbmx")
            said = "accepted"
        except dml.Fail as e:
            said = str(e)
        check("remix package: --game dmbmx is an unknown game", "unknown game" in said, said)
        real_ident = dml.identify_disc
        dml.identify_disc = lambda P, C, path: "SLUS_010.26"   # Freestyle's disc
        C0 = dml.Config(P.cfg); before = C0.gget("maxremix", "disc")
        try:
            dml.open_session(root, os.path.join(T, "freestyle.cue"), None)
            said = "accepted"
        except dml.Fail as e:
            said = str(e)
        finally:
            dml.identify_disc = real_ident
        check("remix package: Freestyle's disc is refused and the chosen image stays",
              "this launcher is for" in said and dml.Config(P.cfg).gget("maxremix", "disc") == before, said)
        dml.FROZEN, frozen = True, dml.FROZEN
        try:
            dml.update_launcher(P, C, lambda s: None)
            said = "no message"
        except dml.Fail as e:
            said = str(e)
        finally:
            dml.FROZEN = frozen
        check("remix package: a packaged launcher points to its own releases",
              "github.com/ADHD-TISM/Dave-Mirra-Maximum-Remix-Recomp/releases" in said, said)
        check("remix package: the help text names only its game and option",
              "--maxremix=FILE.cue" in dml.usage() and "--dmbmx" not in dml.usage() and "Maximum Remix recompilation" in dml.usage())
        # the window: no game list, and Freestyle's disc is refused by the status line and by Build
        fake = os.path.join(T, "freestyle.bin"); open(fake, "wb").write(b"\0" * 2352)
        cfg = json.load(open(P.cfg)); cfg.setdefault("games", {}).setdefault("maxremix", {})["disc"] = fake
        json.dump(cfg, open(P.cfg, "w"))
        real_ident, real_err, real_loop = dml.identify_disc, None, tk.Tk.mainloop
        errors, seen = [], {}
        dml.identify_disc = lambda P, C, path: "SLUS_010.26"
        def remix_driver(win, n=0):
            from tkinter import messagebox
            nonlocal real_err
            real_err, messagebox.showerror = messagebox.showerror, lambda *a, **k: errors.append(a)
            def walk(w):
                yield w
                for c in w.winfo_children(): yield from walk(c)
            for _ in range(40): win.update(); time.sleep(0.02)
            seen["title"] = win.title()
            seen["box"] = [w.winfo_manager() for w in walk(win) if isinstance(w, ttk.Combobox)   # the header's game list
                           and any(isinstance(s, ttk.Label) and str(s.cget("text")) == dml.APP_NAME for s in w.master.winfo_children())]
            seen["texts"] = [str(w.cget("text")) for w in walk(win) if isinstance(w, ttk.Label)]
            entry = [w for w in walk(win) if isinstance(w, ttk.Entry) and not isinstance(w, ttk.Combobox)
                     and any(isinstance(s, ttk.Button) and str(s.cget("text")) == "Browse..." for s in w.master.winfo_children())][0]
            win.setvar(str(entry.cget("textvariable")), os.path.join(T, "other", "freestyle.bin"))
            other = os.path.join(T, "other"); os.makedirs(other, exist_ok=True); open(os.path.join(other, "freestyle.bin"), "wb").write(b"\0" * 2352)
            [w for w in walk(win) if isinstance(w, ttk.Button) and str(w.cget("text")) == "Build the game"][0].invoke()
            for _ in range(10): win.update(); time.sleep(0.02)
            seen["disc_after"] = dml.Config(P.cfg).gget("maxremix", "disc")
            win.destroy()
        tk.Tk.mainloop = remix_driver
        try:
            dml.gui(root)
        finally:
            tk.Tk.mainloop, dml.identify_disc = real_loop, real_ident
            if real_err:
                from tkinter import messagebox
                messagebox.showerror = real_err
        check("remix window: its own name, no game list",
              seen.get("title") == dml.APP_NAME and seen.get("box") and all(m == "" for m in seen["box"]), repr(seen.get("box")))
        check("remix window: the status line refuses Freestyle's disc",
              any("this launcher is for" in s for s in seen.get("texts", [])))
        check("remix window: Build refuses a typed Freestyle path and keeps the chosen image",
              any("this launcher is for" in str(a) for a in errors) and seen.get("disc_after") == fake, "%r %r" % (errors[-1:], seen.get("disc_after")))
    finally:
        dml.PRODUCT_GAMES, dml.APP_NAME, dml.RELEASES_REPO = old
    # product.txt, as build_exe.sh packs it
    real = getattr(sys, "_MEIPASS", None)
    got = []
    for text in ("maxremix\n", "dmbmx\n", "something else\n", None):
        d = os.path.join(T, "meipass-%d" % len(got)); os.makedirs(d, exist_ok=True)
        if text is not None:
            open(os.path.join(d, "product.txt"), "w").write(text)
        sys._MEIPASS = d
        got.append(dml.packed_product())
    if real is None: del sys._MEIPASS
    else: sys._MEIPASS = real
    got.append(dml.packed_product() if real is None else "dmbmx")   # run from source: no packed files at all
    check("product.txt: maxremix, dmbmx, anything else and none", got == ["maxremix", "dmbmx", "dmbmx", "dmbmx", "dmbmx"], repr(got))
    # one zip unpacked over the other: the program's own name wins over the shared _internal's product.txt
    real_exe, got = sys.executable, []
    try:
        for text, exe in (("maxremix\n", "Dave Mirra Freestyle BMX.exe"), ("dmbmx\n", "Dave Mirra Maximum Remix.exe"),
                          ("maxremix\n", "renamed.exe")):
            d = os.path.join(T, "meipass-x%d" % len(got)); os.makedirs(d, exist_ok=True)
            open(os.path.join(d, "product.txt"), "w").write(text)
            sys._MEIPASS, sys.executable = d, os.path.join(d, exe)
            got.append(dml.packed_product())
    finally:
        sys.executable = real_exe
        if real is None: del sys._MEIPASS
        else: sys._MEIPASS = real
    check("product.txt: a program named as the other package is that package; a renamed one keeps product.txt",
          got == ["dmbmx", "maxremix", "maxremix"], repr(got))
    # the two RecompLauncher files: one game each, their own repo and program, prepare and run for that game only
    # input ids are RecompLauncher's key for the disc a player picked: never change a shipped one (Freestyle: "bmx")
    for path, gid, repo, prog, inp in ((os.path.join(here, "..", "recomplauncher.json"), "dmbmx", dml.REPO, "Dave Mirra Freestyle BMX", "bmx"),
                                  (os.path.join(here, "..", "products", "maxremix", "recomplauncher.json"), "maxremix",
                                   dml.PRODUCTS["maxremix"][2], "Dave Mirra Maximum Remix", "game")):
        m = json.load(open(path, encoding="utf-8"))
        ins = [i["id"] for i in m["inputs"]]
        ok = (m["repo"] == repo and "games" not in m and ins == [inp] and dml.PREPARE_INPUTS[gid] == inp
              and m["start"]["program"] == ["python/%s.exe" % prog, prog] and m["prepare"]["program"] == ["python/%s.exe" % prog, prog]
              and m["prepare"]["args"] == RUNS + ["prepare", "--%s={input:%s}" % (gid, ins[0])]
              and m["start"]["args"] == RUNS + ["run", "--game", gid, "--disc", "{input:%s}" % ins[0], "--data", "{data}"]
              and m["prepare"]["done"] == ["{install}/game/%s/%s" % (gid, dml.PREPARED)]
              and all(s.startswith("{data}/%s/" % gid) for s in m["saves"]))
        check("recomplauncher.json for %s: one game, its own repo, program, setup and saves" % gid, ok, path)
    a = json.load(open(os.path.join(here, "..", "recomplauncher.json"), encoding="utf-8"))
    b = json.load(open(os.path.join(here, "..", "products", "maxremix", "recomplauncher.json"), encoding="utf-8"))
    same = [k for k in ("settings", "folders", "actions", "exit_codes", "looks", "system") if a.get(k) != b.get(k)]
    check("the two recomplauncher.json files have the same settings and the rest", not same, repr(same))

def release_runner():
    """The Windows release runs this file with its own Python (launcher/mkrelease.py): the zip it packs, the files it
    reads beside this file, the Linux program that gets the same first words, Close Game, and what it refuses."""
    import inspect, hashlib, subprocess, zipfile
    here = os.path.dirname(os.path.abspath(SRC))
    # the Linux program gets "-I {install}/dmlauncher.py" too and leaves it out
    seen, real_cli = [], dml.cli
    dml.cli = lambda argv: seen.append(list(argv)) or 0
    try:
        dml.main(["-I", "C:/games/Dave Mirra Freestyle BMX/dmlauncher.py", "status"])
        dml.main(["status", "-I"])
    finally:
        dml.cli = real_cli
    check("the first words for the release's Python are left out; others are kept", seen == [["status"], ["status", "-I"]], repr(seen))
    # beside this file: release_tag.txt and product.txt make it a release, of that package, that never updates itself
    rel = os.path.join(T, "relrun"); os.makedirs(rel, exist_ok=True)
    shutil.copy(SRC, os.path.join(rel, "dmlauncher.py"))
    open(os.path.join(rel, "release_tag.txt"), "w").write("v9.9.9\n")
    open(os.path.join(rel, "product.txt"), "w").write("maxremix\n")
    # no network either way: a broken guard would otherwise look for tags and download the project
    code = ("import sys; sys.path.insert(0, sys.argv[1]); import dmlauncher as d; print(d.RUNNER, d.release_tag(), d.PRODUCT)\n"
            "def offline(*a, **k): raise d.Fail('offline: the guard let it through')\n"
            "d.latest_tag = d.fetch_project_zip = d.fetch = offline\n"
            "try:\n d.update_launcher(d.Paths(sys.argv[1]), None, print)\nexcept d.Fail as e:\n print('refused', e)")
    r = subprocess.run([sys.executable, "-I", "-c", code, rel], capture_output=True, text=True)
    lines = r.stdout.splitlines()
    check("a release beside its files: %s, its version and package" % ("the runner" if dml.WINDOWS else "not a Windows runner"),
          lines[:1] == ["%s v9.9.9 maxremix" % dml.WINDOWS], repr(r.stdout + r.stderr))
    check("a release never replaces its own launcher file", len(lines) > 1 and lines[1].startswith("refused") and "came with a release" in lines[1]
          and "Dave-Mirra-Maximum-Remix-Recomp" in lines[1], repr(lines))
    check("from source (no release_tag.txt beside it): not a release", not dml.RUNNER and dml.release_tag() is None)
    # the code translator runs with python.exe beside the renamed pythonw.exe
    py = os.path.join(T, "pyrun"); os.makedirs(py, exist_ok=True)
    for n in ("Dave Mirra Freestyle BMX.exe", "python.exe"):
        open(os.path.join(py, n), "wb").close()
    old = (sys.executable, dml.FROZEN)
    try:
        sys.executable, dml.FROZEN = os.path.join(py, "Dave Mirra Freestyle BMX.exe"), False
        want = os.path.join(py, "python.exe") if dml.WINDOWS else sys.executable
        check("the code translator runs with the release's python.exe", dml.Paths(T).tool_python == want, dml.Paths(T).tool_python)
    finally:
        sys.executable, dml.FROZEN = old
    # Close Game: the runner, like a one-folder program, is what RecompLauncher ends: a game that cannot watch it is
    # tied to it (a job), one that can watches it; from source, neither
    import types
    root = os.path.join(T, "runnerplay"); os.makedirs(os.path.join(root, "game", "dmbmx"), exist_ok=True)
    P, C = dml.Paths(root), dml.Config(os.path.join(root, "launcher.json"))
    img = os.path.join(root, "d.bin"); open(img, "wb").write(b"\0" * 2352)
    open(P.exe, "wb").close()
    saved = {k: getattr(dml, k) for k in ("ONE_FOLDER", "RUNNER", "end_with_us", "_publish_and_wait", "built_ok", "generated_ok", "build_key")}
    real_popen, got = dml.subprocess.Popen, []
    try:
        dml.subprocess.Popen = lambda *a, **k: (got.append(("env", (k.get("env") or {}).get("DMRECOMP_WATCH_PID"))), types.SimpleNamespace(pid=1, wait=lambda: 0))[1]
        dml.end_with_us = lambda proc: got.append(("job",)) or None
        dml._publish_and_wait = lambda *a, **k: 0
        dml.built_ok = dml.generated_ok = lambda *a, **k: True
        dml.build_key = lambda P: "k"
        for one_folder, runner, watch in ((False, True, None), (False, True, "k"), (False, False, None)):
            dml.ONE_FOLDER, dml.RUNNER = one_folder, runner
            C.set("build_key", "k"); C.set("build_watch", watch)
            del got[:]
            try:
                dml.play(P, C, img, lambda s: None, wait=True)
            except dml.Fail:
                pass
            seen = [g[0] if g[0] == "job" else ("watch" if g[1] else "none") for g in got]
            want = (["none", "job"] if runner and not watch else ["watch"] if runner else ["none"]) if dml.WINDOWS else ["none"]
            check("Close Game (%s, %s): %s" % ("runner" if runner else "from source", "a watching build" if watch else "an older build", want),
                  seen == want, repr(got))
    finally:
        dml.subprocess.Popen = real_popen
        for k, v in saved.items():
            setattr(dml, k, v)
    # what it prints is UTF-8 whatever the letters, also under a Python that prints in Windows' code page (the release's)
    odd = os.path.join(T, "\u0141\u00f3d\u017a \u65e5\u672c.cue")
    env = {k: v for k, v in os.environ.items() if not k.startswith("PYTHON")}
    r = subprocess.run([sys.executable, "-I", "-X", "utf8=0", os.path.join(rel, "dmlauncher.py"), "--root", os.path.join(T, "relroot"),
                        "--disc", odd, "--game", "maxremix", "run"], capture_output=True, env=env)
    check("a missing disc with any letters in its name exits 4, named in UTF-8", r.returncode == dml.RUN_NOT_STARTED and odd.encode("utf-8") in r.stdout,
          "%r %r" % (r.returncode, r.stdout[-200:]))
    # the zip, from a made-up Python folder checked like the real one
    spec2 = importlib.util.spec_from_file_location("mkrelease", os.path.join(here, "mkrelease.py"))
    mk = importlib.util.module_from_spec(spec2); spec2.loader.exec_module(mk)
    check("the real pin covers HTTPS and the windowless Python", len(mk.PY_FILES) == 35 and all(n in mk.PY_FILES for n in (
        "_ssl.pyd", "libssl-3.dll", "_socket.pyd", "pythonw.exe", "python.exe", "python312._pth", "python312.zip", "_lzma.pyd", "_ctypes.pyd")))
    real_read = lambda rel: open(os.path.join(here, "..", rel), "rb").read()
    check("the pin is the launcher's", mk.launcher_pins(real_read) == dml.PY_SHA256 and dml.PY_URL.endswith(mk.PY_NAME + ".zip"))
    # what the release's Python runs at every start: a message and exit 4 only for the game's own program started bare
    import types
    def site_run(argv, orig, exe):
        shown, ended = [], []
        fakes = {"sys": types.SimpleNamespace(argv=argv, orig_argv=orig, executable=exe),
                 "os": types.SimpleNamespace(path=os.path, _exit=lambda c: ended.append(c)),
                 "ctypes": types.SimpleNamespace(windll=types.SimpleNamespace(user32=types.SimpleNamespace(MessageBoxW=lambda *a: shown.append(a[1:3])))) }
        real = {k: sys.modules.get(k) for k in fakes}
        sys.modules.update(fakes)
        try:
            exec(mk.sitecustomize("Dave Mirra Freestyle BMX", "ADHD-TISM/Dave-Mirra-Recomp"), {"__name__": "sitecustomize"})
        finally:
            for k, v in real.items():
                sys.modules[k] = v
        return shown, ended
    game = os.path.join("C:\\x", "python", "Dave Mirra Freestyle BMX.exe")
    shown, ended = site_run([""], [game], game)
    check("the game's program started bare: a message naming the game and the README, then exit 4",
          ended == [4] and len(shown) == 1 and shown[0][1] == "Dave Mirra Freestyle BMX" and "Add Dave Mirra Freestyle BMX in RecompLauncher" in shown[0][0]
          and "github.com/ADHD-TISM/Dave-Mirra-Recomp" in shown[0][0], repr((shown, ended)))
    for what, argv, orig, exe in (("RecompLauncher's start", ["C:/x/dmlauncher.py", "run"], [game, "-I", "C:/x/dmlauncher.py", "run"], game),
                                  ("the code translator", ["tools/regen.py"], ["python.exe", "-I", "tools/regen.py"], "C:/x/python/python.exe"),
                                  ("python.exe by hand", [""], ["C:/x/python/python.exe"], "C:/x/python/python.exe"),
                                  ("the program with only -I", [""], [game, "-I"], game), ("-c", ["-c"], [game, "-c", "pass"], game)):
        check("%s goes on, with no message" % what, site_run(argv, orig, exe) == ([], []))
    pyd = os.path.join(T, "pyembed"); os.makedirs(pyd, exist_ok=True)
    fake = {}
    for n in ("python.exe", "pythonw.exe", "python312.dll", "python312._pth", "_ssl.pyd", "LICENSE.txt"):
        body = b"python312.zip\r\n.\r\n\r\n# Uncomment to run site.main() automatically\r\n#import site\r\n" if n.endswith("._pth") else n.encode()
        open(os.path.join(pyd, n), "wb").write(body)
        fake[n] = hashlib.sha256(body).hexdigest()
    open(os.path.join(pyd, mk.MARK), "w").write(mk.PY_NAME + "\n")
    out = os.path.join(T, "relzip")
    for pid, prog in (("dmbmx", "Dave Mirra Freestyle BMX"), ("maxremix", "Dave Mirra Maximum Remix")):
        mk.main([pid, "v9.9.9", out, "--python-dir", pyd], pinned=fake, read=real_read)
        stem = {"dmbmx": "DaveMirraFreestyleBMX", "maxremix": "DaveMirraMaximumRemix"}[pid]
        with zipfile.ZipFile(os.path.join(out, "%s-v9.9.9-Windows-x64.zip" % stem)) as z:
            names = set(z.namelist())
            top = prog + "/"
            want = {top + n for n in ("python/%s.exe" % prog, "python/python.exe", "dmlauncher.py", "icon.ico", "release_tag.txt",
                                      "product.txt", "recomplauncher.json", "LICENSE.txt", "THIRD_PARTY_NOTICES.txt")}
            ok = (want <= names and top + "python/pythonw.exe" not in names and z.read(top + "python/%s.exe" % prog) == b"pythonw.exe"
                  and z.read(top + "release_tag.txt") == b"v9.9.9\n" and z.read(top + "product.txt") == (pid + "\n").encode()
                  and json.loads(z.read(top + "recomplauncher.json"))["start"]["program"][0] == "python/%s.exe" % prog
                  and z.read(top + "dmlauncher.py") == open(SRC, "rb").read()
                  and b"\nimport site" in z.read(top + "python/python312._pth") and b"#import site" not in z.read(top + "python/python312._pth")
                  and b'sys.argv == [""]' in z.read(top + "python/sitecustomize.py") and prog.encode() in z.read(top + "python/sitecustomize.py")
                  and b"__PROG__" not in z.read(top + "python/sitecustomize.py")
                  and b"import site" in z.read(top + "THIRD_PARTY_NOTICES.txt") and b"sitecustomize.py" in z.read(top + "THIRD_PARTY_NOTICES.txt")
                  and b"unchanged" not in z.read(top + "THIRD_PARTY_NOTICES.txt")
                  and z.read(top + "LICENSE.txt") == real_read("LICENSE")
                  and not any(n.endswith(".exe") and "/python/" not in n for n in names) and all(n.startswith(top) for n in names))
        check("release zip for %s: one folder, the runner under the game's name, the launcher, its version and package" % pid, ok, repr(sorted(names)))
    def refused(how, manifest=None):
        read = lambda rel: manifest if (manifest is not None and rel.endswith("recomplauncher.json")) else real_read(rel)
        try:
            mk.main(["dmbmx", "v9.9.9", out, "--python-dir", pyd], pinned=fake, read=read)
        except SystemExit:
            return True
        return False
    m = json.load(open(os.path.join(here, "..", "recomplauncher.json"), encoding="utf-8")); m["start"]["args"] = m["start"]["args"][2:]
    check("a setup file that does not start the launcher with the release's Python is refused", refused("manifest", json.dumps(m).encode()))
    check("a setup file that is not JSON is refused", refused("manifest", b"{"))
    os.remove(os.path.join(pyd, "_ssl.pyd"))
    check("a Python folder missing a pinned file is refused", refused("missing"))
    open(os.path.join(pyd, "_ssl.pyd"), "wb").write(b"changed")
    check("a Python folder with a changed file is refused", refused("changed"))
    open(os.path.join(pyd, "_ssl.pyd"), "wb").write(b"_ssl.pyd")
    os.remove(os.path.join(pyd, mk.MARK))
    check("an unmarked Python folder is refused", refused("unmarked"))
    for bad in ("v1.2.3x!", "v\u0661.2.3", "1.2.3"):
        try:
            mk.main(["dmbmx", bad, out, "--python-dir", pyd], pinned=fake, read=real_read)
            check("version %r is refused" % bad, False)
        except SystemExit:
            check("version %r is refused" % bad, True)


def setup_step():
    """RecompLauncher's setup step: a wrong image is a "wrong-input <id>" line (before any download), and the prepared
    marker of prepare.done is there only after a finished build."""
    import io, contextlib
    root = os.path.join(T, "setupstep"); os.makedirs(root, exist_ok=True)
    img = os.path.join(root, "disc.bin"); open(img, "wb").write(b"\0" * 2352)
    saved = {k: getattr(dml, k) for k in ("identify_disc", "toolchain_ok", "project_ok", "generate", "compile_game",
                                          "write_out_chd", "install_toolchain", "install_project", "install_sdl_win",
                                          "load_profiles")}
    fetched = []
    try:
        dml.install_toolchain = dml.install_project = dml.install_sdl_win = lambda *a, **k: fetched.append(a)
        P = dml.Paths(root); C = dml.Config(P.cfg)
        for exe, gid, want in (("SLUS_010.26", "dmbmx", None), ("SLUS_013.47", "dmbmx", "Maximum Remix, not"),
                               ("SLUS_999.99", "maxremix", "SLUS_999.99"), ("", "dmbmx", "not a PlayStation game disc")):
            dml.identify_disc = lambda P, C, path, exe=exe: exe
            why = dml.disc_problem(P, C, gid, img)
            check("setup step: %s for %s: %s" % (exe or "no game", gid, want or "fine"),
                  (why is None) if want is None else (bool(why) and want in why), repr(why))
        why = dml.disc_problem(P, C, "dmbmx", os.path.join(root, "gone.cue"))
        check("setup step: a missing image says so and asks for the disc", bool(why) and "not found" in why
              and why.endswith("Choose your Dave Mirra Freestyle BMX disc image (the USA release, SLUS-01026)."), repr(why))
        def locked(P, C, path):
            raise PermissionError(13, "Permission denied", path)
        dml.identify_disc = locked
        why = dml.disc_problem(P, C, "dmbmx", img)
        check("setup step: an image that cannot be read says so in plain words",
              bool(why) and why.startswith("disc.bin could not be read (Permission denied).") and "Errno" not in why, repr(why))
        def bin_locked(P, C, path):   # the .cue reads, its track does not: the reason names the track
            raise PermissionError(13, "Permission denied", os.path.join(root, "track 1.bin"))
        dml.identify_disc = bin_locked
        why = dml.disc_problem(P, C, "dmbmx", img)
        check("setup step: a locked track behind a readable image is named, not the image",
              bool(why) and why.startswith("track 1.bin could not be read"), repr(why))
        # prepare: the wrong disc is a wrong-input line for the manifest's input id, exit 2, nothing downloaded; an image
        # remembered from before that has gone bad does not get in the way of checking the one given
        cfg = json.load(open(P.cfg)) if os.path.isfile(P.cfg) else {}
        cfg.setdefault("games", {}).setdefault("dmbmx", {})["disc"] = os.path.join(root, "moved-away.cue")
        json.dump(cfg, open(P.cfg, "w"))
        dml.identify_disc = lambda P, C, path: "SLUS_013.47"
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = dml.prepare(root, ["--dmbmx=" + img, "--accept-downloads"])
        lines = out.getvalue().splitlines()
        check("setup step: prepare with Remix's disc for Freestyle: wrong-input bmx, exit 2, no download",
              rc == 2 and lines[-1:] and lines[-1].startswith("wrong-input bmx This image is") and not fetched, repr((rc, lines[-1:], fetched)))
        # the marker: removed before the build, written only when it finished
        dml.identify_disc = lambda P, C, path: "SLUS_010.26"
        dml.toolchain_ok = dml.project_ok = lambda P: True
        dml.load_profiles = lambda P: {i: {"id": i, "name": n, "exe": e} for i, n, e in dml.BUILTIN_GAMES}
        dml.write_out_chd = dml.generate = lambda *a, **k: None
        marker = os.path.join(root, "game", "dmbmx", dml.PREPARED)
        os.makedirs(os.path.dirname(marker), exist_ok=True); open(marker, "w").write("old\n")
        def broken(*a, **k):
            raise dml.Fail("the compiler stopped")
        dml.compile_game = broken
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                dml.prepare(root, ["--dmbmx=" + img])
            failed = False
        except dml.Fail:
            failed = True
        check("setup step: a build cut short leaves no prepared marker", failed and not os.path.exists(marker))
        dml.compile_game = lambda *a, **k: None
        with contextlib.redirect_stdout(io.StringIO()):
            rc = dml.prepare(root, ["--dmbmx=" + img])
        check("setup step: a finished build leaves the prepared marker", rc == 0 and os.path.isfile(marker))
        # a .chd that fails while it is written out goes back to its row too, and leaves no marker
        def damaged(*a, **k):
            raise dml.Fail("disc.chd is damaged or not complete (hunk 12)")
        dml.write_out_chd = damaged
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = dml.prepare(root, ["--dmbmx=" + img])
        last = out.getvalue().splitlines()[-1:]
        check("setup step: a disc image that fails while written out is a wrong-input line",
              rc == 2 and last and last[0].startswith("wrong-input bmx disc.chd is damaged")
              and last[0].endswith("(the USA release, SLUS-01026).") and not os.path.exists(marker), repr((rc, last)))
        # Play with the game gone takes the marker away, so RecompLauncher sets the game up again
        open(marker, "w").write("v\n")
        Pg = dml.Paths(root, "dmbmx")
        try:
            dml.play(Pg, dml.Config(Pg.cfg), img, lambda s: None)
            said = "started"
        except dml.Fail as e:
            said = str(e)
        check("setup step: Play without a built game removes the prepared marker",
              "not built" in said and not os.path.exists(marker), said)
        # run with the game and its disc both gone: exit 4, and the marker still goes (the real disc check, so the
        # session fails and only run's own clear can take the marker away)
        open(marker, "w").write("v\n")
        dml.identify_disc = saved["identify_disc"]
        with contextlib.redirect_stdout(io.StringIO()):
            rc = dml.cli(["--root", root, "--game", "dmbmx", "--disc", os.path.join(root, "gone.cue"), "run"])
        check("setup step: run with the game and its disc gone exits 4 and removes the marker",
              rc == dml.RUN_NOT_STARTED and not os.path.exists(marker), repr(rc))
        # the same game twice is refused before anything changes
        open(marker, "w").write("v\n")
        try:
            dml.prepare(root, ["--dmbmx=" + img, "--dmbmx=" + img])
            said = "accepted"
        except dml.Fail as e:
            said = str(e)
        check("setup step: the same game given twice is refused, the marker untouched",
              "twice" in said and os.path.isfile(marker), said)
        # the disc check knows the games without the downloaded project's list (it may be cut short)
        real_all = dml.all_games
        dml.all_games = lambda P: [g for g in dml.BUILTIN_GAMES if g[0] == "dmbmx"]
        dml.identify_disc = lambda P, C, path: "SLUS_013.47"
        try:
            why = dml.disc_problem(P, C, "maxremix", img)
        finally:
            dml.all_games = real_all
        check("setup step: Remix's disc is fine for Remix even when the project lists only Freestyle", why is None, repr(why))
        # ... and a project like that is downloaded again before the build
        real_lp, calls = dml.load_profiles, []
        dml.load_profiles = lambda P: {"dmbmx": {"id": "dmbmx", "name": "Dave Mirra Freestyle BMX", "exe": "SLUS_010.26"}}
        dml.install_project = lambda *a, **k: calls.append(k) or (_ for _ in ()).throw(dml.Fail("stop here"))
        rmarker = os.path.join(root, "game", "maxremix", dml.PREPARED)
        os.makedirs(os.path.dirname(rmarker), exist_ok=True); open(rmarker, "w").write("old\n")
        out = io.StringIO()
        try:
            with contextlib.redirect_stdout(out):
                rc = dml.prepare(root, ["--maxremix=" + img])   # no consent: exit 3, saying why
            open(rmarker, "w").write("old\n")                 # again: the download run itself must take it away
            with contextlib.redirect_stdout(io.StringIO()):
                dml.prepare(root, ["--maxremix=" + img, "--accept-downloads"])
        except dml.Fail:
            pass
        finally:
            dml.load_profiles = real_lp
        check("setup step: a project without the chosen game, no consent: exit 3, 'downloaded again', by its name",
              rc == 3 and "downloaded again (it has no Dave Mirra Freestyle BMX: Maximum Remix)" in out.getvalue(),
              repr((rc, out.getvalue()[-120:])))
        check("setup step: a project without the chosen game is downloaded again (force)",
              calls[:1] and calls[0].get("force") is True, repr(calls))
        check("setup step: the marker is gone before the download (a failed one leaves no 'set up')",
              not os.path.exists(rmarker))
        # ... also when the build tools have to be downloaded first
        real_tc, calls[:] = dml.toolchain_ok, []
        dml.load_profiles = lambda P: {"dmbmx": {"id": "dmbmx", "name": "Dave Mirra Freestyle BMX", "exe": "SLUS_010.26"}}
        dml.toolchain_ok = lambda P: False
        try:
            with contextlib.redirect_stdout(io.StringIO()):
                dml.prepare(root, ["--maxremix=" + img, "--accept-downloads"])
        except dml.Fail:
            pass
        finally:
            dml.load_profiles, dml.toolchain_ok = real_lp, real_tc
        check("setup step: ... also when the build tools are downloaded first",
              calls[:1] and calls[0].get("force") is True, repr(calls))
        # run with no --game: the remembered game's marker goes when its build is gone
        cfg = json.load(open(P.cfg)); cfg["game"] = "dmbmx"; json.dump(cfg, open(P.cfg, "w"))
        open(marker, "w").write("v\n")
        with contextlib.redirect_stdout(io.StringIO()):
            rc = dml.cli(["--root", root, "--disc", os.path.join(root, "gone.cue"), "run"])
        check("setup step: run with no --game removes the remembered game's marker when its build is gone",
              rc == dml.RUN_NOT_STARTED and not os.path.exists(marker), repr(rc))
    finally:
        for k, v in saved.items():
            setattr(dml, k, v)

tk.Tk.mainloop = driver
dml.gui(T)
config_version()
run_log()
lone_script()
new_paths()
helpers()
close_with_starter()
one_folder()
watch_or_job()
sdl_and_settings()
products()
release_runner()
setup_step()
print("%d of %d checks passed" % (sum(res), len(res)))
sys.exit(0 if all(res) else 1)
