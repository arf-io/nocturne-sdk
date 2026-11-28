"""Compare the 28 weather identities and 4 surface fields of nocturne-tui-sdk
with examples/weather-catalog, plus the atlas states.

Times: each item's painted span (the first and last 50 ms step at which the
old engine paints anything outside the chrome rows, cached in
build-parity/weather/spans.json) is sampled at six evenly spaced times,
then once more at 8 s, past every lifetime, as a tail check.

The example draws the whole frame: the study environment (solid
background and default starfield) through the SDK backdrop into a layer
raster, simulated weather into the same raster, the source painters on the
resolved cells and the header bar and prompt through SDK components. The
old study rendered without its emitter, field and style (the backdrop) is
used only to classify cells. Each frame is scored as
  full    every cell equal (glyph scalar, fg RGB, bg RGB, after mapping the
          old engine's empty U+2580 with fg == bg to a space)
  weather equal cells among those either side changed from the backdrop,
          outside the status and prompt rows
  chrome  differing cells of the status and prompt rows, each recorded
and frames where neither side paints anything are flagged empty.
Writes build-parity/weather-parity.json and contact sheets
docs/gallery/parity/weather.png, fields.png, electrical.png, weather-atlas.png
and weather-floor-tiles.png (old left, SDK right).

usage: weather_parity.py [identity ...] [--no-sheet]
"""
import json, os, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import compare, old_weather
from paths import OUT, GALLERY, REPO
from PIL import Image

CATALOG = Path(os.environ.get('WEATHER_CATALOG', REPO / 'build-weather' / 'weather_catalog'))
WORK = OUT / 'weather'
# Scored variants of a study: (name, identity, emitter overrides, example arguments, times in us).
# Snowglobe's study flakes live 3 to 4 s and never reach the floor; with
# 15 to 16 s lives they settle between 9.5 and 14 s and stay as deposits.
VARIANTS = [('weather/snowglobe#settle', 'weather/snowglobe', {'lifetimeMinMs': 15000, 'lifetimeMaxMs': 16000},
             ['--lifetime', '15000,16000'], [8000000, 9500000, 10000000, 11000000, 12000000, 14000000, 20000000])]

def base(name):
    return next((v[1] for v in VARIANTS if v[0] == name), name)

ELECTRICAL = ['electrical/fork', 'electrical/ladder', 'electrical/pair', 'electrical/straight', 'electrical/seeded']
# The ladder repeats every 1.5 s; its times fall inside the first, second and third strikes.
EXPLICIT_TIMES = {'electrical/ladder': [250000, 450000, 650000, 900000, 1950000, 3800000, 8000000]}

def commands_of(name):
    if name in ELECTRICAL:
        # The study screen and camera, with the example's arcs as old commands.
        scene = [c for c in old_weather.study('weather/silver-squall') if c['op'] != 'emitter']
        arcs = subprocess.run([CATALOG, name, '--commands'], capture_output=True, text=True, check=True).stdout
        return scene + [json.loads(line) for line in arcs.splitlines()]
    variant = next((v for v in VARIANTS if v[0] == name), None)
    commands = old_weather.study(base(name))
    if not variant: return commands
    return [dict(c, **variant[2]) if c['op'] == 'emitter' else c for c in commands]

def extra_args(name):
    return next((v[3] for v in VARIANTS if v[0] == name), [])
BACKGROUND = 0x111018   # the study environment's solid background

def norm(c):
    g, f, b = c
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)

def cells_of(frame):
    w = frame['width']
    return {(i % w, i // w): tuple(c) for i, c in enumerate(frame['cells'])}

def load_tsv(path):
    out = {}
    for line in open(path):
        x, y, g, f, b = map(int, line.split()); out[(x, y)] = (g, f, b)
    return out

def old_frames(identity, t):
    stem = identity.replace('/', '-').replace('#', '-') + f'-{t}'
    old_path, back_path = WORK / f'old-{stem}.json', WORK / f'backdrop-{stem}.tsv'
    if not old_path.exists() or not back_path.exists():
        commands = commands_of(identity)
        json.dump(old_weather.render(commands, t), open(old_path, 'w'))
        old_weather.write_tsv(old_weather.render(old_weather.backdrop_commands(commands), t), back_path)
    return json.load(open(old_path)), back_path

def score(identity, t):
    old, back_path = old_frames(identity, t)
    stem = identity.replace('/', '-').replace('#', '-') + f'-{t}'
    new_path = WORK / f'new-{stem}.tsv'
    subprocess.run([CATALOG, base(identity), *extra_args(identity), '--time', str(t / 1e6), '--size', f"{old['width']}x{old['height']}",
                    '--dump', new_path], check=True)
    O, N, B = cells_of(old), load_tsv(new_path), load_tsv(back_path)
    ui_rows = {y for (x, y), c in B.items() if c[2] != BACKGROUND}
    total = full = 0; changed = []; worst = []; ui = []
    for p in sorted(O, key=lambda q: (q[1], q[0])):
        total += 1
        a, b = norm(O[p]), norm(N[p])
        full += a == b
        if p[1] in ui_rows:
            if a != b: ui.append({'cell': p, 'old': O[p], 'new': N[p]})
            continue
        if O[p] != B[p] or N[p] != B[p]:
            changed.append(p)
            if a != b and len(worst) < 6: worst.append({'cell': p, 'old': O[p], 'new': N[p]})
    equal = sum(norm(O[p]) == norm(N[p]) for p in changed)
    old_ink = sum(O[p] != B[p] for p in O); new_ink = sum(N[p] != B[p] for p in N)
    return {'identity': identity, 'timeUs': t, 'cells': total, 'full_equal': full, 'ui_rows': sorted(ui_rows),
            'ui_differing': len(ui), 'ui_cells': ui,
            'weather_cells': len(changed), 'weather_equal': equal, 'old_painted': old_ink,
            'new_painted': new_ink, 'empty': not changed, 'mismatches': worst}, O, N

SIMULATED = {'weather/silver-squall', 'weather/snowglobe', 'weather/snowglobe#settle'}

def particle_states(identity, t):
    """Simulated identities: every live particle's Q16 position, velocity,
    phase, birth step and life, old (NativeScene.particles) against the
    example's stepped SDK emitter (--particles)."""
    from nocturne_native import NativeScene
    with NativeScene(library=old_weather.LIB) as s:
        for command in commands_of(identity):
            s.command(command)
        s.advance_to(t)
        old = {r[0]: (r[2],) + tuple(r[3:9]) + (r[9], r[11]) for r in s.particles()}
        deposited = s.info()['particles']['deposited']
    path = WORK / f"states-{identity.replace('/', '-').replace('#', '-')}-{t}.tsv"
    subprocess.run([CATALOG, base(identity), *extra_args(identity), '--time', str(t / 1e6), '--particles', path, '--dump', os.devnull], check=True)
    new = {}
    for line in open(path):
        r = tuple(map(int, line.split())); new[r[0]] = (r[1],) + r[2:8] + (r[8], r[9])
    return {'old': len(old), 'new': len(new), 'identical': sum(old[k] == new.get(k) for k in old),
            'old_deposited': deposited}

ATLAS_BLOCKERS = {
    'emitter': '', 'field': '', 'floor': '',
    'electrical': 'its recipe is a fixture generator excluded from the public tree (PUBLIC-TREE-REPORT.json)'}

ATLAS_SCENES = {'floor': 'atlas/floor', 'field': 'atlas/field', 'emitter': 'atlas/emitter'}
# The same recipes replayed past the atlas times: the autumn leaves tumbling and settling, from 17 s past
# the floor's 100 individual deposits into merged tiles (all 180 are down by 30 s), the fields expanding.
ATLAS_EXTRA = {'emitter': [3000000, 5000000, 8000000, 12000000, 15000000, 17000000, 20000000, 30000000],
               'field': [3000000, 5000000], 'floor': [5000000, 15000000, 20000000, 30000000]}
# Autumn with an aggregate-reemit (old op) at a time: (at us, tile index, count, velocity, scored times).
# At 17.5 s births are still running, so every later birth's identity, and ink, shifts by one; at 25 s a
# whole three-leaf tile is released and its slot freed.
ATLAS_REEMIT = {'emitter': [(17500000, 0, 1, [0, 3, 0], [18000000, 20000000, 30000000]),
                            (25000000, 2, 3, [1.5, 4, -0.5], [26000000, 35000000])]}

ATLAS_TILES = []
# The floor's merged tiles, sheeted on their own.
FLOOR_TILE_STATES = {'replay-17000ms', 'replay-20000ms', 'replay-30000ms', 'reemit-17500ms-tile0x1-20000ms',
                     'reemit-25000ms-tile2x3-26000ms', 'reemit-25000ms-tile2x3-35000ms'}
FLOOR_TILES = []

def atlas():
    """Replay each atlas state at the capture size, check its cell hash, and
    compare it with the example's scene of the same name over the whole frame."""
    import hashlib
    from nocturne_native import NativeScene
    rows = []
    for component in ATLAS_BLOCKERS:
        states = old_weather.atlas_recipe(component)
        if states[0]['commands']:
            states = states + [dict(states[0], state=f'replay-{t // 1000}ms', timeUs=t, atlasCellSha256=None)
                               for t in ATLAS_EXTRA.get(component, [])]
            states = states + [dict(states[0], state=f'reemit-{at // 1000}ms-tile{tile}x{count}-{t // 1000}ms',
                                    timeUs=t, atlasCellSha256=None, reemit=(at, tile, count, velocity))
                               for at, tile, count, velocity, ts in ATLAS_REEMIT.get(component, []) for t in ts]
        for state in states:
            row = {'component': component, 'state': state['state'], 'timeUs': state['timeUs'], 'recipe': state['recipe']}
            if not state['commands']:
                row.update(old_matches_capture_hash=None, sdk='not compared: ' + ATLAS_BLOCKERS[component])
                rows.append(row); print(json.dumps(row)); continue
            with NativeScene(seed=2030, library=old_weather.LIB) as s:
                s.command({'op': 'resize', 'width': 160, 'height': 52})
                for command in state['commands']:
                    s.command(command)
                if state['timeUs']:
                    s.command({'op': 'pause', 'paused': False})
                reemit = state.get('reemit')
                if reemit:
                    s.advance_to(reemit[0])
                    assert s.command({'op': 'aggregate-reemit', 'tileIndex': reemit[1], 'count': reemit[2],
                                      'velocity': reemit[3]}) == 0
                s.advance_to(state['timeUs'])
                frame = s.render()
                old_particles = {r[0]: (r[2],) + tuple(r[3:9]) + (r[9], r[11]) for r in s.particles()}
                info = s.info_complete()
                old_floor = {'deposits': len(info['deposits']), 'tiles': len(info['aggregateMaterials']),
                             'merged': sum(a['count'] for a in info['aggregateMaterials'])}
                row['old_matches_capture_hash'] = (hashlib.sha256(frame.bytes).hexdigest() == state['atlasCellSha256']
                                                   if state['atlasCellSha256'] else None)
                O = {(i % frame.width, i // frame.width): tuple(c[:3]) for i, c in enumerate(frame.words())}
            name = ATLAS_SCENES.get(component)
            if not name:
                row['sdk'] = 'not compared: ' + ATLAS_BLOCKERS[component]
                rows.append(row); print(json.dumps(row)); continue
            path = WORK / f"atlas-{component}-{state['state']}.tsv"
            states_path = WORK / f"atlas-{component}-{state['state']}-particles.tsv"
            extra = ['--reemit', f"{reemit[0] / 1000:g}:{reemit[1]}:{reemit[2]}:{','.join(f'{v:g}' for v in reemit[3])}"] if reemit else []
            simulated = component == 'emitter'
            subprocess.run([CATALOG, name, '--time', str(state['timeUs'] / 1e6), '--dump', path, *extra,
                            *(['--particles', states_path] if simulated else [])], check=True)
            N = load_tsv(path)
            if simulated:
                new = {}
                for line in open(states_path):
                    r = tuple(map(int, line.split())); new[r[0]] = (r[1],) + r[2:8] + (r[8], r[9])
                row['particles'] = {'old': len(old_particles), 'new': len(new),
                                    'identical': sum(old_particles[k] == new.get(k) for k in old_particles)}
                row['old_floor'] = old_floor
            if not state['state'].startswith(('replay', 'reemit')):
                ATLAS_TILES.append(tile(f"{component} ({state['state']})", state['timeUs'], O, N, 160, 52))
            elif component == 'emitter' and state['state'] in FLOOR_TILE_STATES:
                FLOOR_TILES.append(tile(f"{component} ({state['state']})", state['timeUs'], O, N, 160, 52))
            diff = [{'cell': p, 'old': O[p], 'new': N[p]} for p in sorted(O, key=lambda q: (q[1], q[0]))
                    if norm(O[p]) != norm(N[p])]
            row.update(sdk=name, cells=len(O), full_equal=len(O) - len(diff), mismatches=diff[:12],
                       mismatch_rows=sorted({d['cell'][1] for d in diff}))
            rows.append(row); print(json.dumps({k: v for k, v in row.items() if k not in ('mismatches', 'recipe')}))
    return rows

def painted(identity, t):
    commands = commands_of(identity)
    old, back = old_weather.render(commands, t), old_weather.render(old_weather.backdrop_commands(commands), t)
    w = old['width']
    rows = {i // w for i, c in enumerate(back['cells']) if c[2] != BACKGROUND}
    return any(a != b and i // w not in rows for i, (a, b) in enumerate(zip(old['cells'], back['cells'])))

def times(identity):
    """Six evenly spaced times over the painted span, then the 8 s tail."""
    cache = WORK / 'spans.json'
    spans = json.load(open(cache)) if cache.exists() else {}
    if identity not in spans:
        steps = [t for t in range(50000, 7000001, 50000) if painted(identity, t)]
        spans[identity] = [steps[0], steps[-1]]
        json.dump(spans, open(cache, 'w'), indent=1)
    first, last = spans[identity]
    return [first + (last - first) * k // 5 // 1000 * 1000 for k in range(6)] + [8000000]

def tile(identity, t, O, N, w, h):
    a = compare.draw({p: norm(c) for p, c in O.items()}, w, h, f'old  /  {identity}  {t / 1e6:g} s')
    b = compare.draw({p: norm(c) for p, c in N.items()}, w, h, f'SDK  /  {identity}  {t / 1e6:g} s')
    img = Image.new('RGB', (a.width * 2 + 6, a.height), '#1b2433')
    img.paste(a, (0, 0)); img.paste(b, (a.width + 6, 0))
    return img

def sheet(tiles, path, scale=.5):
    if not tiles: return
    tiles = [t.resize((int(t.width * scale), int(t.height * scale))) for t in tiles]
    tw, th = tiles[0].size; cols = 2
    img = Image.new('RGB', (cols * tw + (cols + 1) * 8, ((len(tiles) + cols - 1) // cols) * (th + 8) + 8), '#0b0f16')
    for i, t in enumerate(tiles):
        img.paste(t, (8 + (i % cols) * (tw + 8), 8 + (i // cols) * (th + 8)))
    GALLERY.mkdir(parents=True, exist_ok=True); img.save(path, optimize=True)
    print(path, img.size)

if __name__ == '__main__':
    WORK.mkdir(parents=True, exist_ok=True)
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    available = subprocess.run([CATALOG, '--list'], capture_output=True, text=True, check=True).stdout.split()
    chosen = [(i, f) for i, f in old_weather.items() + [(v[0], 'ParticleEmitter') for v in VARIANTS] +
              [(e, 'Electrical') for e in ELECTRICAL]
              if (not args or i in args)]
    results, tiles = [], {'weather': [], 'fields': [], 'electrical': []}
    for identity, family in chosen:
        if base(identity) not in available:
            results.append({'identity': identity, 'implemented': False}); print(identity, 'not implemented')
            continue
        chosen_times = (next((v[4] for v in VARIANTS if v[0] == identity), None) or EXPLICIT_TIMES.get(identity)
                        or times(identity))
        for t in chosen_times:
            row, O, N = score(identity, t)
            if identity in SIMULATED: row['particles'] = particle_states(identity, t)
            results.append(row)
            print(f"{identity:34s} {t / 1e6:4g}s full {row['full_equal']}/{row['cells']}"
                  f"  weather {row['weather_equal']}/{row['weather_cells']}  chrome {row['ui_differing']}"
                  f"{'  (empty)' if row['empty'] else ''}"
                  + (f"  particles {row['particles']['identical']}/{row['particles']['old']}" if 'particles' in row else ''))
            if t == chosen_times[2]:
                tiles['fields' if family == 'SurfaceField' else 'electrical' if family == 'Electrical' else 'weather'].append(tile(identity, t, O, N, 100, 40))
    WORK.mkdir(parents=True, exist_ok=True)
    if not args:
        json.dump({'items': results, 'atlas': atlas()}, open(OUT / 'weather-parity.json', 'w'), indent=1)
    if '--no-sheet' not in sys.argv:
        sheet(tiles['weather'], GALLERY / 'weather.png'); sheet(tiles['fields'], GALLERY / 'fields.png')
        sheet(tiles['electrical'], GALLERY / 'electrical.png')
    if not args:
        sheet(ATLAS_TILES, GALLERY / 'weather-atlas.png', .4)
        sheet(FLOOR_TILES, GALLERY / 'weather-floor-tiles.png', .4)
