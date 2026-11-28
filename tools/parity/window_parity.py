"""Old engine vs examples/window-catalog for the window stream.

Each item is rendered by the old native library and by the example, cell
by cell (glyph scalar, fg RGB, bg RGB), after normalizing old empty cells
(an upper half block whose fg equals its bg reads as a space; a space's
foreground is invisible). Writes build-parity/window-parity.json and
contact sheets in docs/gallery/parity/.

usage: window_parity.py [section ...]     sections: transitions posed backgrounds modal chrome atlas content atelier
Set WINDOW_CATALOG to the example binary (default build-window/window_catalog).
"""
import json, os, subprocess, sys, tempfile
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare, old_windows
from paths import OUT, GALLERY, REPO

CATALOG = Path(os.environ.get('WINDOW_CATALOG', REPO / 'build-window' / 'window_catalog'))
SCRATCH = Path(tempfile.mkdtemp(prefix='window-parity-'))

def norm(c):
    g, f, b = c
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)

def new_cells(*args):
    tsv = SCRATCH / 'new.tsv'
    subprocess.run([CATALOG, *map(str, args), '--dump', tsv], check=True)
    return compare.load_new(tsv)[2]

def score(width, old, new, region=None):
    """Exact-cell fraction over the region (all cells by default) and the differing cells."""
    cells = [(i % width, i // width) for i in range(len(old))]
    if region: cells = [p for p in cells if region(*p)]
    diffs = [p for p in cells if norm(old[p[1] * width + p[0]]) != norm(new[p])]
    return {'cells': len(cells), 'exact': len(cells) - len(diffs),
            'exact_fraction': round((len(cells) - len(diffs)) / len(cells), 6)}, diffs

def as_map(width, words):
    return {(i % width, i // width): norm(c) for i, c in enumerate(words)}

def pair(old, new, crop, title, cw=6, ch=12):
    x0, y0, x1, y1 = crop
    take = lambda cells: {(x - x0, y - y0): norm(c) for (x, y), c in cells.items() if x0 <= x < x1 and y0 <= y < y1}
    a = compare.draw(take(old), x1 - x0, y1 - y0, f'old  {title}', cw, ch)
    b = compare.draw(take(new), x1 - x0, y1 - y0, f'SDK  {title}', cw, ch)
    tile = Image.new('RGB', (a.width * 2 + 4, a.height), '#1b2433')
    tile.paste(a, (0, 0)); tile.paste(b, (a.width + 4, 0))
    return tile

def sheet(tiles, columns, path):
    tw, th = tiles[0].size
    rows = (len(tiles) + columns - 1) // columns
    img = Image.new('RGB', (columns * tw + (columns + 1) * 8, rows * (th + 8) + 8), '#0b0f16')
    for i, t in enumerate(tiles):
        img.paste(t, (8 + (i % columns) * (tw + 8), 8 + (i // columns) * (th + 8)))
    GALLERY.mkdir(parents=True, exist_ok=True)
    img.save(path, optimize=True)
    print(path, img.size)

def transitions():
    rows, tiles, frames = [], [], []
    for effect in old_windows.effects():
        name = effect.split('/', 1)[1]
        row = {'item': name}
        for geometry in ['native', 'source']:
            for direction in ['enter', 'exit']:
                runs = []
                for t in old_windows.TIMES_US:
                    w, h, old = old_windows.transition(effect, geometry, direction, t)
                    new = new_cells('transition', name, geometry, direction, t)
                    s, diffs = score(w, old, new)
                    runs.append({'time_us': t, **s, 'first_diffs': diffs[:5]})
                    if geometry == 'native' and direction == 'exit' and t == 400000:
                        tiles.append(pair(as_map(w, old), new, (14, 4, 66, 27), name))
                    if name in ('lamp-genie', 'shard-burst', 'ribbon-genie') and geometry == 'native' and direction == 'enter':
                        frames.append(pair(as_map(w, old), new, (14, 4, 66, 27), f'{name} {t // 1000} ms'))
                row[f'{geometry}-{direction}'] = runs
        exact = [r['exact_fraction'] for k, v in row.items() if k != 'item' for r in v]
        row['min_exact_fraction'] = min(exact)
        rows.append(row)
        print(json.dumps({'item': name, 'min_exact_fraction': row['min_exact_fraction'], 'frames': len(exact)}))
    sheet(tiles, 4, GALLERY / 'window-transitions.png')
    sheet(frames, 6, GALLERY / 'window-transition-frames.png')
    return rows

# Window Theatre application chrome rows on the 100 x 40 backdrop screen
# (header, rule, theatre line, selection line, dock tab, rule, prompt,
# footer). They are scored in the chrome section, not here.
THEATRE_CHROME_ROWS = {1, 3, 5, 29, 35, 36, 38}
def backdrop_region(x, y):
    return y not in THEATRE_CHROME_ROWS and not (31 <= y <= 33 and 3 <= x < 31)

def backgrounds():
    rows, tiles = [], []
    W, H = old_windows.BACKGROUND_SCREEN
    for style in old_windows.BACKGROUND_STYLES:
        row = {'item': style, 'scored_cells_per_frame': sum(backdrop_region(x, y) for y in range(H) for x in range(W))}
        for sampling in ['half', 'vertical', 'braille', 'cell']:
            runs = []
            for t in (old_windows.BACKGROUND_TIMES_US if sampling == 'half' else [1200000]):
                w, h, old = old_windows.background(style, t, sampling)
                new = new_cells('background', style, t, sampling)
                s, diffs = score(w, old, new, backdrop_region)
                glyphs = sorted({old[y * w + x][0] for x, y in diffs})
                cells = [{'cell': [x, y], 'old': old[y * w + x], 'sdk': new[(x, y)]} for x, y in diffs[:64]]
                runs.append({'time_us': t, **s, 'diffs': cells, 'old_glyphs_at_diffs': glyphs})
                if sampling == 'half' and t == 1200000:
                    tiles.append(pair(as_map(w, old), new, (0, 6, 100, 29), style, 4, 8))
            row[sampling] = runs
        row['min_exact_fraction'] = min(r['exact_fraction'] for k in ['half', 'vertical', 'braille', 'cell'] for r in row[k])
        rows.append(row)
        print(json.dumps({'item': style, 'min_exact_fraction': row['min_exact_fraction']}))
    sheet(tiles, 3, GALLERY / 'window-styles.png')
    return rows

def atlas_capture(component, state):
    captures = json.load(open(old_windows.OLD_SDK / 'docs/current/images/CAPTURES.json'))['captures']
    return next(c for c in captures if c['component'] == component and c['state'] == state)

def modal():
    rows, tiles = [], []
    for state in ['default', 'advanced']:
        capture = atlas_capture('modal', state)
        t = capture['request']['timeUs']
        w, h, old, digest = old_windows.modal(t)
        new = new_cells('modal', t)
        s, diffs = score(w, old, new)
        rows.append({'item': f'modal-{state}', 'time_us': t, 'old_matches_atlas_hash': digest == capture['cellSha256'],
                     **s, 'first_diffs': diffs[:5]})
        tiles.append(pair(as_map(w, old), new, (0, 0, w, h), f'modal / {state}'))
        print(json.dumps(rows[-1]))
    sheet(tiles, 2, GALLERY / 'window-modal.png')
    return rows

def chrome():
    rows, tiles = [], []
    for state in old_windows.CHROME_STATES:
        w, h, old = old_windows.chrome(state)
        args = ['chrome', state['chrome'], state.get('controlWidth', 10), state.get('controlHeight', 3)]
        if state['chrome'] == 'custom':
            args += [state.get('customSide', 'right'), state.get('customOrder', 'minimize,maximize,background,close'),
                     state.get('customGlyphs', '\u2212,\u25a1,\u25c7,\u00d7')]
        new = new_cells(*args)
        s, diffs = score(w, old, new, backdrop_region)
        top = 6 + state.get('controlHeight', 3)
        bar, _ = score(w, old, new, lambda x, y: 6 <= y < top)
        name = '-'.join(str(v) for v in state.values())
        rows.append({'item': name, 'state': state, 'toolbar_rows': bar, **s, 'first_diffs': diffs[:5]})
        tiles.append(pair(as_map(w, old), new, (0, 6, w, top + 1), name))
        print(json.dumps({'item': name, 'exact_fraction': s['exact_fraction'], 'toolbar': bar['exact_fraction']}))
    sheet(tiles, 2, GALLERY / 'window-chrome.png')
    return rows

ATLAS_CHROME_ROWS = {0, 49}   # the workbench header and prompt rows

def atlas():
    """The atlas `window` entry (recipe `windows`), replayed and checked
    against the atlas cell hash, and drawn by the example: environment,
    starfield and glass meshes through nt_backdrop_render, readable panels
    from stock components, the dock. Scored outside the header and prompt
    rows at both atlas states and through the windows' entrance."""
    rows, tiles = [], []
    for label, t in [('default', 0), ('150ms', 150000), ('300ms', 300000), ('450ms', 450000), ('600ms', 600000),
                     ('advanced', 1200000), ('3s', 3000000)]:
        w, h, old, digest = old_windows.atlas_windows(t)
        new = new_cells('atlas', t)
        s, diffs = score(w, old, new, lambda x, y: y not in ATLAS_CHROME_ROWS)
        row = {'item': f'window-{label}', 'time_us': t, **s, 'first_diffs': diffs[:5]}
        if label in ('default', 'advanced'):
            row['old_matches_atlas_hash'] = digest == atlas_capture('window', label)['cellSha256']
        rows.append(row)
        if label in ('300ms', 'advanced'):
            tiles.append(pair(as_map(w, old), new, (0, 0, w, h), f'window / {label}', 5, 10))
        print(json.dumps(row))
    sheet(tiles, 1, GALLERY / 'window-atlas.png')
    return rows

def posed():
    """The 43 transitions with the window posed in 3D (yaw 25, pitch -10, roll 5)
    under a camera pitched -9 degrees, alone and in front of a second
    textured window posed the other way, sharing the depth buffer."""
    rows, tiles = [], []
    for effect in old_windows.effects():
        name = effect.split('/', 1)[1]
        row = {'item': name}
        for scene in ['posed', 'pair']:
            for geometry in ['native', 'source']:
                for direction in ['enter', 'exit']:
                    runs = []
                    for t in [250000, 550000, 850000]:
                        w, h, old = old_windows.transition(effect, geometry, direction, t, scene)
                        new = new_cells('transition', name, geometry, direction, t, scene)
                        s, diffs = score(w, old, new)
                        runs.append({'time_us': t, **s, 'first_diffs': diffs[:5]})
                        if scene == 'pair' and geometry == 'native' and direction == 'exit' and t == 550000:
                            tiles.append(pair(as_map(w, old), new, (14, 6, 66, 27), name))
                    row[f'{scene}-{geometry}-{direction}'] = runs
        row['min_exact_fraction'] = min(r['exact_fraction'] for k, v in row.items() if k != 'item' for r in v)
        rows.append(row)
        print(json.dumps({'item': name, 'min_exact_fraction': row['min_exact_fraction']}))
    sheet(tiles, 4, GALLERY / 'window-transitions-posed.png')
    return rows

def content():
    """Windows with generated content: one 34 x 18 window on a 120 x 40
    screen under the RC2 camera. Every transition through minimize (at 1 s)
    and restore (at 3 s), six times each; the maximize, roll and read
    scripts; and all ten window shapes."""
    rows, tiles = [], []
    cases = [(e.split('/', 1)[1], 'minimize-restore', 'rectangle', 'flat') for e in old_windows.effects()]
    cases += [('lamp-genie', 'maximize', 'rectangle', 'flat'), ('glass-dissolve', 'roll', 'rectangle', 'flat'),
              ('glass-dissolve', 'read', 'rectangle', 'flat')]
    cases += [('lamp-genie', 'minimize-restore', shape, 'flat') for shape in
              ['rounded', 'ellipse', 'hexagon', 'diamond', 'capsule', 'ticket', 'squircle', 'petal', 'wave']]
    # A scope that sweeps: sloped segments between the waveform's points.
    cases += [('lamp-genie', 'minimize-restore', 'rectangle', 'sine'), ('lamp-genie', 'maximize', 'rectangle', 'sine'),
              ('lamp-genie', 'minimize-restore', 'ellipse', 'sine')]
    for name, script, shape, waveform in cases:
        times = old_windows.CONTENT_TIMES_US[script]
        if shape != 'rectangle': times = [900000, 1300000, 1600000, 3300000, 3600000, 3900000]
        runs = []
        for t in times:
            w, h, old = old_windows.content('window-transition/' + name, script, t, shape, waveform)
            new = new_cells('content', name, script, t, shape, waveform)
            s, diffs = score(w, old, new)
            runs.append({'time_us': t, **s, 'first_diffs': diffs[:5]})
            if (script != 'minimize-restore' or shape != 'rectangle' or name in ('lamp-genie', 'vortex-fold')) and \
               t in (1450000, 1300000, 2000000, 1500000) and (waveform == 'flat' or t == 2000000 or shape == 'ellipse'):
                tiles.append(pair(as_map(w, old), new, (0, 8, w, h - 10), f'{name} {script} {shape} {t // 1000} ms', 4, 8))
        row = {'item': f'{name}-{script}-{shape}' + ('' if waveform == 'flat' else '-sine'), 'frames': runs,
               'min_exact_fraction': min(r['exact_fraction'] for r in runs)}
        rows.append(row)
        print(json.dumps({'item': row['item'], 'min_exact_fraction': row['min_exact_fraction'], 'frames': len(runs)}))
    sheet(tiles, 3, GALLERY / 'window-content.png')
    return rows

ATELIER_CUSTOM = {'customSide': 'left', 'customOrder': ['close', 'fade', 'maximize', 'minimize'],
                  'customGlyphs': ['\u2726', '\u25c6', '\u2191', '\u2193'], 'toolWidth': 8, 'toolHeight': 3}

def atelier():
    """Atelier windows: two windows (a live scope and a table) drawn as SDK
    splat panels; window 1 runs every transition through minimize and
    restore at twelve times, then every action script, every chrome
    profile and every shape."""
    rows, tiles = [], []
    cases = [(e.split('/', 1)[1], 'minimize-restore', 'mac', 'rectangle') for e in old_windows.effects()]
    cases += [('silk-dissolve', s, 'mac', 'rectangle') for s in ['maximize', 'roll', 'fade', 'close-restore']]
    cases += [('ribbon-genie', 'minimize-restore', c, 'rectangle') for c in ['windows', 'gnome', 'custom']]
    cases += [('petal-bloom', 'minimize-restore', 'mac', s) for s in
              ['rounded', 'ellipse', 'hexagon', 'diamond', 'capsule', 'ticket', 'squircle', 'petal', 'wave', 'cloud', 'polygon']]
    for name, script, chrome, shape in cases:
        times = old_windows.ATELIER_TIMES_US if chrome == 'mac' and shape == 'rectangle' else [1150000, 1450000, 2000000, 3150000, 3450000, 4000000]
        custom = ATELIER_CUSTOM if chrome == 'custom' else None
        extra = [] if not custom else [8, 3, 'left', 'close,fade,maximize,minimize', '\u2726,\u25c6,\u2191,\u2193']
        runs = []
        for t in times:
            w, h, old = old_windows.atelier('window-transition/' + name, script, t, chrome, shape, custom)
            new = new_cells('atelier', name, script, t, chrome, shape, *extra)
            s, diffs = score(w, old, new)
            runs.append({'time_us': t, **s, 'first_diffs': diffs[:5]})
            if t == 1450000 and (script != 'minimize-restore' or chrome != 'mac' or shape != 'rectangle' or name in ('ribbon-genie', 'vortex-fold')):
                tiles.append(pair(as_map(w, old), new, (0, 3, w, h - 1), f'{name} {script} {chrome} {shape}', 4, 8))
        row = {'item': f'{name}-{script}-{chrome}-{shape}', 'frames': runs,
               'min_exact_fraction': min(r['exact_fraction'] for r in runs)}
        rows.append(row)
        print(json.dumps({'item': row['item'], 'min_exact_fraction': row['min_exact_fraction'], 'frames': len(runs)}))
    sheet(tiles, 3, GALLERY / 'window-atelier.png')
    return rows

SECTIONS = {'atelier': atelier, 'content': content, 'posed': posed, 'atlas': atlas, 'chrome': chrome, 'transitions': transitions, 'backgrounds': backgrounds, 'modal': modal}

if __name__ == '__main__':
    wanted = sys.argv[1:] or list(SECTIONS)
    OUT.mkdir(parents=True, exist_ok=True)
    path = OUT / 'window-parity.json'
    results = json.load(open(path)) if path.exists() else {}
    for section in wanted:
        results[section] = SECTIONS[section]()
    json.dump(results, open(path, 'w'), indent=1)
    print(path)
