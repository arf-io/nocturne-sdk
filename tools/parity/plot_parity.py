"""Charts over sampling modes, reveal, state and material: nocturne-tui-sdk
against the widget-sheet example.

The chart kinds are the old geometric widgets, kinds 6 to 13 in ui.c
(progress, bars, pie, donut, scatter, line, digits, edge): the only ones
whose command accepts sampling and revealMs (commands.c planWidget). Each
starts from its atlas default request (plus three variants: scatter with
the plus marker, mode 1, and pie and donut turned by startAngle 30 and cut
by sweepAngle 270) and is drawn in every sampling mode the command accepts
(inherit under the stock hybrid scene, under a cell scene and under a half
scene; cell, half, braille, hybrid), revealing over 1.6 s, at eleven times
from 0 to settled, in each of these states:

  enabled         the atlas request as is
  disabled        enabled: false
  pulse           active: true (the breathing fill)
  disabled-pulse  both
  selected        selected: true
  change          at 0.8 s the active state's value and data arrive mid-reveal
  replay          the same change with replay: true, restarting the reveal
  border          border: rounded, padding: 1

A second matrix draws the eight kinds under four pattern materials (the
old `material` op with a pattern: plasma, wave, concentric and diamond on
asset-lab's palettes) in cell, half and braille sampling, enabled and
pulsing, at six times. The old engine colors every lit dot from the
pattern at the dot's center.

Every cell of rows 1 to 19 of the 80 x 24 screen is scored (glyph, fg and
bg; empty cells normalized as in widget_parity.py): the widget's whole
screen. Row 0 and rows 20 to 23 are the old workbench header and prompt,
which the widget sheet does not draw (as in widget_parity.py); the material
entry scores that chrome. Writes build-parity/plot-parity.json and
docs/gallery/parity/charts.png (old left, SDK right)."""
import json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OLD_SDK, OUT, GALLERY, REPO
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
SHEET = Path(os.environ.get('WIDGET_SHEET', REPO / 'build-widgets' / 'widget_sheet'))
PALETTES = OLD_SDK / 'native/palettes.json'
KINDS = ['progress', 'bars', 'pie', 'donut', 'scatter', 'line', 'digits', 'edge',
         'scatter-plus', 'pie-sweep', 'donut-sweep']
SAMPLINGS = ['inherit', 'inherit-cell', 'inherit-half', 'cell', 'half', 'braille', 'hybrid']
STATES = ['enabled', 'disabled', 'pulse', 'disabled-pulse', 'selected', 'change', 'replay', 'border']
TIMES_MS = [0, 100, 200, 400, 600, 800, 1000, 1200, 1400, 1600, 2400]
PATTERNS = ['plasma:smart-dark', 'wave:saas-blue', 'concentric:copper', 'diamond:gold']
PATTERN_KINDS = KINDS[:8]
PATTERN_SAMPLINGS = ['cell', 'half', 'braille']
PATTERN_STATES = ['enabled', 'pulse']
PATTERN_TIMES_MS = [0, 200, 600, 1000, 1600, 2400]
REVEAL_MS, CHANGE_MS = 1600, 800
W, H = 80, 24
ROWS = range(1, 20)
ATLAS = {c['id'][7:]: c for c in json.load(open(OLD_SDK / 'docs/current/components.json'))['components']
         if c['id'].startswith('widget-')}


def norm(c):
    g, f, b = c
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)


def pattern_command(spec):
    """The old material op for KIND:PALETTE, as asset-lab builds it."""
    kind, name = spec.split(':')
    palette = next(p for p in json.load(open(PALETTES)) if p['id'] == name)
    rgb = lambda h: int(h.lstrip('#'), 16)
    return {'op': 'material', 'id': 2, 'pattern': {'kind': kind, 'periodMs': 3000, 'baseRgb': rgb(palette['background']),
            'brightnessMilli': 1000, 'saturationMilli': 1000, 'palette': [rgb(c) for c in palette['colors']]}}


def old_frames(kind, sampling, state, pattern, times):
    base = kind.split('-')[0]
    default, active = ATLAS[base]['states'][0]['commands'], ATLAS[base]['states'][1]['commands'][-1]
    widget = dict(default[2], revealMs=REVEAL_MS)
    environment = dict(default[1])
    if sampling.startswith('inherit'):
        widget.pop('sampling')
        if sampling != 'inherit': environment['sampling'] = sampling.split('-')[1]
    else: widget['sampling'] = sampling
    if kind == 'scatter-plus': widget['mode'] = 1
    if kind.endswith('-sweep'): widget.update(startAngle=30, sweepAngle=270)
    if 'disabled' in state: widget['enabled'] = False
    if 'pulse' in state: widget['active'] = True
    if state == 'selected': widget['selected'] = True
    if state == 'border': widget.update(border='rounded', padding=1)
    change = None
    if state in ('change', 'replay'):
        change = {k: v for k, v in active.items() if k in ('op', 'id', 'value', 'data')}
        if state == 'replay': change['replay'] = True
    frames = {}
    with NativeScene(library=LIB) as s:
        for command in [default[0], environment] + ([pattern_command(pattern)] if pattern else []) + [widget]:
            s.command(command)
        for t in times:
            if change and t >= CHANGE_MS:
                s.advance_to(CHANGE_MS * 1000); s.command(change); change = None
            s.advance_to(t * 1000)
            words = list(s.render().words())
            frames[t] = [norm(tuple(words[y * W + x][:3])) for y in ROWS for x in range(W)]
    return frames


def sdk_args(kind, sampling, state, t, pattern):
    # An inherited mode is the scene's: the stock hybrid, or the scene's cell or half.
    mode = {'inherit': 'hybrid', 'inherit-cell': 'cell', 'inherit-half': 'half'}.get(sampling, sampling)
    args = [kind.split('-')[0], 'default', '--sampling', mode, '--reveal', str(REVEAL_MS), '--time', str(t)]
    if kind == 'scatter-plus': args.append('--plus')
    if kind.endswith('-sweep'): args += ['--start', '30', '--sweep', '270']
    if 'disabled' in state: args.append('--disabled')
    if 'pulse' in state: args.append('--pulse')
    if state == 'selected': args.append('--selected')
    if state == 'border': args.append('--border')
    if state in ('change', 'replay') and t >= CHANGE_MS:
        args += ['--change', str(CHANGE_MS)] + (['--replay'] if state == 'replay' else [])
    if pattern: args += ['--pattern', pattern, '--palettes', str(PALETTES)]
    return args


def sdk_frame(case):
    kind, sampling, state, pattern, t = case
    tag = pattern.replace(':', '-') if pattern else 'plain'
    tsv = OUT / 'plots' / f'new-{kind}-{sampling}-{state}-{tag}-{t}.tsv'
    subprocess.run([SHEET] + sdk_args(kind, sampling, state, t, pattern) + ['--dump', tsv], check=True)
    _, _, cells = compare.load_new(tsv)
    return [norm(cells[(x, y)]) for y in ROWS for x in range(W)]


def tile(old, new, label):
    crop = lambda cells: {(x - 6, y - 4): cells[(y - ROWS[0]) * W + x] for y in range(4, 18) for x in range(6, 70)}
    a = compare.draw(crop(old), 64, 14, f'old / {label}')
    b = compare.draw(crop(new), 64, 14, 'SDK')
    out = Image.new('RGB', (a.width * 2 + 6, a.height), '#1b2433')
    out.paste(a, (0, 0)); out.paste(b, (a.width + 6, 0))
    return out


SHOWCASE = {('donut', 'half', 'enabled', None, 600), ('bars', 'cell', 'enabled', None, 600),
            ('digits', 'half', 'enabled', None, 1000), ('line', 'cell', 'enabled', None, 600),
            ('progress', 'half', 'enabled', None, 600), ('pie', 'braille', 'enabled', None, 1000),
            ('bars', 'braille', 'disabled', None, 1000), ('bars', 'braille', 'pulse', None, 1000),
            ('donut', 'braille', 'disabled-pulse', None, 1000), ('scatter', 'half', 'selected', None, 2400),
            ('bars', 'half', 'change', None, 1200), ('line', 'braille', 'replay', None, 1200),
            ('donut', 'cell', 'border', None, 1000), ('line', 'inherit-half', 'enabled', None, 2400),
            ('scatter-plus', 'braille', 'enabled', None, 2400), ('pie-sweep', 'half', 'enabled', None, 1000),
            ('donut-sweep', 'cell', 'pulse', None, 2400), ('edge', 'cell', 'enabled', None, 2400),
            ('bars', 'braille', 'enabled', 'plasma:smart-dark', 1000),
            ('donut', 'half', 'pulse', 'concentric:copper', 1000),
            ('digits', 'braille', 'enabled', 'wave:saas-blue', 2400),
            ('pie', 'cell', 'enabled', 'diamond:gold', 1600),
            ('line', 'braille', 'pulse', 'plasma:smart-dark', 600),
            ('progress', 'cell', 'enabled', 'wave:saas-blue', 2400)}


def main():
    (OUT / 'plots').mkdir(parents=True, exist_ok=True)
    configs = [(k, s, st, None, TIMES_MS) for k in KINDS for s in SAMPLINGS for st in STATES] + \
              [(k, s, st, p, PATTERN_TIMES_MS) for p in PATTERNS for k in PATTERN_KINDS
               for s in PATTERN_SAMPLINGS for st in PATTERN_STATES]
    results, tiles, worst = [], [], []
    jobs = max(1, int(os.environ.get('NOCTURNE_JOBS', '8')))
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        for kind, sampling, state, pattern, times in configs:
            row = {'kind': kind, 'sampling': sampling, 'state': state, 'pattern': pattern, 'times_ms': {}}
            old = old_frames(kind, sampling, state, pattern, times)
            cases = ((kind, sampling, state, pattern, t) for t in times)
            for t, n in zip(times, pool.map(sdk_frame, cases)):
                o = old[t]
                same = sum(a == b for a, b in zip(o, n))
                diff = [{'x': i % W, 'y': i // W + ROWS[0], 'old': list(a), 'sdk': list(b)}
                        for i, (a, b) in enumerate(zip(o, n)) if a != b]
                row['times_ms'][t] = {'cells_equal': same, 'cells': len(o), 'old_ink_cells': sum(c[0] != 32 for c in o),
                                      'first_differences': diff[:6]}
                if same < len(o): worst.append((same / len(o), kind, sampling, state, pattern, t))
                if (kind, sampling, state, pattern, t) in SHOWCASE:
                    tiles.append(tile(o, n, f'{kind} {sampling} {state} {pattern or ""} {t} ms'))
            row['all_equal'] = all(v['cells_equal'] == v['cells'] for v in row['times_ms'].values())
            results.append(row)
            if not row['all_equal']:
                print(kind, sampling, state, pattern, [v['cells_equal'] for v in row['times_ms'].values()])
    worst.sort(key=lambda w: w[0])
    frames = [v for r in results for v in r['times_ms'].values()]
    patterned = [v for r in results if r['pattern'] for v in r['times_ms'].values()]
    summary = {'frames': len(frames), 'frames_exact': sum(v['cells_equal'] == v['cells'] for v in frames),
               'cells': sum(v['cells'] for v in frames), 'cells_equal': sum(v['cells_equal'] for v in frames),
               'pattern_frames': len(patterned),
               'pattern_frames_exact': sum(v['cells_equal'] == v['cells'] for v in patterned),
               'worst': [dict(zip(['share', 'kind', 'sampling', 'state', 'pattern', 't_ms'], w)) for w in worst[:20]]}
    json.dump({'summary': summary, 'times_ms': TIMES_MS, 'pattern_times_ms': PATTERN_TIMES_MS,
               'reveal_ms': REVEAL_MS, 'change_ms': CHANGE_MS, 'results': results},
              open(OUT / 'plot-parity.json', 'w'), indent=1)
    print(json.dumps(summary))
    cols = 3; tw, th = tiles[0].size
    sheet = Image.new('RGB', (cols * tw + (cols + 1) * 10, ((len(tiles) + cols - 1) // cols) * (th + 10) + 10), '#0b0f16')
    for i, t in enumerate(tiles):
        sheet.paste(t, (10 + (i % cols) * (tw + 10), 10 + (i // cols) * (th + 10)))
    GALLERY.mkdir(parents=True, exist_ok=True)
    sheet.save(GALLERY / 'charts.png', optimize=True)
    print(GALLERY / 'charts.png', sheet.size)


if __name__ == '__main__':
    main()
