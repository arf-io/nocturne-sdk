"""Camera, flight, path and sky parity: nocturne-tui-sdk against the
camera-sky example.

  * poses: every scenario in camera_scenarios.py, old info() camera against
    the example's pose script (camera_poses.py);
  * skies: each environment style, the default starfield and the original
    WorldStarfield under each flight plan, rendered by both at >= 6 times
    without the old Workbench chrome (canvas presentation, no prompt);
  * atlas: the camera, flight, background and path entries of
    docs/current/components.json, replayed exactly, scored outside the
    chrome rows other streams own (and, for background, outside the
    surface-field cells, which an old-vs-old diff isolates).

Writes build-parity/camera-parity.json and docs/gallery/parity/
backgrounds.png and camera.png (old left, SDK right)."""
import hashlib, json, math, os, subprocess, sys
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare, camera_poses
from paths import OLD_SDK, OUT, GALLERY, REPO
from camera_scenarios import SCENARIOS
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
SKY = Path(os.environ.get('CAMERA_SKY', REPO / 'build-camera' / 'camera_sky'))
W, H = 160, 52
TIMES_MS = [0, 400, 1200, 2500, 4000, 7000]
RECIPES = {r['id']: r for r in json.load(open(OLD_SDK / 'native/recipes.json'))}
FLIGHT_CAMERA = dict(op='camera', profile='original', navigation='fly', position=[0, 0, 0], yaw=-18, pitch=8, roll=12,
                     fov=70, near=0.1, far=1000)
SOURCE_SKY = dict(op='environment', starProfile='source', worldSeed=2030, skyDensity=9, skyRadius=280,
                  skyExposure=6500, trailMs=100, textLightness=0.83, textChroma=0.1)
FLIGHTS = {
    'cruise': dict(op='flight', profile='original', cruise=dict(speed=14, heading=dict(yaw=28, pitch=12))),
    'banked': RECIPES['flight-banked']['commands'][2],
    'flat': RECIPES['flight-flat']['commands'][2],
    'climb-roll-dive': RECIPES['flight-climb-roll-dive']['commands'][2],
}
BARE = [dict(op='resize', width=W, height=H), dict(op='prompt', active=False)]
APP_STYLES = ['linear', 'double-axis', 'wave', 'plasma', 'caustics', 'vortex', 'contours', 'aurora', 'woven', 'moire',
              'tunnel', 'diamond', 'bilinear', 'checker', 'warp']
APP_W, APP_H = 136, 44
# The Kinetic application's own chrome (header, rules, selection line, dock,
# prompt and footer) belongs to the window stream; these rows are excluded.
APP_CHROME_ROWS = (1, 3, 5, APP_H - 11, APP_H - 9, APP_H - 8, APP_H - 7, APP_H - 5, APP_H - 4, APP_H - 2)
APP_TIMES_MS = [0, 400, 1200, 2500, 7000, 15000]  # Before the first automatic nova at 20 s.


def application(style, sampling):
    """The Kinetic window application with its palette window parked behind the camera."""
    return [dict(op='resize', width=APP_W, height=APP_H),
            dict(op='environment', presentation='canvas', style='solid', background=0x101319, stars=0),
            dict(op='floor', enabled=False, visible=False), dict(op='prompt', active=False),
            dict(op='camera', position=[0, 0, 62], yaw=0, pitch=0, roll=0, near=0.1, far=100000, fov=67,
                 orthographic=False, profile='original'),
            dict(op='window', id=1, title='P', text='x', position=[0, 0, 200], width=10, height=5, durationMs=0),
            dict(op='window-content', id=1, label='pearl', sourceIndex=0, text='x',
                 colors=[6584213, 11503803, 6924709, 12096631, 7565471], stopWidths=[], background=0x101319,
                 ink=14670028, lightness=0.62, chroma=0.14, brightness=0.28, hueOffset=0, feather=1),
            dict(op='window-application', paletteWindowId=1, scene='windows', backgroundStyle=style, sampling=sampling)]


def items():
    """name -> (old commands, example arguments)."""
    out = {}
    for style in ['solid', 'linear', 'plasma', 'wave', 'caustic', 'contours']:
        out['environment-' + style] = (BARE + [dict(op='environment', presentation='canvas', style=style, stars=0)],
                                       ['sky', style, '--viewport', '%dx%d' % (W, H)])
    out['starfield'] = (BARE + [dict(op='environment', presentation='canvas', stars=150)],
                        ['sky', 'stars', '--viewport', '%dx%d' % (W, H)])
    out['starfield-dense'] = (BARE + [dict(op='environment', presentation='canvas', stars=450, starFar=155),
                                      dict(op='camera', position=[20, 5, -30], yaw=40, pitch=6, roll=-10)],
                              ['sky', 'stars', '--stars', '450', '--star-far', '155', '--camera', '20,5,-30,40,6,-10',
                               '--viewport', '%dx%d' % (W, H)])
    out['starfield-plasma'] = (BARE + [dict(op='environment', presentation='canvas', style='plasma', stars=180)],
                               ['sky', 'plasma', '--stars', '180', '--viewport', '%dx%d' % (W, H)])
    eased = RECIPES['flight-eased']['commands']
    out['starfield-eased-flight'] = (BARE + [dict(op='environment', presentation='canvas', stars=450, starFar=155),
                                             eased[0], eased[2]],
                                     ['sky', 'stars', '--stars', '450', '--star-far', '155', '--flight', 'eased',
                                      '--viewport', '%dx%d' % (W, H)])
    for flight, command in FLIGHTS.items():
        out['source-sky-' + flight] = (BARE + [FLIGHT_CAMERA, dict(SOURCE_SKY, presentation='canvas'), command],
                                       ['sky', 'source', '--flight', flight])
    return out


def norm(c):
    g, f, b = c
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)


def old_frame(commands, time_us):
    with NativeScene(library=LIB) as s:
        for command in commands: s.command(command)
        s.advance_to(time_us)
        f = s.render()
        return {(i % f.width, i // f.width): norm(tuple(c[:3])) for i, c in enumerate(f.words())}, \
            hashlib.sha256(f.bytes).hexdigest(), s.info()


def new_frame(args, time_ms, tag):
    tsv = OUT / 'camera' / f'{tag}.tsv'
    subprocess.run([SKY] + args + ['--time', str(time_ms), '--dump', tsv], check=True)
    _, _, cells = compare.load_new(tsv)
    return {p: norm(c) for p, c in cells.items()}


def score(old, new, exclude=()):
    keys = [p for p in old if p not in exclude]
    equal = sum(old[p] == new[p] for p in keys)
    diff = [p for p in keys if old[p] != new[p]]
    return {'cells': len(keys), 'equal': equal, 'ratio': round(equal / len(keys), 6),
            'glyph_equal': sum(old[p][0] == new[p][0] for p in keys), 'first_differences':
            [{'x': x, 'y': y, 'old': old[(x, y)], 'sdk': new[(x, y)]} for x, y in diff[:8]]}


def tile(old, new, label, rows=(0, H), width=W):
    crop = lambda cells: {(x, y - rows[0]): c for (x, y), c in cells.items() if rows[0] <= y < rows[1]}
    a = compare.draw(crop(old), width, rows[1] - rows[0], f'old  /  {label}')
    b = compare.draw(crop(new), width, rows[1] - rows[0], f'SDK  /  {label}')
    t = Image.new('RGB', (a.width * 2 + 6, a.height), '#1b2433')
    t.paste(a, (0, 0)); t.paste(b, (a.width + 6, 0))
    return t


def sheet(tiles, path, cols=1):
    tw, th = max(t.size[0] for t in tiles), max(t.size[1] for t in tiles)
    img = Image.new('RGB', (cols * tw + (cols + 1) * 10, ((len(tiles) + cols - 1) // cols) * (th + 10) + 10), '#0b0f16')
    for i, t in enumerate(tiles): img.paste(t, (10 + (i % cols) * (tw + 10), 10 + (i // cols) * (th + 10)))
    GALLERY.mkdir(parents=True, exist_ok=True)
    img.save(path, optimize=True)
    print(path, img.size)


def skies():
    results, tiles = [], {'backgrounds': [], 'camera': []}
    for name, (commands, args) in items().items():
        row = {'item': name, 'times': []}
        # The eased flight turns after its 7 s cruise; sample into the turn and climb.
        for t in ([0, 1200, 7000, 12000, 21000, 30000] if name == 'starfield-eased-flight' else TIMES_MS):
            old, _, _ = old_frame(commands, t * 1000)
            new = new_frame(args, t, f'{name}-{t}')
            s = score(old, new)
            row['times'].append(dict(time_ms=t, **s))
            if t == 1200:
                tiles['camera' if name.startswith('source') else 'backgrounds'].append(tile(old, new, f'{name} at {t} ms'))
        row['min_ratio'] = min(x['ratio'] for x in row['times'])
        results.append(row)
        print('%-28s min exact %.4f  %s' % (name, row['min_ratio'], [x['ratio'] for x in row['times']]))
    for style in APP_STYLES:
        for sampling in ['half', 'vertical', 'braille', 'cell']:
            name = f'application-{style}-{sampling}'
            row = {'item': name, 'excluded_rows': list(APP_CHROME_ROWS), 'times': []}
            chrome = {(x, y) for x in range(APP_W) for y in APP_CHROME_ROWS}
            for t in APP_TIMES_MS:
                old, _, _ = old_frame(application(style, sampling), t * 1000)
                new = new_frame(['sky', 'app-' + style, '--size', f'{APP_W}x{APP_H}', '--app-sampling', sampling],
                                t, f'{name}-{t}')
                s = score(old, new, chrome)
                s['chrome_cells_differing'] = sum(old[p] != new[p] for p in chrome)
                row['times'].append(dict(time_ms=t, **s))
                if t == 1200 and sampling == 'half':
                    tiles['backgrounds'].append(tile(old, new, f'{name} at {t} ms', (0, APP_H), APP_W))
            row['min_ratio'] = min(x['ratio'] for x in row['times'])
            results.append(row)
            print('%-34s min exact %.4f outside chrome rows' % (name, row['min_ratio']))
    # The Observatory scene draws no chrome: every cell is scored.
    for style in APP_STYLES:
        for sampling in ['half', 'vertical', 'braille', 'cell']:
            name = f'observatory-{style}-{sampling}'
            commands = application(style, sampling)
            commands[-1]['scene'] = 'observatory'
            row = {'item': name, 'times': []}
            for t in APP_TIMES_MS:
                old, _, _ = old_frame(commands, t * 1000)
                new = new_frame(['sky', 'app-' + style, '--size', f'{APP_W}x{APP_H}', '--app-sampling', sampling,
                                 '--app-scene', 'observatory'], t, f'{name}-{t}')
                row['times'].append(dict(time_ms=t, **score(old, new)))
                if t == 7000 and style in ('warp', 'tunnel') and sampling == 'half':
                    tiles['backgrounds'].append(tile(old, new, f'{name} at {t} ms', (0, APP_H), APP_W))
            row['min_ratio'] = min(x['ratio'] for x in row['times'])
            results.append(row)
            print('%-34s min exact %.4f' % (name, row['min_ratio']))
    return results, tiles


def atlas_frames(tiles):
    atlas = json.load(open(OLD_SDK / 'docs/current/components.json'))
    captures = json.load(open(OLD_SDK / 'docs/current/images/CAPTURES.json'))['captures']
    sky_args = {'flight': ['sky', 'source', '--flight', 'cruise'], 'flight-banked': ['sky', 'source', '--flight', 'banked'],
                'silk': ['sky', 'plasma', '--stars', '180']}
    results = []
    for entry in atlas['components']:
        if entry['id'] not in ('camera', 'flight', 'background'): continue
        for state in entry['states']:
            recipe = RECIPES[state['recipeId']]
            commands = [dict(op='resize', width=W, height=H)] + recipe['commands']
            capture = next(c for c in captures if c['component'] == entry['id'] and c['state'] == state['id'])
            old, digest, _ = old_frame(commands, state['timeUs'])
            new = new_frame(sky_args[state['recipeId']], state['timeUs'] // 1000, f"atlas-{entry['id']}-{state['id']}")
            # Rows the old Workbench chrome owns: title bar, prompt line, status line.
            chrome = {(x, y) for x in range(W) for y in (0, H - 3, H - 1)}
            row = {'entry': entry['id'], 'state': state['id'], 'timeUs': state['timeUs'],
                   'old_matches_atlas_hash': digest == capture['cellSha256'],
                   'all_cells': score(old, new), 'outside_chrome': score(old, new, chrome)}
            if entry['id'] == 'background':
                bare = [c for c in commands if c['op'] not in ('field',)]
                unfielded, _, _ = old_frame(bare, state['timeUs'])
                fields = {p for p in old if old[p] != unfielded[p]}
                row['field_cells'] = len(fields)
                row['field_cells_outside_chrome'] = len(fields - chrome)
                row['outside_chrome_and_fields'] = score(old, new, chrome | fields)
                row['unfielded_outside_chrome'] = score(unfielded, new, chrome)
            results.append(row)
            print('atlas %-10s %-8s hash=%s outside chrome %.4f' % (entry['id'], state['id'], row['old_matches_atlas_hash'],
                                                                     row['outside_chrome']['ratio']),
                  ('outside chrome+fields %.4f' % row['outside_chrome_and_fields']['ratio']) if 'field_cells' in row else '')
            if state['id'] == 'advanced':
                tiles['camera' if entry['id'] != 'background' else 'backgrounds'].append(
                    tile(old, new, f"atlas {entry['id']} / {state['id']}"))
    return results


def atlas_path():
    """The path entry's moving node (the Shared Ocean card) against the SDK path sampler."""
    import runpy
    build = runpy.run_path(str(OLD_SDK / 'native/examples/shared_ocean.py'))['build_scene']
    class Recorder:
        def __init__(self): self.commands = []
        def command(self, c): self.commands.append(c)
    r = Recorder(); build(r)
    commands = list(r.commands); commands.insert(1, dict(op='resize', width=W, height=H))
    travel = next(c for c in commands if c['op'] == 'path-travel')
    captures = json.load(open(OLD_SDK / 'docs/current/images/CAPTURES.json'))['captures']
    times = [0, 1200000, 2500000, 4000000, 8000000, 16000000, 21000000]
    old_rows = []
    with NativeScene(seed=2030, library=LIB) as s:
        for c in commands: s.command(c)
        for t in times:
            s.advance_to(t)
            row = {'timeUs': t, 'old': s.info()['nodes'][0]['position']}
            if t in (0, 1200000):
                cap = next(c for c in captures if c['component'] == 'path' and c['timeUs'] == t)
                row['old_matches_atlas_hash'] = hashlib.sha256(s.render().bytes).hexdigest() == cap['cellSha256']
            old_rows.append(row)
    script = 'path node %r %s %d %s\n' % (float(travel['speed']), travel['mode'], int(travel['closed']),
                                         ' '.join(repr(float(v)) for p in travel['points'] for v in p))
    script += ''.join('time %d\nprint-path\n' % t for t in times)
    out = subprocess.run([SKY, 'poses'], input=script, capture_output=True, text=True, check=True).stdout.split('\n')
    worst = 0.0
    for row, line in zip(old_rows, out):
        sdk = [float(v) for v in line.split()[1:4]]
        row['sdk'] = sdk
        worst = max(worst, max(abs(a - b) for a, b in zip(row['old'], sdk)))
    print('atlas path: %d times, max position error %.2e' % (len(times), worst))
    return {'entry': 'path', 'samples': old_rows, 'max_position_error': worst, 'match': worst <= 2e-6}


if __name__ == '__main__':
    (OUT / 'camera').mkdir(parents=True, exist_ok=True)
    poses = [camera_poses.compare(name, steps) for name, steps in SCENARIOS.items()]
    for p in poses:
        print('pose %-24s times=%d pos=%.2e ang=%.2e %s' % (p['scenario'], p['times'], p['max_position_error'],
                                                            p['max_angle_error_deg'], 'MATCH' if p['match'] else 'DIFF'))
    sky_results, tiles = skies()
    atlas = atlas_frames(tiles)
    path = atlas_path()
    json.dump({'poses': poses, 'skies': sky_results, 'atlas': atlas, 'atlas_path': path},
              open(OUT / 'camera-parity.json', 'w'), indent=1)
    sheet(tiles['backgrounds'], GALLERY / 'backgrounds.png', 3)
    sheet(tiles['camera'], GALLERY / 'camera.png', 2)
