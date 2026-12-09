#!/usr/bin/env python3
"""Translate a game's code to C from its extracted disc, using a game profile.

usage: python tools/regen.py [--game ID] <extracted disc dir> [out dir]

The profile (games/<id>.json) names the executable, the overlays and data files
that go with it, the overlay load address and the entry-point lists. Without
--game, the game is the one whose executable is on the disc. Iterates so that
main-EXE functions only reachable from overlays become entries too. Also writes
<out>/game.h, which the runtime includes to learn which game it was built for.
"""
import filecmp, glob, json, os, shutil, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def load_profiles():
    out = {}
    for p in sorted(glob.glob(os.path.join(ROOT, 'games', '*.json'))):
        with open(p, encoding='utf-8') as f:
            g = json.load(f)
        out[g['id']] = g
    return out


def identify(disc_dir, profiles):
    for g in profiles.values():
        if os.path.isfile(os.path.join(disc_dir, g['exe'])):
            return g
    return None


def lines(path):
    try:
        with open(path, encoding='utf-8', errors='replace') as f:
            return [l.rstrip('\r\n') for l in f]
    except OSError:
        return []


def sync(new, out):
    """Make the files of `out` those of `new`, without touching the ones that are the same, and drop `new`."""
    os.makedirs(out, exist_ok=True)
    names = os.listdir(new)
    for n in os.listdir(out):
        if n not in names and os.path.isfile(os.path.join(out, n)):
            os.remove(os.path.join(out, n))
    changed = 0
    for n in names:
        src, dst = os.path.join(new, n), os.path.join(out, n)
        if not (os.path.isfile(dst) and filecmp.cmp(src, dst, shallow=False)):
            os.replace(src, dst)
            os.utime(dst)   # newer than any object already built from the old text
            changed += 1
    shutil.rmtree(new, ignore_errors=True)
    return changed, len(names)


def main(argv):
    game_id = None
    args = []
    it = iter(argv)
    for a in it:
        if a == '--game':
            game_id = next(it, None)
        else:
            args.append(a)
    if not args:
        print(__doc__)
        return 2
    disc = os.path.abspath(args[0])
    gen = os.path.abspath(args[1]) if len(args) > 1 else os.path.join(ROOT, 'gen')
    profiles = load_profiles()
    g = profiles.get(game_id) if game_id else identify(disc, profiles)
    if not g:
        print('no game profile matches %s (games: %s)' % (game_id or disc, ', '.join(profiles) or 'none'))
        return 1
    d = lambda n: os.path.join(disc, n)
    exe = d(g['exe'])
    if not os.path.isfile(exe):
        print('not found: %s' % exe)
        return 1
    ex = lambda m: os.path.join(ROOT, g['extras'], 'extra_%s.txt' % m)
    py = [sys.executable, '-I', os.path.join(ROOT, 'tools', 'recomp.py')]
    base = g['overlay_base']
    ovl = g['overlays']
    final, gen = gen, gen + '.new'   # translated here first: only files that changed go to <out>, so only they are compiled again
    shutil.rmtree(gen, ignore_errors=True)
    os.makedirs(gen)
    xref = os.path.join(gen, 'xref_main.txt')
    open(xref, 'w').close()
    scan = []
    for o in ovl.values():
        scan += ['--scan', d(o['file']), '--scan', d(o['data'])]
    main_opts = []   # options for the main executable only
    for a in g.get('fullcost', []):
        main_opts += ['--fullcost', a]
    if g.get('patches'):   # single instructions of the main executable replaced (widescreen sky: ws_sky_* in host_common.c)
        main_opts += ['--patches', os.path.join(ROOT, 'games', g['id'] + '.json')]

    def run(cmd):
        subprocess.run(cmd, check=True, cwd=ROOT)

    prev = -1
    for _ in range(8):
        run(py + [exe, 'main', gen] + scan + ['--extra', ex('main'), '--extra', xref] + main_opts)
        for name, o in ovl.items():
            run(py + [d(o['file']), name, gen, '--raw', base, '--scan', exe, '--scan', d(o['data']),
                      '--roots', os.path.join(gen, 'main_unresolved.txt'), '--extra', ex(name),
                      '--extern', os.path.join(gen, 'main_entries.txt')])
        keep = set()
        for src in [os.path.join(gen, '%s_unresolved.txt' % n) for n in ovl] + [xref]:
            for l in lines(src):
                f = l.split()
                if f and f[0] < base:   # entries below the overlay area, as a string compare like the old awk
                    keep.add(l)
        with open(xref, 'w') as f:
            f.write(''.join(l + '\n' for l in sorted(keep)))
        n = len(lines(os.path.join(gen, 'main_entries.txt')))
        if n == prev:
            break
        prev = n
    else:
        print('code translation did not settle after 8 passes')
        return 1
    run(py + [d(g['movie']), 'movie', gen, '--extra', ex('movie')])
    with open(os.path.join(gen, 'game.h'), 'w') as f:
        f.write('/* written by tools/regen.py */\n#define GAME_ID "%s"\n#define GAME_NAME "%s"\n'
                '#define GAME_SERIAL "%s"\n#define GAME_EXE "%s"\n'
                '#define GAME_FILE "%s"   /* the name as it can appear in a Windows file name */\n'
                % (g['id'], g['name'], g['serial'], g['exe'], g['name'].replace(':', ' -')))
        if g.get('view_cone'):   # where the game keeps its view cone: widescreen widens it (ws_view_cone in host_common.c)
            f.write('#define GAME_VIEW_CONE 0x%su\n' % g['view_cone'])
        if g.get('hud_slot'):    # the drawing-list slot from which everything is flat: widescreen keeps its shape (mem.c, gpu.c)
            f.write('#define GAME_HUD_SLOT %d\n' % int(g['hud_slot']))
        if g.get('sky_slot'):    # the drawing-list slot of the sky backdrop: widescreen squeezes it like the 3D picture
            f.write('#define GAME_SKY_SLOT %d\n' % int(g['sky_slot']))
        if g.get('near_clip'):   # widescreen cuts polygons at the camera's near plane (near_clip.h); only for a game checked with it
            f.write('#define GAME_NEAR_CLIP 1\n')
        if g.get('vertex_y'):    # [add, shift]: the game writes a corner's y as (y + add) >> shift before the GPU gets it (near clipping)
            f.write('#define GAME_VERTEX_Y_ADD %d\n#define GAME_VERTEX_Y_SHIFT %d\n' % (int(g['vertex_y'][0]), int(g['vertex_y'][1])))
    changed, total = sync(gen, final)
    print('translated %s (%s): %d of %d files changed' % (g['name'], g['serial'], changed, total))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
