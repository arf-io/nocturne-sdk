"""Compare the 36 old text transitions with examples/text-transitions, cell by
cell, at frames across each transition, for show and hide, plus extra seeds,
a wrapped multi-line text, reduced motion, and the `text` atlas entry.

The old side runs nocturne-tui-sdk's native library with a solid 0x101319
environment and no stars; the new side runs the example with the same text
parameters. Cells are normalized first (a space, or an upper half block whose
foreground equals its background, is an empty cell of that background).
Scoring excludes the old status row (row 0) and the prompt rows (the last
three), which the old engine draws over the text layer.

  ink_equal   cells equal / cells non-empty on either side (headline)
  region_equal  cells equal / all scored cells

The atlas entry renders the recipe as captured (160 x 52, seed 2030, plasma
and stars) and, as the backdrop for the example, the same scene without its
text commands. That isolates the text layer: the background is drawn by the
old engine on both sides.

Writes build-parity/text-parity.json, docs/gallery/parity/text-transitions.png
and docs/gallery/parity/text-transitions.gif.

usage: text_parity.py [NAME ...]
"""
import json, os, subprocess, sys
from pathlib import Path
from PIL import Image, ImageDraw
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OUT, GALLERY, REPO, OLD_SDK
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
EXAMPLE = Path(os.environ.get('TEXT_TRANSITIONS', REPO / 'build-text' / 'text_transitions'))
WORK = OUT / 'text'; WORK.mkdir(parents=True, exist_ok=True)

NAMES = ['direct-ink', 'ink-dissolve', 'glyph-rain', 'cipher-resolve', 'station-board', 'ribbon-left',
         'ribbon-right', 'travelling-line', 'satellite-type', 'star-map-type', 'prism-stitch',
         'gravity-loom', 'scanline-type', 'elastic-type', 'keystep', 'curtain-type', 'glyph-fall',
         'ash-type', 'instant-ink', 'velvet-dissolve', 'skyfall-type', 'static-resolve',
         'departure-board', 'weft-left', 'weft-right', 'rising-ink', 'falling-ink', 'ticker-type',
         'iris-type', 'constellation-type', 'prism-weave', 'ink-tide', 'comet-stitch', 'orbital-type',
         'folded-type', 'zipper-type']
W, H, BG = 120, 40, 0x101319
TEXT, X, Y, WIDTH, SEED = 'Nocturne Ink 2030', 30, 18, 60, 2030
# Start, inside the stagger, early, middle, late, near the longest end, settled.
TIMES = [0, 120, 350, 700, 1100, 1600, 2300, 4000]
WRAP_TEXT = 'Two lines\nof ink that wrap here'   # width 12: a newline and a column wrap

def norm(c):
    g, f, b = c[:3]
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)

def old_frames(params, times, size=(W, H), reduced=False, commands=None):
    out = []
    with NativeScene(seed=SEED, library=LIB) as s:
        s.command({'op': 'resize', 'width': size[0], 'height': size[1]})
        if commands is None:
            s.command({'op': 'environment', 'style': 'solid', 'background': BG, 'stars': 0})
            if reduced: s.command({'op': 'accessibility', 'reducedMotion': True})
            s.command(dict({'op': 'text', 'id': 1}, **params))
        else:
            for c in commands: s.command(c)
            if times[-1]: s.command({'op': 'pause', 'paused': False})
        for t in times:
            s.advance_to(t * 1000); f = s.render()
            out.append({(i % f.width, i // f.width): norm(c) for i, c in enumerate(f.words())})
    return out

def new_frame(args, t, tag):
    tsv = WORK / f'{tag}.tsv'
    subprocess.run([EXAMPLE] + args + ['--time-ms', str(t), '--dump', tsv], check=True)
    return {(x, y): norm((g, f, b)) for x, y, g, f, b in (map(int, l.split()) for l in open(tsv))}

def score(old, new, rows):
    empty = (32, BG, BG)
    cells = [(x, y) for (x, y) in old if y in rows]
    ink = [p for p in cells if old[p] != empty or new[p] != empty]
    diff = [p for p in cells if old[p] != new[p]]
    return {'ink_cells': len(ink), 'ink_equal': round(1 - len(diff) / len(ink), 6) if ink else 1.0,
            'region_equal': round(1 - len(diff) / len(cells), 6), 'mismatches': len(diff),
            'first_mismatches': [[x, y, list(old[(x, y)]), list(new[(x, y)])] for x, y in sorted(diff, key=lambda p: (p[1], p[0]))[:4]]}

def example_args(name, phase, seed=SEED, text=TEXT, width=WIDTH):
    return [name, '--size', f'{W}x{H}', '--text', text, '--seed', str(seed), '--phase', phase,
            '--set', f'x={X}', '--set', f'y={Y}', '--set', f'width={width}']

def case(name, phase, seed=SEED, text=TEXT, width=WIDTH, times=TIMES, reduced=False, extra={}):
    params = dict({'text': text, 'effect': 'text/' + name, 'x': X, 'y': Y, 'width': width, 'phase': phase,
                   'seed': seed}, **extra)
    olds = old_frames(params, times, reduced=reduced)
    rows = set(range(1, H - 3))
    args = example_args(name, phase, seed, text, width) + (['--reduced'] if reduced else [])
    for k, v in extra.items(): args += ['--set', f'{k}={str(v).lower() if isinstance(v, bool) else v}']
    frames = []
    for t, old in zip(times, olds):
        tag = f'{name}-{phase}-{seed}-{t}-{abs(hash((text, width, reduced, tuple(extra.items()))))}'
        new = new_frame(args, t, tag)
        frames.append(dict({'time_ms': t}, **score(old, new, rows), _old=old, _new=new))
    return frames

def strip(frames): return [{k: v for k, v in f.items() if not k.startswith('_')} for f in frames]

def summary(frames):
    ink = sum(f['ink_cells'] for f in frames); bad = sum(f['mismatches'] for f in frames)
    return {'frame_count': len(frames), 'ink_cells': ink, 'mismatches': bad,
            'ink_equal': round(1 - bad / ink, 6) if ink else 1.0,
            'frames_exact': sum(f['mismatches'] == 0 for f in frames)}

def atlas():
    recipe = next(r for r in json.load(open(OLD_SDK / 'native/recipes.json')) if r['id'] == 'text')
    captures = json.load(open(OLD_SDK / 'docs/current/images/CAPTURES.json'))['captures']
    rows, results = None, []
    states = [(c['state'], c['request']['timeUs'] // 1000, c['width'], c['height'])
              for c in captures if c['component'] == 'text']
    w, h = states[0][2], states[0][3]
    # The two atlas states, then more of the same recipe's timeline.
    states += [(f'recipe-{t}ms', t, w, h) for t in (200, 500, 800, 1600, 2200, 3000, 5000)]
    for state, t, w, h in states:
        cap = {'state': state}
        background = [c for c in recipe['commands'] if c['op'] != 'text']
        full = old_frames(None, [t], (w, h), commands=recipe['commands'])[0]
        base = old_frames(None, [t], (w, h), commands=background)[0]
        backdrop = WORK / f'atlas-backdrop-{cap["state"]}.tsv'
        with open(backdrop, 'w') as out:
            for (x, y), (g, f, b) in sorted(base.items(), key=lambda p: (p[0][1], p[0][0])):
                out.write(f'{x} {y} {g} {f} {b}\n')
        args = None
        for c in [c for c in recipe['commands'] if c['op'] == 'text']:
            spec = ';'.join([c['effect']] + [f'{k}={v}' for k, v in c.items() if k not in ('op', 'id', 'effect')] +
                            [f'seed={SEED}'])
            args = (args or []) + ['--run', spec]
        tsv = WORK / f'atlas-new-{cap["state"]}.tsv'
        subprocess.run([EXAMPLE] + args + ['--size', f'{w}x{h}', '--backdrop', backdrop, '--time-ms', str(t),
                        '--dump', tsv], check=True)
        new = {(x, y): norm((g, f, b)) for x, y, g, f, b in (map(int, l.split()) for l in open(tsv))}
        rows = set(range(1, h - 3))
        text_cells = [p for p in full if p[1] in rows and full[p] != base[p]]
        diff = [p for p in full if p[1] in rows and full[p] != new[p]]
        results.append({'state': state, 'atlas_capture': not state.startswith('recipe-'), 'time_ms': t, 'size': [w, h], 'text_layer_cells': len(text_cells),
                        'mismatches': len(diff),
                        'region_equal': round(1 - len(diff) / sum(1 for p in full if p[1] in rows), 6),
                        'text_layer_equal': round(1 - sum(1 for p in text_cells if full[p] != new[p]) / len(text_cells), 6) if text_cells else 1.0,
                        'first_mismatches': [[x, y, list(full[(x, y)]), list(new[(x, y)])] for x, y in sorted(diff)[:4]],
                        '_old': full, '_new': new, '_size': (w, h)})
    return results

def crop(cells, x0, y0, w, h):
    return {(x - x0, y - y0): c for (x, y), c in cells.items() if x0 <= x < x0 + w and y0 <= y < y0 + h}

def tile(old, new, label, x0=12, y0=2, w=106, h=34, cw=6, ch=12):
    a = compare.draw(crop(old, x0, y0, w, h), w, h, f'old  {label}', cw, ch)
    b = compare.draw(crop(new, x0, y0, w, h), w, h, f'SDK  {label}', cw, ch)
    img = Image.new('RGB', (a.width * 2 + 6, a.height), '#1b2433'); img.paste(a, (0, 0)); img.paste(b, (a.width + 6, 0))
    return img

def sheet(tiles, cols, path):
    tw, th = tiles[0].size
    img = Image.new('RGB', (cols * tw + (cols + 1) * 10, ((len(tiles) + cols - 1) // cols) * (th + 10) + 10), '#0b0f16')
    for i, t in enumerate(tiles):
        img.paste(t, (10 + (i % cols) * (tw + 10), 10 + (i // cols) * (th + 10)))
    img.save(path, optimize=True); print(path, img.size)

def main():
    names = sys.argv[1:] or NAMES
    report = {'viewport': [W, H], 'text': TEXT, 'times_ms': TIMES, 'transitions': [], 'extra': [], 'atlas': []}
    tiles, anim = [], {}
    for name in names:
        row = {'name': 'text/' + name}
        for phase in ['show', 'hide']:
            frames = case(name, phase)
            row[phase] = dict(summary(frames), frames=strip(frames))
            if phase == 'show':
                mid = frames[3]
                tiles.append(tile(mid['_old'], mid['_new'], f'text/{name} show {mid["time_ms"]} ms'))
                if name in ('glyph-rain', 'station-board', 'prism-weave', 'comet-stitch'):
                    anim[name] = frames
        print(json.dumps({'name': row['name'], 'show': {k: v for k, v in row['show'].items() if k != 'frames'},
                          'hide': {k: v for k, v in row['hide'].items() if k != 'frames'}}))
        report['transitions'].append(row)
    if not sys.argv[1:]:
        extra_names = ['glyph-rain', 'cipher-resolve', 'station-board', 'iris-type', 'comet-stitch', 'ash-type',
                       'star-map-type', 'curtain-type']
        for name in extra_names:
            for phase in ['show', 'hide']:
                for label, kwargs in [('seed 7', {'seed': 7}), ('wrapped text', {'text': WRAP_TEXT, 'width': 12})]:
                    frames = case(name, phase, **kwargs)
                    entry = dict({'name': 'text/' + name, 'phase': phase, 'case': label}, **summary(frames), frames=strip(frames))
                    report['extra'].append(entry); print(json.dumps({k: v for k, v in entry.items() if k != 'frames'}))
        # Every non-default parameter the example accepts, against the old engine.
        easings = ['linear', 'ease-in', 'ease-out', 'smooth', 'smoother', 'sine', 'step', 'cubic', 'back', 'bounce']
        sweep = [(n, f'easing {e}', {'extra': {'easing': e}}) for n in ('glyph-rain', 'comet-stitch') for e in easings]
        sweep += [
            ('ribbon-left', 'reverseOrder', {'extra': {'reverseOrder': True}}),
            ('ribbon-right', 'reverseOrder', {'extra': {'reverseOrder': True}}),
            ('prism-weave', 'reverseOrder', {'extra': {'reverseOrder': True}}),
            ('ink-dissolve', 'randomOrder', {'extra': {'randomOrder': True}}),
            ('weft-left', 'randomOrder', {'extra': {'randomOrder': True}}),
            ('keystep', 'batchSize 3', {'extra': {'batchSize': 3}}),
            ('cipher-resolve', 'delayMs 250', {'extra': {'delayMs': 250}}),
            ('departure-board', 'delayMs 250', {'extra': {'delayMs': 250}}),
            ('station-board', 'alphabet with lowercase target', {'extra': {'alphabet': ' abcdefghijklmnopqrstuvwxyz'}}),
            ('departure-board', 'alphabet with lowercase target', {'extra': {'alphabet': ' abcdefghijklmnopqrstuvwxyz'}}),
            ('static-resolve', 'alphabet of symbols', {'extra': {'alphabet': '.:+*#'}}),
            ('orbital-type', 'material 1', {'extra': {'material': 1}}),
            ('ink-dissolve', 'material 0', {'extra': {'material': 0}}),
            ('glyph-rain', 'profile-0 trails', {'extra': {'trailLength': 2}}),
            ('satellite-type', 'profile-0 trails', {'extra': {'trailLength': 2}}),
            ('comet-stitch', 'trailLength 8', {'extra': {'trailLength': 8}}),
            ('gravity-loom', 'tuned motion', {'extra': {'distance': 7, 'scatter': 11, 'wind': -3, 'cycles': 2,
                                                         'overshoot': 1.5, 'variation': 1.2}}),
            ('elastic-type', 'tuned motion', {'extra': {'distance': 7, 'overshoot': 2.5, 'durationMs': 900,
                                                         'staggerMs': 60, 'jitterMs': 80}}),
            ('cipher-resolve', 'scrambleHz 60', {'extra': {'scrambleHz': 60}}),
            ('prism-stitch', 'hueSpread -45', {'extra': {'hueSpread': -45}})]
        for name, label, kwargs in sweep:
            for phase in ['show', 'hide']:
                frames = case(name, phase, **kwargs)
                entry = dict({'name': 'text/' + name, 'phase': phase, 'case': label}, **summary(frames), frames=strip(frames))
                report['extra'].append(entry); print(json.dumps({k: v for k, v in entry.items() if k != 'frames'}))
        # Exact .5 coordinates (half-up rounding) and a hue step whose bytes differ
        # between encoded and linear-light quantization.
        long = 'Nocturne ink drifts across the quiet terminal night 2030 ABCDEFGHIJ'
        for name, label, kwargs in [
                ('curtain-type', 'half-cell ties', {'times': [600, 624, 648, 672], 'extra': {'jitterMs': 0, 'variation': 0}}),
                ('direct-ink', 'hue spread 7.1', {'text': long, 'times': [0], 'extra': {'hueSpread': 7.1}}),
                ('ink-dissolve', 'hue spread 7.1', {'text': long, 'times': [300, 700, 1200, 3000], 'extra': {'hueSpread': 7.1}})]:
            frames = case(name, 'show', **kwargs)
            entry = dict({'name': 'text/' + name, 'phase': 'show', 'case': label}, **summary(frames), frames=strip(frames))
            report['extra'].append(entry); print(json.dumps({k: v for k, v in entry.items() if k != 'frames'}))
        for name in NAMES:
            for phase in ['show', 'hide']:
                frames = case(name, phase, times=[700], reduced=True)
                entry = dict({'name': 'text/' + name, 'phase': phase, 'case': 'reduced motion'}, **summary(frames), frames=strip(frames))
                report['extra'].append(entry)
        # The source-paint phase model (the old Gallery studies' model): every
        # identity, show and hide, at every time, plus a material-free hue clock.
        for name in NAMES:
            for phase in ['show', 'hide']:
                frames = case(name, phase, extra={'phaseModel': 'source-paint'})
                entry = dict({'name': 'text/' + name, 'phase': phase, 'case': 'source-paint'}, **summary(frames), frames=strip(frames))
                report['extra'].append(entry); print(json.dumps({k: v for k, v in entry.items() if k != 'frames'}))
        for name in ('glyph-fall', 'ash-type'):
            for phase in ['show', 'hide']:
                frames = case(name, phase, extra={'phaseModel': 'source'})
                entry = dict({'name': 'text/' + name, 'phase': phase, 'case': 'source phase'}, **summary(frames), frames=strip(frames))
                report['extra'].append(entry); print(json.dumps({k: v for k, v in entry.items() if k != 'frames'}))
        bad = [e for e in report['extra'] if e['case'] == 'reduced motion' and e['mismatches']]
        print(json.dumps({'reduced_motion_cases': 72, 'with_mismatches': len(bad)}))
        for r in atlas():
            o, n, (w, h) = r.pop('_old'), r.pop('_new'), r.pop('_size')
            report['atlas'].append(r); print(json.dumps(r))
            if r['state'] == 'advanced': tiles.append(tile(o, n, f'atlas text/{r["state"]} {r["time_ms"]} ms', 0, 6, 92, 16))
    allframes = [f for t in report['transitions'] for p in ('show', 'hide') for f in t[p]['frames']]
    report['total'] = {'frames': len(allframes), 'frames_exact': sum(f['mismatches'] == 0 for f in allframes),
                       'ink_cells': sum(f['ink_cells'] for f in allframes),
                       'mismatches': sum(f['mismatches'] for f in allframes)}
    print(json.dumps(report['total']))
    json.dump(report, open(OUT / 'text-parity.json', 'w'), indent=1)
    GALLERY.mkdir(parents=True, exist_ok=True)
    if not sys.argv[1:]:
        sheet(tiles, 2, GALLERY / 'text-transitions.png')
        frames = []
        for i in range(len(TIMES)):
            row = [tile(anim[n][i]['_old'], anim[n][i]['_new'], f'text/{n} {TIMES[i]} ms', cw=5, ch=10) for n in anim]
            tw, th = row[0].size; img = Image.new('RGB', (tw, th * len(row)), '#0b0f16')
            for k, t in enumerate(row): img.paste(t, (0, k * th))
            frames.append(img)
        frames[0].save(GALLERY / 'text-transitions.gif', save_all=True, append_images=frames[1:], duration=500, loop=0)
        print(GALLERY / 'text-transitions.gif')

if __name__ == '__main__':
    main()
