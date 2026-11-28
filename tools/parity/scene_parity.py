"""Score the 18 widget kinds through the JSON route: each atlas state is a
document in examples/scene-json/widgets/, rendered by the scene-json runner
and compared with the original engine's render (old_widgets.py dumps) using
the scoring of widget_parity.py. Also checks that the JSON route reproduces
the widget-sheet example's cells exactly when its dumps are present.
Writes build-parity/scene-parity.json and docs/gallery/parity/scene-widgets.png.

Then the stream scenes: for each row of STREAMS, a document of
examples/scene-json/scenes/ and the C example invocation it reproduces, run
at each time and compared byte for byte (the dumps' x, y, scalar, fg, bg
lines). Writes build-parity/scene-streams.json.

usage: scene_parity.py [--streams-only] [NAME...]"""
import json, os, subprocess, sys
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OUT, GALLERY, REPO
KINDS = ['text', 'box', 'rule', 'button', 'item', 'cursor', 'progress', 'bars', 'pie', 'donut',
         'scatter', 'line', 'digits', 'edge', 'checkbox', 'radio', 'select', 'scrollbar']
SIZE = {'text': (60, 3), 'box': (60, 10), 'rule': (60, 3), 'button': (60, 3), 'item': (60, 3),
        'cursor': (2, 2), 'progress': (60, 10), 'bars': (60, 10), 'pie': (28, 12), 'donut': (28, 12),
        'scatter': (60, 10), 'line': (60, 10), 'digits': (30, 10), 'edge': (60, 10), 'checkbox': (60, 3),
        'radio': (60, 3), 'select': (60, 3), 'scrollbar': (2, 12)}

def norm(c):
    g, f, b = c
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)

def region(cells):
    """The same normalization and rows as widget_parity.py."""
    return {(x, y): norm(c) for (x, y), c in cells.items() if 1 <= y <= 19}
RUNNER = Path(os.environ.get('SCENE_JSON', REPO / 'build-scene' / 'scene_json'))
DOCS = REPO / 'examples' / 'scene-json' / 'widgets'

def score(kind, state):
    w, h, old = compare.load_old(OUT / 'widgets' / f'{kind}-{state}.json')
    tsv = OUT / 'widgets' / f'scene-{kind}-{state}.tsv'
    subprocess.run([RUNNER, DOCS / f'{kind}-{state}.json', '--dump', tsv], check=True)
    _, _, new = compare.load_new(tsv)
    o, n = region(old), region(new)
    ink_o = {p for p, c in o.items() if c[0] != 32}; ink_n = {p for p, c in n.items() if c[0] != 32}
    w0, h0 = SIZE[kind]
    rect = [(x, y) for y in range(5, 5 + h0) for x in range(8, 8 + w0)]
    result = {
        'rect_cells_equal': round(sum(o[p] == n[p] for p in rect) / len(rect), 4),
        'outside_rect_equal': all(o[p] == n[p] for p in o if p not in set(rect)),
        'ink_overlap': round(len(ink_o & ink_n) / len(ink_o | ink_n), 4) if ink_o | ink_n else None,
    }
    sheet = OUT / 'widgets' / f'new-{kind}-{state}.tsv'
    if sheet.exists():
        result['same_cells_as_widget_sheet'] = tsv.read_text() == sheet.read_text()
    return result, o, n

# ---- stream scenes ----
# (name, stream, document, example binary, argument template, times, runner
# time, runner arguments) where the template's {t} is the time in the
# example's unit, {dump} the output path, runner_time maps t to the runner's
# --time milliseconds and the runner arguments select the example's dump style.
B = lambda *p: str(REPO.joinpath(*p))
STREAMS = [
    ('text transition', 'TEXT', 'text-glyph-rain.json', B('build-text', 'text_transitions'),
     ['glyph-rain', '--time-ms', '{t}', '--dump', '{dump}'], [300, 600, 1100], lambda t: t),
    ('model view of an OBJ', 'SPATIAL', 'model-view-knot.json', B('build-model', 'model_view'),
     [B('build-parity', 'knot.obj'), '--size', '64x30', '--draw', 'faces', '--time', '{t}', '--turn', '0.6',
      '--background', '0b0f16', '--dump', '{dump}'], [0, 900, 1800], lambda t: t),
    ('prompt with typing effects', 'PROMPT', 'prompt-typing.json', B('build-prompt', 'prompt_catalog'),
     ['typing-embers', '{t}', '--dump', '{dump}'], [300000, 900000, 1500000], lambda t: t // 1000, ['--dump-style', 'lead']),
    ('status area', 'PROMPT', 'status-modes.json', B('build-prompt', 'prompt_catalog'),
     ['status-modes', '{t}', '--dump', '{dump}'], [300000, 900000, 1500000], lambda t: t // 1000, ['--dump-style', 'lead']),
    ('TheDraw text', 'ASSETS', 'tdf-text.json', B('build-asset', 'asset_lab'),
     ['tdf', 'NOCTURNE', '--dump', '{dump}'], [0, 500, 1000], lambda t: t),
    ('material on a label', 'ASSETS', 'material-label.json', B('build-asset', 'asset_lab'),
     ['material', 'oklch-hue', '{t}', '--dump', '{dump}'], [350000, 1250000, 2050000], lambda t: t // 1000),
    ('3D graph', 'GRAPH', 'graph-3d.json', B('build-graph3d', 'graph_3d'),
     ['frame', '{t}', '--dump', '{dump}'], [0, 400000, 1200000], lambda t: t // 1000),
    ('3D graph, source layout', 'GRAPH', 'graph-3d-source.json', B('build-graph3d', 'graph_3d'),
     ['frame', '{t}', '--source', '--dump', '{dump}'], [0, 400000, 1200000], lambda t: t // 1000),
    ('stage sheet', 'STAGE', 'stage-sheet.json', B('build-stage', 'stage_sheet'),
     ['--nodes', B('build-parity', 'stage-nodes.txt'), '--time', '{t}', '--dump', '{dump}'], [0, 700, 1500], lambda t: t),
    ('window transition with glass', 'WINDOW', 'window-lamp-genie.json', B('build-window', 'window_catalog'),
     ['transition', 'lamp-genie', 'native', 'enter', '{t}', '--dump', '{dump}'], [250000, 500000, 900000],
     lambda t: t // 1000, [], 'scene_json_window'),
    ('backdrop with stars', 'CAMERA', 'sky-stars.json', B('build-sky', 'camera_sky'),
     ['sky', 'stars', '--time', '{t}', '--dump', '{dump}'], [0, 1000, 2500], lambda t: t, [], 'scene_json_sky'),
    ('camera flight', 'CAMERA', 'sky-flight.json', B('build-sky', 'camera_sky'),
     ['sky', 'stars', '--flight', 'banked', '--time', '{t}', '--dump', '{dump}'], [2000, 6000, 12000], lambda t: t, [],
     'scene_json_sky'),
    ('weather, analytic identity', 'WEATHER', 'weather-rain-threads.json', B('build-weather', 'weather_catalog'),
     ['weather/rain-threads', '--time', '{t}', '--dump', '{dump}'], [0.6, 1.2, 2.4], lambda t: int(t * 1000), [], 'scene_json_weather'),
    ('weather, stepped identity', 'WEATHER', 'weather-snowglobe.json', B('build-weather', 'weather_catalog'),
     ['weather/snowglobe', '--time', '{t}', '--dump', '{dump}'], [0.6, 1.2, 2.4], lambda t: int(t * 1000), [], 'scene_json_weather'),
    ('surface field', 'WEATHER', 'surface-field-silk-tide.json', B('build-weather', 'weather_catalog'),
     ['surface-field/silk-tide', '--time', '{t}', '--dump', '{dump}'], [0.6, 1.2, 2.4], lambda t: int(t * 1000), [], 'scene_json_weather'),
] + [(f'simulation view: {scene}', 'SIMVIEW', f'surface-{scene}.json', B('build-float', 'surface_flow_float'),
       [scene, '--time', '{t}', '--dump', '{dump}'], [500000, 1500000, 3000000], lambda t: t // 1000, [], 'scene_json_float')
      for scene in ('float', 'surface', 'flow', 'waterfall', 'channel', 'thickness', 'foam')]

def run_streams(only):
    rows = []
    for name, stream, doc, binary, template, times, runner_time, *extra in STREAMS:
        if only and name not in only and stream not in only: continue
        row = {'scene': name, 'stream': stream, 'document': doc, 'times': []}
        for t in times:
            c_tsv, j_tsv = OUT / 'scenes' / f'{doc}-{t}-c.tsv', OUT / 'scenes' / f'{doc}-{t}-json.tsv'
            c_tsv.parent.mkdir(parents=True, exist_ok=True)
            subprocess.run([binary] + [a.format(t=t, dump=c_tsv) for a in template], check=True)
            runner = RUNNER.parent / extra[1] if len(extra) > 1 else RUNNER
            subprocess.run([runner, REPO / 'examples' / 'scene-json' / 'scenes' / doc, '--time', str(runner_time(t)),
                            '--dump', j_tsv] + (extra[0] if extra else []), check=True)
            a, b = c_tsv.read_text().splitlines(), j_tsv.read_text().splitlines()
            # Field by field: examples separate a cell's five fields by tabs or by spaces.
            differ = [(x.split()[:2]) for x, y in zip(a, b) if x.split() != y.split()] + (['length'] if len(a) != len(b) else [])
            row['times'].append({'t': t, 'cells': len(a), 'differing': len(differ), 'identical': not differ,
                                 'first': differ[:3]})
        row['identical'] = all(x['identical'] for x in row['times'])
        rows.append(row)
        print(json.dumps({'scene': name, 'identical': row['identical'],
                          'times': {x['t']: x['differing'] for x in row['times']}}))
    json.dump(rows, open(OUT / 'scene-streams.json', 'w'), indent=1)
    print(f"stream scenes byte-identical: {sum(r['identical'] for r in rows)}/{len(rows)}")
    return rows

ARGS = [a for a in sys.argv[1:] if not a.startswith('--')]
if '--streams-only' in sys.argv:
    run_streams(ARGS)
    sys.exit(0)

results, tiles = [], []
for kind in KINDS:
    row = {'kind': kind}
    for state in ['default', 'active']:
        row[state], o, n = score(kind, state)
        if state == 'active':
            crop = lambda cells: {(x, y - 3): c for (x, y), c in cells.items() if 3 <= y < 19}
            a = compare.draw(crop(o), 72, 16, f'old  /  {kind}')
            b = compare.draw(crop(n), 72, 16, f'JSON  /  {kind}')
            tile = Image.new('RGB', (a.width * 2 + 6, a.height), '#1b2433')
            tile.paste(a, (0, 0)); tile.paste(b, (a.width + 6, 0)); tiles.append(tile)
    results.append(row); print(json.dumps(row))
reference = OUT / 'widget-parity.json'
if reference.exists():
    sheet = {r['kind']: r for r in json.load(open(reference))}
    same = all(sheet[r['kind']][s][k] == r[s][k] for r in results for s in ('default', 'active')
               for k in ('rect_cells_equal', 'outside_rect_equal', 'ink_overlap'))
    print('scores identical to widget_parity.py:', same)
json.dump(results, open(OUT / 'scene-parity.json', 'w'), indent=1)
cols = 2; tw, th = tiles[0].size
sheet = Image.new('RGB', (cols * tw + (cols + 1) * 10, ((len(tiles) + cols - 1) // cols) * (th + 10) + 10), '#0b0f16')
for i, t in enumerate(tiles):
    sheet.paste(t, (10 + (i % cols) * (tw + 10), 10 + (i // cols) * (th + 10)))
GALLERY.mkdir(parents=True, exist_ok=True)
sheet.save(GALLERY / 'scene-widgets.png', optimize=True); print(GALLERY / 'scene-widgets.png', sheet.size)
run_streams(ARGS)
