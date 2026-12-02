#!/usr/bin/env python3
"""Golden-image regression check: run fixed input scripts, save chosen frames, and compare them with frames
recorded earlier from a known-good build.

usage: python tools/golden.py record|check [options] <absolute path to image.cue>

  record          run every scenario and keep its frames as the goldens (replaces earlier goldens)
  check           run every scenario and compare its frames with the goldens; exit code 1 if any differ
Options:
  --exe FILE      the game to run (default: build/dmrecomp.exe, or build/dmrecomp elsewhere)
  --game ID       the game it is (dmbmx or maxremix): needed with --exe. Default: the one gen/game.h names.
  --renderer R    gl, vulkan or auto (default auto). Goldens are kept per renderer. A renderer that cannot start
                  falls back to another, and the run does not show it: check the game's log when recording.
  --window        compare the picture put in the window (--shot-window) instead of the internal picture.
                  Needed to tell renderers apart: the internal picture comes from the CPU renderer either way.
  --only NAME     run only the scenarios whose name contains NAME
  --tolerance P   percent of pixels that may differ (default 0.0). A pixel differs when any channel is off by
                  more than 8 (--channel).
  --channel N     the per-channel difference allowed before a pixel counts as different (default 8)
  --time-tolerance P   percent a scenario's frame time may grow over the golden's before check fails (default 25)
  --no-timing     do not compare frame times

Frame times: every run passes --stats, which prints the work the game thread did in each block of 60 frames: processor
cycles on Windows (Mcyc), CPU time elsewhere (ms). Time it waits for the processor is not counted, so other programs add
little to it. The work per frame of
those blocks is kept with the goldens (recorded.json: median and 99th percentile), and check fails when either has grown
by more than --time-tolerance; a scenario over the limit is run up to 2 more times and its fastest times count, since
one run can be slowed by whatever else the machine is doing (40% between two runs was seen). The game runs in fast-forward, so these are the cost of a frame, not the 60 fps
pacing; they vary between machines, so record and check on the same one, with little else running.

Goldens go to testrun/golden/<game>/<renderer>[-window]/<scenario>/, differences to testrun/golden-diff/ (a copy
of the new frame and a picture with the differing pixels in red). Both are under testrun/, which git ignores:
the frames are pictures of the game and are not committed.

Runs are repeatable: each starts in an empty folder (default settings, a blank memory card), fast-forward on,
sound off, internal scale fixed at 1x and its automatic stepping off. Pads, mouse buttons and keys are not read
(DMRECOMP_GFX_TEST=nopad): each run's window comes to the front, and typing into it would change the ride.
"""
import functools, json, math, os, shutil, struct, subprocess, sys, tempfile, zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RUN = os.path.join(ROOT, 'testrun')

# Proquest from a blank card: the menu, the rider and bike, the level select, then into Greenville.
ROUTE = '760:se,790:x,1100:x,1350:x,1600:x,1900:x,2300:x,2600:x,2900:x,3200:x,3500:x'
# the challenges screen at the start of the level, then pedalling (up) with a few turns and a jump
RIDE = ','.join(['%d:x' % f for f in (5000, 5300, 5600)] +
                ['%d:%s' % (6000 + 20 * i, k) for i, k in enumerate((['u'] * 8 + ['l', 'u', 'r', 'u', 'x']) * 8)])
# name -> input script, frames to keep, frame the game is closed on (through the menu: Exit game), extra settings
SCENARIOS = {
    'boot':       dict(script='', shots=[300, 600, 900], end=1000, set=[]),
    'menus':      dict(script=ROUTE, shots=[1200, 1800, 2400, 3000, 3600], end=3700, set=[]),
    'ride':       dict(script=ROUTE + ',' + RIDE, shots=[4800, 6000, 7200, 8100], end=8200, set=[]),
    'ride-16x9':  dict(script=ROUTE + ',' + RIDE, shots=[6000, 8100], end=8200, set=['widescreen=16:9']),
    'ride-32x9':  dict(script=ROUTE + ',' + RIDE, shots=[6000, 8100], end=8200, set=['widescreen=32:9'], window='2560x720'),
}
EXIT_KEYS = 'ux'   # the overlay menu's Exit game entry: the last, one up from Resume (see host_menu.h, --menu-at)


def game_id():
    try:
        for l in open(os.path.join(ROOT, 'gen', 'game.h')):
            if l.startswith('#define GAME_ID'): return l.split('"')[1]
    except OSError: pass
    return 'dmbmx'


def read_png(path):
    """8-bit RGB or RGBA PNG -> (width, height, rows of RGB bytes). Enough for the game's own screenshots."""
    data = open(path, 'rb').read()
    if data[:8] != b'\x89PNG\r\n\x1a\n': raise ValueError('%s: not a PNG' % path)
    pos, idat, w = 8, b'', None
    while pos < len(data):
        n, kind = struct.unpack('>I4s', data[pos:pos + 8]); body = data[pos + 8:pos + 8 + n]; pos += 12 + n
        if kind == b'IHDR':
            w, h, depth, ctype = struct.unpack('>IIBB', body[:10])
            if depth != 8 or ctype not in (2, 6): raise ValueError('%s: only 8-bit RGB/RGBA PNGs are read' % path)
            bpp = 3 if ctype == 2 else 4
        elif kind == b'IDAT': idat += body
        elif kind == b'IEND': break
    raw, stride, rows, prev = zlib.decompress(idat), w * bpp, [], bytearray(w * bpp)
    for y in range(h):
        ft, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0; b = prev[i]; c = prev[i - bpp] if i >= bpp else 0
            if ft == 1: line[i] = (line[i] + a) & 255
            elif ft == 2: line[i] = (line[i] + b) & 255
            elif ft == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif ft == 4:
                p = a + b - c; pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        rows.append(bytes(line) if bpp == 3 else bytes(v for i, v in enumerate(line) if i % 4 != 3))
    return w, h, rows


def write_png(path, w, h, rows):
    raw = b''.join(b'\0' + r for r in rows)
    chunk = lambda k, d: struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d) & 0xffffffff)
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))


def compare(gold, new, channel):
    """-> (pixels that differ, pixels in all, rows of a difference picture or None when the sizes differ)"""
    gw, gh, grows = read_png(gold); nw, nh, nrows = read_png(new)
    if (gw, gh) != (nw, nh): return gw * gh, gw * gh, None
    bad, out = 0, []
    for g, n in zip(grows, nrows):
        o = bytearray(len(g))
        for x in range(0, len(g), 3):
            if max(abs(g[x] - n[x]), abs(g[x + 1] - n[x + 1]), abs(g[x + 2] - n[x + 2])) > channel:
                bad += 1; o[x] = 255
            else:   # dimmed grey of the golden, so the red stands out
                o[x] = o[x + 1] = o[x + 2] = (g[x] + g[x + 1] + g[x + 2]) // 9
        out.append(bytes(o))
    return bad, gw * gh, out


def frame_times(stderr_path):
    """The game's --stats lines -> {'p50', 'p99', 'blocks', 'unit'}: the work per frame over blocks of 60 frames, or None.
    unit: 'Mcyc' (millions of cycles, Windows), 'ms' (CPU time elsewhere) or 'ms wall' (an older build without cpu=).
    The first block is left out: it holds the start-up (loading the disc, making the window)."""
    per, unit = [], None
    try:
        for l in open(stderr_path, errors='replace'):
            if l.startswith('[time] guest='):
                try:
                    if 'cpu=' in l:
                        v = l.split('cpu=')[1].split()[0]
                        u = 'Mcyc' if v.endswith('Mcyc') else 'ms'
                        per.append(float(v[:-len(u)]) / 60.0)
                    else:
                        u = 'ms wall'
                        per.append((float(l.split('guest=')[1].split('ms')[0]) + float(l.split('host=')[1].split('ms')[0])) / 60.0)
                    unit = u
                except (IndexError, ValueError):
                    continue
    except OSError:
        return None
    per = sorted(per[1:])
    if len(per) < 3: return None
    pick = lambda q: per[min(len(per) - 1, int(math.ceil(q * len(per))) - 1)]
    return dict(p50=round(pick(0.5), 3), p99=round(pick(0.99), 3), blocks=len(per), unit=unit)


def work_text(t):
    return 'per frame %.3f %s (99%%: %.3f)' % (t['p50'], t['unit'], t['p99'])


def png_whole(path):
    """True when the file is a PNG that runs to its end chunk (IEND), not one cut short."""
    try:
        with open(path, 'rb') as f:
            head = f.read(8)
            f.seek(0, 2)
            if f.tell() < 20: return False
            f.seek(-12, 2)
            tail = f.read(12)
        return head == b'\x89PNG\r\n\x1a\n' and tail[4:8] == b'IEND'
    except OSError:
        return False


def run(exe, cue, name, sc, renderer, window, keep):
    """Run one scenario in an empty folder; copy the frames asked for into keep. -> (exit code, missing frames, times)"""
    work = tempfile.mkdtemp(prefix='golden-')
    try:
        step = functools.reduce(math.gcd, sc['shots'])   # a shot every gcd of the frames asked for hits each of them
        args = [exe, '--turbo', '--stats', '--set', 'volume=0', '--set', 'scale_auto=0', '--set', 'scale=1',
                '--set', 'renderer=' + renderer, '--shot-every', str(step), '--menu-at', '%d:%s' % (sc['end'], EXIT_KEYS)]
        if window: args += ['--shot-window', '--set', 'window_size=' + sc.get('window', '1280x960')]
        for s in sc['set']: args += ['--set', s]
        if sc['script']: args += ['--script', sc['script']]
        args.append(cue)
        env = dict(os.environ, DMRECOMP_GFX_TEST='nopad')
        with open(os.path.join(work, 'stderr.txt'), 'wb') as err:
            try:
                code = subprocess.run(args, cwd=work, env=env, stdout=subprocess.DEVNULL, stderr=err, timeout=600).returncode
            except subprocess.TimeoutExpired:
                code = 'timeout'
        os.makedirs(keep, exist_ok=True)
        missing = []
        for s in sc['shots']:
            f = os.path.join(work, 'shot_%05d.png' % s)
            if os.path.exists(f): shutil.copy(f, keep)
            else: missing.append(s)
        if code != 0: shutil.copy(os.path.join(work, 'stderr.txt'), os.path.join(keep, 'stderr.txt'))
        return code, missing, frame_times(os.path.join(work, 'stderr.txt'))
    finally:
        shutil.rmtree(work, ignore_errors=True)


def main(argv):
    opts = {'exe': None, 'game': None, 'renderer': 'auto', 'window': False, 'only': '', 'tolerance': 0.0, 'channel': 8,
            'time-tolerance': 25.0, 'timing': True}
    pos = []
    i = 0
    while i < len(argv):
        a = argv[i]
        if a in ('--exe', '--game', '--renderer', '--only', '--tolerance', '--channel', '--time-tolerance') and i + 1 < len(argv):
            v = argv[i + 1]; i += 2
            opts[a[2:]] = float(v) if a in ('--tolerance', '--time-tolerance') else int(v) if a == '--channel' else v
        elif a == '--window': opts['window'] = True; i += 1
        elif a == '--no-timing': opts['timing'] = False; i += 1
        else: pos.append(a); i += 1
    if len(pos) != 2 or pos[0] not in ('record', 'check'):
        print(__doc__); return 2
    mode, cue = pos
    # absolute: the game runs from an empty temporary folder, where a relative --exe would not be found
    exe = os.path.abspath(opts['exe'] or os.path.join(ROOT, 'build', 'dmrecomp.exe' if os.name == 'nt' else 'dmrecomp'))
    if not os.path.isabs(cue) or not os.path.exists(cue): print('give the absolute path of the .cue'); return 2
    if not os.path.exists(exe): print('no game at %s: build it first or give --exe' % exe); return 2
    # an --exe from elsewhere (a launcher build of another game) may not be the game gen/game.h names: its goldens
    # must not land on that game's, so it says which game it is
    if opts['exe'] and not opts['game']:
        print('with --exe, give --game too (dmbmx or maxremix): the goldens are kept per game'); return 2
    gid = opts['game'] or game_id()
    if gid not in ('dmbmx', 'maxremix'):   # it becomes a folder name, and check deletes a folder under it
        print('--game must be dmbmx or maxremix, not %r' % gid); return 2
    kind = opts['renderer'] + ('-window' if opts['window'] else '')
    gold_root = os.path.join(RUN, 'golden', gid, kind)
    diff_root = os.path.join(RUN, 'golden-diff', gid, kind)
    names = [n for n in SCENARIOS if opts['only'] in n]
    if not names:   # a typo in --only must not pass as "0 of 0 match"
        print('no scenario matches --only %r (scenarios: %s)' % (opts['only'], ', '.join(SCENARIOS))); return 2
    failed = 0
    if mode == 'check': shutil.rmtree(diff_root, ignore_errors=True)
    for name in names:
        sc = SCENARIOS[name]
        if mode == 'record':
            dest = os.path.join(gold_root, name)
            # recorded beside the goldens first: they are replaced only by a run that exited cleanly with every frame,
            # and a failed run is kept as <name>.failed to look at
            os.makedirs(gold_root, exist_ok=True)
            for p in (dest, dest + '.failed'):   # a run stopped while the goldens stood aside: they go back first
                if not os.path.exists(p) and os.path.exists(p + '.old'): os.replace(p + '.old', p)
            tmp =tempfile.mkdtemp(prefix=name + '.recording-', dir=gold_root)
            try:
                code, missing, times = run(exe, cue, name, sc, opts['renderer'], opts['window'], tmp)
                with open(os.path.join(tmp, 'recorded.json'), 'w') as f:
                    json.dump(dict(scenario=sc, exe=exe, exe_mtime=os.path.getmtime(exe), times=times), f, indent=1)
                bad = [s for s in sc['shots'] if s not in missing and not png_whole(os.path.join(tmp, 'shot_%05d.png' % s))]
                missing = missing + bad   # a frame cut short (a full disk) counts as missing
                ok = code == 0 and not missing
                put = dest if ok else dest + '.failed'
                old = put + '.old'   # the goldens step aside, and are dropped only once the new set is in place
                shutil.rmtree(old, ignore_errors=True)
                if os.path.exists(put): os.replace(put, old)
                try:
                    os.replace(tmp, put)
                except OSError:
                    if os.path.exists(old) and not os.path.exists(put): os.replace(old, put)
                    raise
                shutil.rmtree(old, ignore_errors=True)
            finally:
                shutil.rmtree(tmp, ignore_errors=True)
            failed += not ok
            print('%-10s %s  exit %s%s%s' % (name, 'recorded' if ok else 'FAILED (goldens kept; this run is in %s)' % put, code,
                                            '  missing frames %s' % missing if missing else '', '  ' + work_text(times) if times else ''))
            continue
        gold = os.path.join(gold_root, name)
        if not os.path.exists(gold) and os.path.isdir(gold + '.old'):   # a record stopped while they stood aside
            os.replace(gold + '.old', gold)
        if not os.path.isdir(gold):
            print('%-10s NO GOLDENS  run "record" first (%s)' % (name, gold)); failed += 1; continue
        new = tempfile.mkdtemp(prefix='golden-new-')
        try:
            code, missing, times = run(exe, cue, name, sc, opts['renderer'], opts['window'], new)
            lines, slow = [], []
            if opts['timing']:
                try: gt = json.load(open(os.path.join(gold, 'recorded.json'))).get('times')
                except (OSError, ValueError): gt = None
                if not times: slow.append('frame times: none printed by this run')
                elif not gt or gt.get('unit') != times.get('unit'):
                    slow.append('frame times: none kept with the goldens in %s (record again to keep them)' % times.get('unit'))
                else:
                    lim = 1 + opts['time-tolerance'] / 100.0
                    over = lambda t: t['p50'] > gt['p50'] * lim or t['p99'] > gt['p99'] * lim
                    # one slow run is often the machine doing something else: run again (up to 2 times), keep the fastest
                    for again in range(2):
                        if not over(times): break
                        t2 = tempfile.mkdtemp(prefix='golden-time-')
                        try: c2, miss2, more = run(exe, cue, name, sc, opts['renderer'], opts['window'], t2)
                        finally: shutil.rmtree(t2, ignore_errors=True)
                        # only a run that ended well and wrote every frame counts: a crash after a few fast frames is no time
                        if more and c2 == 0 and not miss2:
                            times = dict(times, p50=min(times['p50'], more['p50']), p99=min(times['p99'], more['p99']))
                    for k, label in (('p50', 'median'), ('p99', '99th percentile')):
                        if times[k] > gt[k] * lim:
                            slow.append('frame time %s: %.3f %s, was %.3f (%+.0f%%, the fastest of 3 runs)' % (label, times[k], times['unit'], gt[k], (times[k] / gt[k] - 1) * 100))
            for s in sc['shots']:
                g, n = os.path.join(gold, 'shot_%05d.png' % s), os.path.join(new, 'shot_%05d.png' % s)
                if not os.path.exists(g): lines.append('frame %d: no golden' % s); continue
                if not os.path.exists(n): lines.append('frame %d: not written by this run' % s); continue
                bad, total, picture = compare(g, n, opts['channel'])
                if picture is None or bad * 100.0 > opts['tolerance'] * total:
                    d = os.path.join(diff_root, name); os.makedirs(d, exist_ok=True)
                    shutil.copy(n, os.path.join(d, 'new_%05d.png' % s))
                    if picture is not None:
                        w, h, _ = read_png(g); write_png(os.path.join(d, 'diff_%05d.png' % s), w, h, picture)
                        lines.append('frame %d: %d of %d pixels differ (%.3f%%)' % (s, bad, total, bad * 100.0 / total))
                    else:
                        lines.append('frame %d: size differs from the golden' % s)
            if code != 0: lines.append('exit code %s' % code)
            timing_failed = any(l.startswith('frame time ') for l in slow)   # missing times are only a note
            failed += bool(lines) or timing_failed
            state = 'DIFFERS' if lines else 'SLOWER' if timing_failed else 'ok'
            print('%-10s %s%s' % (name, state, '  ' + work_text(times) if times else ''))
            for l in lines + slow: print('    ' + l)
        finally:
            shutil.rmtree(new, ignore_errors=True)
    if mode == 'check' and failed: print('pictures of the differences: %s' % diff_root)
    print('%d of %d scenarios %s' % (len(names) - failed, len(names), 'recorded' if mode == 'record' else 'match'))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
