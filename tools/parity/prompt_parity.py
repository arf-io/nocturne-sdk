"""Compare the old engine's prompt, cursor, typing-weather, status, indicator
and reader states with examples/prompt-catalog, cell by cell, at several
times per scene. Old frames come from the native library replaying the
command scripts in prompt_scenes.py (and the atlas requests); new frames
from the example's --dump. Cells are normalized as in widget_parity.py: the
old engine's empty upper-half block with equal colors is a space.

Writes build-parity/prompt-parity.json, docs/gallery/parity/prompt.png (the
80 x 24 scenes and vim key sequences), prompt-first.png (the 96 x 40
first-prompt surfaces) and prompt-atlas.png (the 160 x 52 atlas recipes),
each tile old left and SDK right. Vim sequences compare state and frame
after every key.

usage: prompt_parity.py [scene ...]
"""
import hashlib, json, os, struct, subprocess, sys
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OLD_SDK, OUT, GALLERY, REPO
from prompt_scenes import SCENES
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene

LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
CATALOG = Path(os.environ.get('PROMPT_CATALOG', REPO / 'build-prompt-catalog' / 'prompt_catalog'))
WORK = OUT / 'prompt'


def norm(c):
    g, f, b = c
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)


def replay(steps, time_us, hide_prompt=False, inspect=None):
    """Render an old scene at time_us. hide_prompt keeps the prompt's rows
    (the old 3D viewport shrinks by them) but stops it drawing: no fill, an
    empty document and no cursor, leaving only its '>' mark. Everything the
    prompt spawned stays, so the frame is the backdrop beneath the prompt."""
    with NativeScene(library=LIB) as s:
        for at, command in sorted(steps, key=lambda step: step[0]):
            if at > time_us:
                break
            s.advance_to(at)
            s.command(command)
        if hide_prompt == 'inactive':
            s.command({'op': 'prompt', 'active': False})
        elif hide_prompt:
            s.command({'op': 'prompt', 'alpha': 0})
            s.command({'op': 'draft', 'text': '', 'emitWeather': False})
            s.command({'op': 'prompt-appearance', 'cursor': {'shape': 'none'}})
        s.advance_to(time_us)
        f = s.render()
        cells = [tuple(c[:3]) for c in f.words()]
        return f.width, f.height, cells, inspect(s) if inspect else None


def weather_events(s):
    """The prompt-appearance typing-weather records in the old snapshot:
    kind, id, x, y, atMs. The native PromptAppearance record is found by its
    weather fields (intensity, lifeMs, speed, paste, eventCount,
    eventSerial), which info() reports and the events follow."""
    w = s.info()['prompt']['appearance']['weather']
    if not w['eventCount']:
        return []
    paste = ['each', 'burst', 'off'].index(w['paste'])
    anchor = struct.pack('<dddIIQ', w['intensity'], w['lifeMs'], w['speed'], paste, w['eventCount'], w['eventSerial'])
    snap = s.snapshot()
    at = snap.find(anchor)
    assert at >= 0 and snap.find(anchor, at + 1) < 0, 'prompt appearance record not unique'
    base = at + len(anchor)
    out = []
    for k in range(w['eventCount']):
        kind, = struct.unpack_from('<I', snap, base + 40 * k)
        ident, x, y, ms = struct.unpack_from('<dddd', snap, base + 40 * k + 8)
        out.append({'kind': kind, 'id': int(ident), 'x': int(x), 'y': int(y), 'atMs': ms})
    return out


def write_cells(path, w, cells):
    with open(path, 'w') as out:
        for i, (g, f, b) in enumerate(cells):
            out.write(f'{i % w}\t{i // w}\t{g}\t{f}\t{b}\n')


def new_frame(name, time_us, backdrop=None, effects=None):
    tsv = WORK / f'new-{name}-{time_us}.tsv'
    command = [str(CATALOG), name, str(time_us), '--dump', str(tsv)]
    if backdrop:
        command += ['--backdrop', str(backdrop)]
    if effects:
        command += ['--effects', str(effects)]
    subprocess.run(command, check=True)
    _, _, cells = compare.load_new(tsv)
    return cells


def old_records(s, kind):
    """(x, y, time_us) of every old effect spawn: silk-tide fields spawned
    by accepted input, then prompt-appearance weather events."""
    fields = [(int(f['x']), int(f['y']), f['atUs']) for f in s.info()['fields']]
    events = [(e['x'], e['y'], int(round(e['atMs'] * 1000))) for e in weather_events(s)]
    return fields + events


def compare_effects(name, spec):
    t = max(spec['times'])
    _, _, _, old = replay(spec['steps'], t, inspect=lambda s: old_records(s, spec['effects']))
    path = WORK / f'effects-{name}.tsv'
    new_frame(name, t, None, path)
    new = []
    for line in open(path):
        serial, kind, at, x, y, text, intensity = line.rstrip('\n').split('\t')
        new.append((int(x), int(y), int(at)))
    first = next((i for i, (a, b) in enumerate(zip(old, new)) if a != b), None)
    return {'old_records': len(old), 'new_records': len(new), 'equal': old == new,
            'first_difference': None if first is None else {'index': first, 'old': old[first], 'new': new[first]},
            'old': old[:8], 'new': new[:8]}


def score(old, new, w, h):
    total = w * h
    equal = 0
    worst = []
    for y in range(h):
        for x in range(w):
            a, b = norm(old[y * w + x]), norm(new[(x, y)])
            if a == b:
                equal += 1
            elif len(worst) < 12:
                worst.append({'x': x, 'y': y, 'old': [a[0], f'{a[1]:06x}', f'{a[2]:06x}'],
                              'new': [b[0], f'{b[1]:06x}', f'{b[2]:06x}']})
    return {'cells': total, 'equal': equal, 'ratio': round(equal / total, 6), 'mismatches': worst}


def tile(old, new, w, h, label):
    o = {(i % w, i // w): norm(c) for i, c in enumerate(old)}
    n = {p: norm(c) for p, c in new.items()}
    a = compare.draw(o, w, h, f'old  /  {label}')
    b = compare.draw(n, w, h, f'SDK  /  {label}')
    img = Image.new('RGB', (a.width * 2 + 6, a.height), '#1b2433')
    img.paste(a, (0, 0)); img.paste(b, (a.width + 6, 0))
    return img


def vim_old(spec):
    """Old states and frames after each key: (state, cells) per step."""
    out = []
    with NativeScene(library=LIB) as s:
        for _, command in spec['steps']:
            s.command(command)
        for key in spec['vim']:
            command = {'op': 'key', 'key': key} if isinstance(key, str) else dict({'op': 'key'}, **key)
            rejected = False
            try:
                s.command(command)
            except ValueError:
                rejected = True
            p = s.info()['prompt']
            if p['mode'] < 2:
                mode = 'closed'
            elif spec['framed']:
                mode = {0: 'normal', 1: 'insert', 3: 'command'}[p['sourceVimState']] if p['vimMode'] == 'normal' else 'insert'
            else:
                mode = p['vimMode']
            state = {'text': p['text'], 'caret': p['caret'], 'anchor': p['anchor'], 'mode': mode,
                     'line': p['sourceCommand'] if spec['framed'] else '',
                     'message': p['sourceMessage'] if spec['framed'] else '', 'rejected': rejected}
            f = s.render()
            out.append((state, [tuple(c[:3]) for c in f.words()], f.width, f.height))
    return out


def vim_new(name, spec):
    directory = WORK / f'trace-{name}'
    directory.mkdir(parents=True, exist_ok=True)
    keys = directory / 'keys.txt'
    with open(keys, 'w') as f:
        for key in spec['vim']:
            if isinstance(key, str):
                f.write(key + '\n')
            else:
                f.write(key['key'] + '\t' + ('c' if key.get('ctrl') else '') + ('s' if key.get('shift') else '') + '\n')
    subprocess.run([str(CATALOG), name, '0', '--keys', str(keys), '--trace', str(directory)], check=True)
    states = []
    for line in open(directory / 'states.tsv'):
        step, mode, caret, anchor, text, cmd, message, rejected = line.rstrip('\n').split('\t')
        unhex = lambda h: '' if h == '-' else bytes.fromhex(h).decode()
        states.append({'text': unhex(text), 'caret': int(caret), 'anchor': int(anchor),
                       'mode': {'0': 'normal', '1': 'insert', '2': 'command', '9': 'closed'}[mode],
                       'line': unhex(cmd) if spec['framed'] else '', 'message': unhex(message) if spec['framed'] else '',
                       'rejected': rejected == '1'})
    return states, directory


def run_vim(name, spec, tiles):
    old = vim_old(spec)
    states, directory = vim_new(name, spec)
    rows, first_state, first_frame = [], None, None
    for step, ((state, cells, w, h), new_state) in enumerate(zip(old, states)):
        _, _, new = compare.load_new(directory / f'frame-{step}.tsv')
        scored = score(cells, new, w, h)
        same = state == new_state
        if not same and first_state is None:
            first_state = {'step': step, 'key': spec['vim'][step], 'old': state, 'new': new_state}
        if scored['equal'] != scored['cells'] and first_frame is None:
            first_frame = {'step': step, 'key': spec['vim'][step], 'mismatches': scored['mismatches'][:4]}
        rows.append({'scene': name, 'step': step, 'key': spec['vim'][step], 'time_us': 0, 'state_equal': same, **scored})
        if step in (len(old) // 3, len(old) - 1):
            tiles.append(tile(cells, new, w, h, f'{name} after key {step}'))
    exact = sum(r['equal'] == r['cells'] for r in rows)
    print(json.dumps({'scene': name, 'keys': len(rows), 'states_equal': sum(r['state_equal'] for r in rows),
                      'frames_exact': exact, 'first_state_difference': first_state,
                      'first_frame_difference': first_frame}, ensure_ascii=False))
    return rows


def run_scene(name, spec, tiles):
    if spec.get('vim'):
        return run_vim(name, spec, tiles)
    rows = []
    if spec.get('effects'):
        effects = compare_effects(name, spec)
        print(json.dumps({'scene': name, 'effects_equal': effects['equal'], 'old': effects['old_records'],
                          'new': effects['new_records'], 'first_difference': effects['first_difference']}))
    for t in spec['times']:
        w, h, old, s = replay(spec['steps'], t)
        backdrop = None
        if isinstance(spec.get('backdrop'), dict):
            strip = spec['backdrop']['strip']
            _, _, under, _ = replay([st for st in spec['steps'] if st[1]['op'] not in strip], t)
            backdrop = WORK / f'backdrop-{name}-{t}.tsv'
            write_cells(backdrop, w, under)
        elif spec.get('backdrop'):
            _, _, under, _ = replay(spec['steps'], t, hide_prompt=True)
            # The hidden prompt still draws its '>' mark; beneath it lies the
            # cell of a render without the prompt (only stars would move).
            _, _, bare, _ = replay(spec['steps'], t, hide_prompt='inactive')
            for i, c in enumerate(under):
                if i % w == 0 and c[0] == 0x3e:
                    under[i] = bare[i]
            backdrop = WORK / f'backdrop-{name}-{t}.tsv'
            write_cells(backdrop, w, under)
        new = new_frame(name, t, backdrop)
        row = {'scene': name, 'time_us': t, **score(old, new, w, h)}
        if spec.get('effects'):
            row['effects'] = effects
        rows.append(row)
        print(json.dumps({k: row[k] for k in ('scene', 'time_us', 'equal', 'cells', 'ratio')}))
        if t == spec['times'][min(1, len(spec['times']) - 1)]:
            tiles.append(tile(old, new, w, h, f'{name} @ {t // 1000} ms'))
    return rows


def sheet(tiles, path, cols=2):
    tw, th = tiles[0].size
    img = Image.new('RGB', (cols * tw + (cols + 1) * 10, ((len(tiles) + cols - 1) // cols) * (th + 10) + 10), '#0b0f16')
    for i, t in enumerate(tiles):
        img.paste(t, (10 + (i % cols) * (tw + 10), 10 + (i // cols) * (th + 10)))
    img.save(path, optimize=True)


def main(selected):
    WORK.mkdir(parents=True, exist_ok=True)
    results, tiles = [], []
    for name, spec in SCENES.items():
        if selected and name not in selected:
            continue
        results += run_scene(name, spec, tiles)
    if not selected:
        json.dump(results, open(OUT / 'prompt-parity.json', 'w'), indent=1)
        GALLERY.mkdir(parents=True, exist_ok=True)
        sheet([t for t in tiles if t.width < 1400], GALLERY / 'prompt.png')
        sheet([t for t in tiles if 1400 <= t.width < 2000], GALLERY / 'prompt-first.png')
        sheet([t for t in tiles if t.width >= 2000], GALLERY / 'prompt-atlas.png', cols=1)
    exact = sum(r['equal'] == r['cells'] for r in results)
    states = [r for r in results if 'state_equal' in r]
    print(f'{exact}/{len(results)} frames exact' +
          (f'; {sum(r["state_equal"] for r in states)}/{len(states)} vim states equal' if states else ''))


if __name__ == '__main__':
    main(sys.argv[1:])
