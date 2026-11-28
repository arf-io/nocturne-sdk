"""Compare the 14 old stage component kinds (nocturne-tui-sdk
source-stage-component) with examples/stage-sheet, which mounts stock SDK
components. Every variation the old source distinguishes is enumerated
from native/src/source_stage_components.c: the styles each kind reads
(box and button style % 4, rule % 12 with its vertical form, progress % 3,
cursor % 5 and its glyph override and tint, scatter % 2), the four color
animations, the four states, digit zoom 1-4, value tweens, reveal, and fill
and ink opacity, each at several times where the output moves.

Both sides render the same node on an 80 x 24 solid screen. Cells are
normalized first: the old engine keeps an empty cell as an upper half
block whose foreground equals its background.

The old layout areas (area_geometry.c, ui.c drawStatus) are enumerated
the same way: every border style, padding, opacity, nesting and clipping,
and each status mode at several times. Both atlas entries are replayed
from their recipes (stage: pearl-fleet-original, area: status) and checked
against the atlas capture hashes. The old frame without the stage
components (or without the areas) is the SDK side's backdrop, because the
scene background is another workstream's; everything the components draw
over it is compared cell by cell over the whole frame.

Writes build-parity/stage-parity.json, docs/gallery/parity/stage.png and
docs/gallery/parity/area.png.

Each case runs as one live tree ticked through its times; --fresh builds a
new tree per frame instead.

usage: stage_parity.py [--only SUBSTRING] [--verbose] [--fresh]
"""
import copy, hashlib, json, os, subprocess, sys, tempfile
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OLD_SDK, OUT, GALLERY, REPO
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
SHEET = Path(os.environ.get('STAGE_SHEET', REPO / 'build-stage' / 'stage_sheet'))
LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
W, H, BACKGROUND = 80, 24, 0x101319
TIMES = [0, 130, 470, 980, 1650]


def norm(c):
    g, f, b = c
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)


def cells_of(f):
    return {(i % f.width, i // f.width): norm(tuple(c[:3])) for i, c in enumerate(f.words())}


def solid(s, size):
    s.command({'op': 'resize', 'width': size[0], 'height': size[1]})
    s.command({'op': 'environment', 'style': 'solid', 'background': BACKGROUND, 'stars': 0, 'presentation': 'canvas'})
    s.command({'op': 'prompt', 'active': False})


def old_render(nodes, time_ms, size=(W, H)):
    with NativeScene(library=LIB) as s:
        solid(s, size)
        for i, n in enumerate(nodes):
            if n.get('op'):
                s.command(n)
            else:
                s.command(dict({'op': 'source-stage-component', 'id': i + 1}, **n))
        s.advance_to(time_ms * 1000)
        return cells_of(s.render())


def node_tokens(n):
    if n.get('op') == 'scene':
        out = ['kind=scene']
        config = n['config']
        for k, v in config['values'].items():
            out.append(f's.{k}={int(v)}')
        for k in ('palette', 'starPalette', 'glyphs', 'novaGlyphs'):
            out.append(f's.{k}=' + ','.join(str(int(c)) for c in config[k]))
        if n.get('events'):
            out.append('s.events=' + ';'.join(f"{e['x']}:{e['y']}:{e['atMs']}:{e.get('strength', 1000)}:"
                                              f"{e.get('kind', 0)}:{e.get('id', 0)}" for e in n['events']))
        return out
    if n.get('op') == 'material':
        out = ['kind=material', f"id={n['id']}"]
        enums = {'focusMode': ['none', 'row', 'column', 'radial', 'diagonal-band'],
                 'rotationMode': ['fixed', 'continuous', 'pendulum'], 'gradientWrap': ['loop', 'mirror', 'hard-stops'],
                 'interpolation': ['linear', 'eased'], 'colorMode': ['palette', 'hsv', 'rgb-sine']}
        for k, v in n.get('pattern', {}).items():
            if k in enums:
                v = enums[k].index(v)
            out.append(f'p.{k}=' + (','.join(map(str, v)) if isinstance(v, list) else
                                    str(int(v)) if isinstance(v, bool) else str(v)))
        for k, v in n.get('alpha', {}).items():
            out.append(f'a.{k}={v}')
        if n.get('scope'):
            out.append('scope=1')
        return out
    out = []
    for k, v in n.items():
        if k == 'text':
            out.append('texthex=' + v.encode().hex())
        elif k == 'data':
            out.append('data=' + ','.join(str(int(x)) for x in v))
        else:
            out.append(f'{k}={v}')
    return out


def new_render(nodes, time_ms, size=(W, H), extra=(), backdrop=None):
    with tempfile.TemporaryDirectory() as tmp:
        spec, dump = Path(tmp) / 'nodes.txt', Path(tmp) / 'cells.tsv'
        spec.write_text(''.join(' '.join(node_tokens(n)) + '\n' for n in nodes))
        args = [SHEET, '--size', f'{size[0]}x{size[1]}', '--time', str(time_ms),
                '--background', '%06x' % BACKGROUND, '--nodes', spec, '--dump', dump, *extra]
        if backdrop is not None:
            back = Path(tmp) / 'backdrop.tsv'
            back.write_text(''.join(f'{x}\t{y}\t{g}\t{f}\t{b}\n' for (x, y), (g, f, b) in backdrop.items()))
            args += ['--backdrop', back]
        subprocess.run(args, check=True)
        _, _, cells = compare.load_new(dump)
    return {p: norm(c) for p, c in cells.items()}


def new_frames(nodes, times, size=(W, H), extra=()):
    """One live tree ticked through every time in order, as an application runs it."""
    times = sorted(set(times))
    with tempfile.TemporaryDirectory() as tmp:
        spec, dump = Path(tmp) / 'nodes.txt', Path(tmp) / 'cells.tsv'
        spec.write_text(''.join(' '.join(node_tokens(n)) + '\n' for n in nodes))
        subprocess.run([SHEET, '--size', f'{size[0]}x{size[1]}', '--times', ','.join(map(str, times)),
                        '--background', '%06x' % BACKGROUND, '--nodes', spec, '--dump', dump, *extra], check=True)
        out = {}
        for t in times:
            _, _, cells = compare.load_new(dump if len(times) == 1 else f'{dump}.{t}')
            out[t] = {p: norm(c) for p, c in cells.items()}
    return out


# ---- Areas: old layout areas with their status messages. ----

MODES = ['static', 'horizontal', 'vertical', 'fade', 'pop', 'horizontal-fade', 'vertical-fade']
BORDERS = ['none', 'rounded', 'square', 'double', 'heavy']
LAYOUTS = ['ordered', 'queue', 'direct']
COALESCE = ['none', 'count', 'replace-queued']
AREA_TIMES = [0, 300, 900, 1700, 2600]


def command_node(c):
    """An old area or status command as a Stage Sheet node, field for field."""
    n = {k: v for k, v in c.items() if k not in ('op', 'atMs', 'startTimeUs')}
    n['kind'] = c['op']
    if c['op'] == 'area':
        n['border'] = BORDERS.index(c.get('border', 'rounded'))
        n['layout'] = LAYOUTS.index(c.get('layout', 'ordered'))
        n['hideEmpty'] = int(c.get('hideEmpty', False))
        for k in ('alpha', 'speedX', 'speedY'):
            if k in c:
                n[k] = repr(float(c[k]))
    else:
        n['mode'] = MODES.index(c.get('mode', 'static'))
        n['coalesce'] = COALESCE.index(c.get('coalesce', 'none'))
        n['important'] = int(c.get('important', False))
        n['startMs'] = c.get('startTimeUs', c.get('atMs', 0) * 1000) // 1000
        n['postMs'] = c.get('atMs', 0)
    return n


def area_cases():
    def area(ident, **f):
        return dict({'op': 'area', 'id': ident}, **f)

    def status(ident, area_id, text, mode='static', **f):
        return dict({'op': 'status', 'id': ident, 'area': area_id, 'text': text, 'mode': mode, 'durationMs': 30000}, **f)
    long = 'A message much longer than the area, so that it has to scroll past the border'
    tall = 'first line\nsecond line\nthird line\nfourth line\nfifth line'
    t = AREA_TIMES
    for b in BORDERS:
        for alpha in (.25, .5, 1.0):
            yield f'area/border-{b}/alpha{alpha}', [area(2, x=6, y=3, width=50, height=6, border=b, alpha=alpha),
                                                    status(2, 2, f'{b} border at {alpha}')], t
    for pad in (0, 2, 4):
        yield f'area/padding{pad}', [area(2, x=6, y=3, width=40, height=12, padding=pad, border='double'),
                                     status(2, 2, 'padded text that wraps inside the content box of the area')], t
    yield 'area/material1', [area(2, x=6, y=3, width=40, height=5, material=1, border='heavy'), status(2, 2, 'warm')], t
    yield 'area/material3', [area(2, x=6, y=3, width=40, height=5, material=3, border='square'), status(2, 2, 'cool')], t
    yield 'area/nested-clipped', [area(2, x=8, y=4, width=40, height=12, border='rounded', alpha=.5),
                                  area(3, parent=2, x=22, y=3, width=30, height=5, border='double', alpha=.4, material=3),
                                  area(4, parent=3, x=4, y=2, width=40, height=6, border='heavy', alpha=.3, material=1),
                                  status(2, 2, 'parent'), status(3, 3, 'child, cut by its parent'),
                                  status(4, 4, 'grandchild')], t
    yield 'area/from-bottom', [area(2, x=4, y=-7, width=60, height=5, border='rounded'), status(2, 2, 'anchored to the bottom')], t
    yield 'area/off-screen', [area(2, x=60, y=18, width=40, height=10, border='square'), status(2, 2, 'past the edge')], t
    for mode in MODES:
        text = tall if 'vertical' in mode else long
        yield f'area/mode-{mode}', [area(2, x=6, y=3, width=36, height=6, border='rounded', speedX=9, speedY=2.5, fadeMs=700),
                                    status(2, 2, text, mode, durationMs=2400)], [0, 150, 450, 900, 1600, 2100, 2350, 2500]
    for margin in (0, 1, 2):
        yield f'area/ordered/margin{margin}', [
            area(2, x=4, y=2, width=44, height=12, border='square', margin=margin),
            status(2, 2, 'first message', durationMs=1200), status(3, 2, 'second, scrolling past the edge of its row',
                                                                   'horizontal', durationMs=2000),
            status(4, 2, 'third\nwith two lines', 'fade', durationMs=0),
            status(5, 2, 'late arrival', 'pop', atMs=500)], t
    for gap in (300, 800):
        yield f'area/queue/gap{gap}', [
            area(2, x=4, y=3, width=50, height=5, border='double', layout='queue', gapMs=gap),
            status(2, 2, 'first in the queue', durationMs=600),
            status(3, 2, 'highest priority goes next', durationMs=700, priority=50),
            status(4, 2, 'derived dwell from its length', 'fade', durationMs=None, dwellPerCharacterMs=40,
                   minDurationMs=500, maxDurationMs=3000),
            status(5, 2, 'posted later, still waits', priority=10, atMs=400)], [0, 300, 650, 900, 1300, 1700, 2100, 2600]
    yield 'area/queue/coalesce', [area(2, x=4, y=3, width=50, height=5, layout='queue'),
                                  status(2, 2, 'counted', key='k', coalesce='count', durationMs=900),
                                  status(3, 2, 'counted', key='k', coalesce='count', durationMs=900),
                                  status(4, 2, 'queued, replaced', key='r', coalesce='replace-queued'),
                                  status(5, 2, 'replacement', key='r', coalesce='replace-queued', atMs=200)], t
    yield 'area/direct', [area(2, x=4, y=2, width=50, height=10, border='heavy', alpha=.3, layout='direct', speedX=6),
                          status(2, 2, 'At five, one', x=5, y=1), status(3, 2, 'Lower right', 'fade', x=28, y=5),
                          status(4, 2, 'a direct message that runs past the area edge', 'horizontal', x=12, y=3)], t
    for hide in (False, True):
        yield f'area/hideEmpty-{str(hide).lower()}', [
            area(2, x=4, y=2, width=40, height=5, border='rounded', hideEmpty=hide, alpha=.6),
            area(3, x=4, y=9, width=40, height=5, border='double', hideEmpty=hide, alpha=.6),
            status(2, 2, 'leaves after 800 ms', durationMs=800)], t
    yield 'area/fill-over-stage', [{'kind': 'scatter', 'x': 10, 'y': 4, 'width': 30, 'height': 8,
                                    'data': [100, 300, 400, 800, 700, 200, 900, 700, 0, 1000, 1000, 0, 520, 480]},
                                   {'kind': 'text', 'x': 10, 'y': 7, 'width': 30, 'height': 1, 'text': 'stage text under an area'},
                                   area(2, x=8, y=5, width=36, height=5, border='double', alpha=.6),
                                   status(2, 2, 'over a chart')], t


def area_frame(commands, time_ms, size=(W, H)):
    """The old frame, with each command issued at its atMs, and the same commands as Stage Sheet nodes."""
    with NativeScene(library=LIB) as s:
        solid(s, size)
        for i, c in enumerate(commands):
            c = {k: v for k, v in c.items() if v is not None}
            at = c.pop('atMs', 0)
            if at > time_ms:
                continue
            if at:
                s.advance_to(at * 1000)
            s.command(c if c.get('op') else dict({'op': 'source-stage-component', 'id': i + 1}, **c))
        s.advance_to(time_ms * 1000)
        old = cells_of(s.render())
    nodes = [command_node({k: v for k, v in c.items() if v is not None}) if c.get('op') else c for c in commands]
    return old, nodes


# ---- The source-stage scene background. ----

def scene_cases():
    base = {'stars': 1, 'starDensity': 160, 'novaChance': 900, 'novaCycleMs': 1500, 'novaDurationMs': 1300,
            'rippleSpeed': 4000, 'rippleWidth': 300, 'rippleOpacity': 600, 'rippleRings': 3}
    events = [{'x': 20, 'y': 8, 'atMs': 100, 'strength': 900, 'kind': 0, 'id': 7},
              {'x': 55.5, 'y': 14.25, 'atMs': 600, 'strength': 1000, 'kind': 1, 'id': 3}]
    over = [node('text', text='Over the scene field', width=24, height=1, fgOpacity=750),
            node('line', y=8, width=36, height=6, data=[100, 900, 300, 700, 500], fgOpacity=660)]
    times = [0, 400, 1300, 2700]
    for mode in range(4):
        for pattern in (5, 3, 8, 6):
            yield f'scene/pixel{mode}/pattern{pattern}', dict(base, pixelMode=mode, pattern=pattern), events, over, times
    yield 'scene/quiet', {'stars': 0, 'pixelMode': 1, 'pattern': 0}, [], over, times
    # The scene palette colors colorAnimation 2 and pie slices: every color
    # mode, wrap and easing of the old palette ramp.
    hues = [node('text', text=TEXT, width=24, height=4, colorAnimation=2, hueSpeed=140, hueStep=9),
            node('pie', x=40, y=4, width=28, height=12, data=[3, 5, 2, 4, 1, 6])]
    for label, palette in [('hsv', {'colorMode': 1, 'hueOffset': 40}), ('rgb-sine', {'colorMode': 2}),
                           ('mirror', {'gradientWrap': 1}), ('hard-stops', {'gradientWrap': 2}),
                           ('linear', {'interpolation': 0}), ('one-color', {'paletteCount': 1, 'palette': [0x6a8f9c]})]:
        yield f'scene/palette-{label}', dict({'stars': 0, 'pixelMode': 1}, **palette), [], hues, times
    # Source-stage quantize reduces every colour of the finished frame:
    # 1 to ANSI 16, 2 to the xterm cube, greys and ANSI 16. Over each pixel
    # mode alone, and over a sheet of components (blends, glyph colours,
    # braille, translucent fills) in every pixel mode.
    sheet_nodes = [node('text', text=TEXT, x=1, y=1, width=24, height=4, colorAnimation=2, hueSpeed=140, hueStep=9),
                   node('box', text='Title', x=28, y=1, width=22, height=5, style=1, colorAnimation=1, hueSpeed=90,
                        hueStep=23, bgOpacity=500, bg=0x30406a),
                   node('button', text='Press', x=54, y=1, width=16, height=4, style=2, fgOpacity=800),
                   node('progress', x=1, y=7, width=37, height=3, value=730, colorAnimation=2, hueSpeed=60),
                   node('item', text='Item entry', x=42, y=7, width=24, height=1, state=1, fgOpacity=900),
                   node('rule', x=42, y=9, width=30, height=1, style=3, colorAnimation=1, hueSpeed=90, hueStep=23),
                   node('pie', x=1, y=11, width=22, height=10, data=[3, 5, 2, 4], changedMs=30, durationMs=1400),
                   node('line', x=26, y=11, width=26, height=8, data=[150, 800, 350, 650, 980, 20, 500], fgOpacity=660),
                   node('scatter', x=54, y=11, width=24, height=8, style=1, data=[100, 300, 400, 800, 700, 200, 900, 700]),
                   node('digits', text='42', x=54, y=19, width=12, height=5, zoom=1, colorAnimation=1, hueSpeed=90),
                   node('cursor', x=30, y=21, style=3, width=1, height=1)]
    for q in (1, 2):
        for mode in range(4):
            for pattern in (5, 8):
                yield (f'scene/quantize{q}/pixel{mode}/pattern{pattern}',
                       dict(base, pixelMode=mode, pattern=pattern, quantize=q), events, [], times)
            yield (f'scene/quantize{q}/pixel{mode}/sheet', dict(base, pixelMode=mode, pattern=6, quantize=q),
                   events, sheet_nodes, times)
        yield (f'scene/quantize{q}/hsv', dict(base, pixelMode=1, colorMode=1, hueOffset=40, quantize=q), events,
               sheet_nodes, times)
        yield (f'scene/quantize{q}/rgb-sine', dict(base, pixelMode=2, colorMode=2, quantize=q), events,
               sheet_nodes, times)
    yield 'scene/still', dict(base, pixelMode=1, motion=0), events, [], times
    yield 'scene/origin', dict(base, pixelMode=1, originX=37, originY=-11, seed=99), events, over, times


def scene_frame(values, events, nodes, time_ms, size=(W, H)):
    with NativeScene(library=LIB) as s:
        solid(s, size)
        v = dict(values, width=size[0], height=size[1])
        config = {'values': {k: x for k, x in v.items() if k != 'palette'}}
        if 'palette' in v:
            config['palette'] = v['palette']
        s.command({'op': 'source-stage', 'config': config, 'timeMs': time_ms, 'events': events})
        for i, n in enumerate(nodes):
            s.command(dict({'op': 'source-stage-component', 'id': i + 1}, **n))
        s.advance_to(time_ms * 1000)
        old = cells_of(s.render())
        scene = s.info()['sourceStage']
    return old, [{'op': 'scene', 'config': scene['config'], 'events': events}] + nodes, scene


# ---- Atlas entries, replayed from their recipes. ----

KIND_WORDS = ['kind', 'legacy', 'x', 'y', 'width', 'height', 'state', 'value', 'fromValue', 'changedLo', 'changedHi',
              'durationMs', 'fg', 'bg', 'fgOpacity', 'bgOpacity', 'style', 'textOffset', 'textLength', 'dataOffset',
              'dataLength', 'hueStep', 'hueSpeed', 'hueBase', 'revealMs', 'reserved', 'hueSaturation', 'hueBrightness',
              'colorAnimation', 'glyph', 'zoom']


def without(command, drop):
    if command.get('op') == 'batch':
        kept = [c for c in (without(c, drop) for c in command['commands']) if c]
        return dict(command, commands=kept) if kept else None
    return None if command.get('op') in drop else command


def replay(commands, actions, time_us, drop=()):
    with NativeScene(library=LIB) as s:
        for c in commands:
            c = without(c, drop)
            if c: s.command(c)
        for a in actions:
            if a['timeUs'] <= time_us:
                s.advance_to(a['timeUs'])
                c = without(a['command'], drop)
                if c: s.command(c)
        s.advance_to(time_us)
        f = s.render()
        return f, cells_of(f), s.info()


def capture(component, state):
    atlas = json.load(open(OLD_SDK / 'docs/current/images/CAPTURES.json'))
    return next(c for c in atlas['captures'] if c['component'] == component and c['state'] == state)


def stage_nodes(info):
    out, material = [], 0
    for c in info['sourceStageComponents']:
        n = dict(zip(KIND_WORDS, c['node']))
        material += bool(c['materialId'])
        node = {'kind': c['kind'], 'text': c['text'], 'data': c['data'],
                'changedMs': (n['changedHi'] & 0xffffffff) << 32 | (n['changedLo'] & 0xffffffff)}
        for k in ['x', 'y', 'width', 'height', 'state', 'value', 'fromValue', 'durationMs', 'fg', 'bg', 'fgOpacity',
                  'bgOpacity', 'style', 'hueStep', 'hueSpeed', 'hueBase', 'revealMs', 'hueSaturation', 'hueBrightness',
                  'colorAnimation', 'glyph', 'zoom']:
            node[k] = n[k]
        out.append(node)
    return out, material


# The atlas states, then more of each recipe's timeline (replay only, no capture hash).
STAGE_TIMES = [('default', 0), ('advanced', 1200000), ('recipe', 80000), ('recipe', 560000), ('recipe', 1680000)]
AREA_RECIPE_TIMES = [('default', 0), ('advanced', 1200000), ('recipe', 400000), ('recipe', 2500000), ('recipe', 4000000)]


def atlas_stage():
    recipe = next(r for r in json.load(open(OLD_SDK / 'native/examples/pearl_data_studies.json'))
                  if r['id'] == 'pearl-fleet-original')
    rows, tiles = [], []
    for state, t in STAGE_TIMES:
        cap = capture('stage', state) if state in ('default', 'advanced') else None
        frame, old, info = replay(recipe['commands'], recipe['actions'], t)
        _, back, _ = replay(recipe['commands'], recipe['actions'], t, drop={'source-stage-component'})
        nodes, material = stage_nodes(info)
        # The whole frame is the SDK's: the scene background from its config, then the components.
        nodes = [{'op': 'scene', 'config': info['sourceStage']['config'], 'events': info['sourceStage']['events']}] + nodes
        scene = info['sourceStage']
        values = scene['config']['values']
        clock = scene['timeMs'] if scene['enabled'] and values['motion'] else t // 1000
        base = values['baseColor'] if scene['enabled'] else info['environment']['background']
        palette = ','.join('%06x' % c for c in scene['config']['palette'])
        size = (frame.width, frame.height)
        assert clock == t // 1000, 'the stage clock follows the frame clock in this recipe'
        new = new_render(nodes, clock, size, ['--base', '%06x' % base, '--palette', palette,
                                              '--background', '%06x' % info['environment']['background']])
        sc = score(old, new, [], size)
        touched = sum(old[p] != back[p] for p in old)
        row = {'entry': 'stage', 'state': state, 'timeUs': t, 'stageClockMs': clock,
               'atlas_hash_match': hashlib.sha256(frame.bytes).hexdigest() == cap['cellSha256'] if cap else None,
               'components': len(nodes), 'components_with_material': material, 'cells': sc['cells'],
               'equal': sc['equal'], 'cells_drawn_by_components': touched,
               'differences': [{'x': x, 'y': y, 'old': old[(x, y)], 'new': new[(x, y)]} for x, y in sc['diff'][:20]]}
        rows.append(row); print(json.dumps(row))
        if cap:
            tiles.append(tile(old, new, [{'x': 0, 'y': 0, 'width': size[0], 'height': size[1]}],
                              f'stage atlas / pearl-fleet-original / {state}', size))
    return rows, tiles


def atlas_area():
    recipe = next(r for r in json.load(open(OLD_SDK / 'native/recipes.json')) if r['id'] == 'status')
    size = (160, 52)
    commands = [{'op': 'resize', 'width': size[0], 'height': size[1]}] + recipe['commands']
    rows, tiles = [], []
    for state, t in AREA_RECIPE_TIMES:
        cap = capture('area', state) if state in ('default', 'advanced') else None
        frame, old, info = replay(commands, [], t)
        _, back, _ = replay(commands, [], t, drop={'area', 'status'})
        # The whole frame is the SDK's: the environment, areas and messages,
        # indicators, the prompt and the header, in the old drawing order.
        env = info['environment']
        nodes = [{'kind': 'environment', 'styleName': env['style'], 'stars': env['stars'], 'bg': env['background'],
                  'sampling': env['sampling'], 'starFar': repr(float(env['starFar']))}]
        nodes += [command_node(c) for c in recipe['commands'] if c['op'] in ('area', 'status')]
        nodes += [{'kind': 'indicator', 'x': c['x'], 'y': c['y'], 'text': c['sequence'], 'durationMs': c['stepMs'],
                   'material': c.get('material', 2)} for c in recipe['commands'] if c['op'] == 'indicator']
        nodes += [{'kind': 'prompt'}, {'kind': 'header'}]
        new = new_render(nodes, t // 1000, size, [])
        sc = score(old, new, [], size)
        row = {'entry': 'area', 'state': state, 'timeUs': t,
               'atlas_hash_match': hashlib.sha256(frame.bytes).hexdigest() == cap['cellSha256'] if cap else None,
               'areas': len(nodes), 'cells': sc['cells'], 'equal': sc['equal'],
               'cells_drawn_by_areas': sum(old[p] != back[p] for p in old),
               'differences': [{'x': x, 'y': y, 'old': old[(x, y)], 'new': new[(x, y)]} for x, y in sc['diff'][:20]]}
        rows.append(row); print(json.dumps(row))
        if cap:
            tiles.append(tile(old, new, [{'x': 0, 'y': 0, 'width': size[0], 'height': size[1]}],
                              f'area atlas / status / {state}', size))
    return rows, tiles


def node(kind, **fields):
    base = {'kind': kind, 'x': 8, 'y': 5, 'width': 40, 'height': 10, 'fg': 0x71c2bc}
    base.update(fields)
    return base


TEXT = 'Stage text wraps across the node, a newline\nstarts again'


def cases():
    """Yield (name, nodes, times). Animated cases run at every time in TIMES."""
    anims = [0, 1, 2, 3]
    still = [650]
    for a in anims:
        hue = {'colorAnimation': a, 'hueSpeed': 90, 'hueStep': 23} if a else {}
        t = TIMES if a else still
        yield f'text/anim{a}', [node('text', text=TEXT, width=24, height=4, **hue)], t
        yield f'text/anim{a}/reveal', [node('text', text=TEXT, width=24, height=4, revealMs=35, changedMs=60, **hue)], TIMES
        for st in range(16):
            yield f'box/style{st}/anim{a}', [node('box', text='Title', width=30, height=6, style=st, **hue)], t if st < 4 else still
            yield f'button/style{st}/anim{a}', [node('button', text='Press', width=20, height=5, style=st, **hue)], t if st < 4 else still
        yield f'box/anim{a}/reveal', [node('box', text='Revealed title', width=30, height=6, revealMs=60, **hue)], TIMES
        for st in range(4):
            yield f'item/state{st}/anim{a}', [node('item', text='Item entry', width=30, height=1, state=st, **hue)], t
        yield f'item/anim{a}/reveal', [node('item', text='Item revealed', width=30, height=1, revealMs=50, changedMs=100, **hue)], TIMES
        for st in range(16):
            yield f'rule/style{st}/anim{a}', [node('rule', width=40, height=1, style=st, **hue)], TIMES
            if st % 12 < 4 or st == 7:
                yield f'rule/vertical/style{st}/anim{a}', [node('rule', width=1, height=12, style=st, **hue)], TIMES
        for st in range(16):
            yield f'progress/style{st}/anim{a}', [node('progress', width=37, height=3, style=st, value=730, **hue)], t if st < 3 else still
        yield f'progress/tween/anim{a}', [node('progress', width=37, height=3, value=910, fromValue=120,
                                                changedMs=50, durationMs=1300, **hue)], TIMES
        yield f'progress/tween-down/style1/anim{a}', [node('progress', width=29, height=1, style=1, value=80, fromValue=990,
                                                           changedMs=0, durationMs=1100, **hue)], TIMES
        yield f'bars/anim{a}', [node('bars', width=40, height=8, data=[150, 800, 350, 650, 1000, 0, 420], **hue)], t
        yield f'bars/tween/anim{a}', [node('bars', width=31, height=7, data=[150, 800, 350, 650, 999], changedMs=40,
                                           durationMs=1200, **hue)], TIMES
        yield f'bars/narrow/anim{a}', [node('bars', width=10, height=5, data=[300, 700, 500, 900, 100, 600, 200], **hue)], t
        for st in range(16):
            yield f'scatter/style{st}/anim{a}', [node('scatter', width=30, height=8, style=st,
                                                      data=[100, 300, 400, 800, 700, 200, 900, 700, 0, 1000, 1000, 0, 520, 480], **hue)], t if st < 2 else still
        yield f'line/anim{a}', [node('line', width=36, height=9, data=[150, 800, 350, 650, 980, 20, 500, 500, 700], **hue)], t
        yield f'line/single/anim{a}', [node('line', width=10, height=3, data=[400], **hue)], still
        yield f'edge/anim{a}', [node('edge', width=36, height=9, data=[100, 100, 900, 300, 500, 900, 100, 700], **hue)], TIMES
        for z in range(1, 5):
            yield f'digits/zoom{z}/anim{a}', [node('digits', text='0123456789-:7', x=1, y=1, width=78, height=21, zoom=z, **hue)], t
        for st in range(4):
            yield f'cursor/style{st}/anim{a}', [node('cursor', style=st, width=1, height=1, **hue)], TIMES
        yield f'cursor/style4/anim{a}', [node('cursor', style=4, width=1, height=1, **hue)], TIMES + [1210]
        yield f'cursor/glyph/anim{a}', [node('cursor', style=2, glyph=0x2726, width=1, height=1, **hue)], TIMES
        yield f'cursor/tint/anim{a}', [node('text', text='under', width=10, height=1),
                                       node('cursor', style=5, x=9, width=1, height=1, **hue)], TIMES
        for k in ('pie', 'donut'):
            if a == 0:
                yield f'{k}', [node(k, width=28, height=12, data=[3, 5, 2, 4])], still
                yield f'{k}/reveal', [node(k, width=28, height=12, data=[3, 5, 0, 2, 4], changedMs=30, durationMs=1400)], TIMES
                yield f'{k}/tall', [node(k, width=11, height=9, data=[1, 1, 1, 1, 2])], still
    # State 3 dims every glyph kind toward the base; opacity and fills.
    for k, extra in [('text', {'text': TEXT, 'width': 24, 'height': 4}), ('box', {'text': 'Dim', 'width': 20, 'height': 5}),
                     ('rule', {'width': 30, 'height': 1}), ('progress', {'value': 500}),
                     ('bars', {'data': [200, 900, 500]}), ('line', {'data': [100, 900, 300]}),
                     ('digits', {'text': '42', 'width': 20, 'height': 6}), ('cursor', {'width': 1, 'height': 1}),
                     ('item', {'text': '1 ATLAS', 'width': 16, 'height': 1}),
                     ('button', {'text': 'Go', 'width': 12, 'height': 3})]:
        yield f'{k}/state3', [node(k, state=3, **extra)], still
        yield f'{k}/state3/anim1', [node(k, state=3, colorAnimation=1, **extra)], TIMES[:4]
        for fga in (640, 0):
            yield f'{k}/fgOpacity{fga}', [node(k, fgOpacity=fga, **extra)], still
        for bga in (1000, 450):
            yield f'{k}/bgOpacity{bga}', [node(k, bgOpacity=bga, bg=0x3a2f4c, **extra)], still
    for k in ('scatter', 'pie', 'donut', 'edge'):
        data = [3, 5, 2, 4] if k in ('pie', 'donut') else [100, 300, 400, 800, 700, 200, 900, 700]
        for fga in (640, 300):
            yield f'{k}/fgOpacity{fga}', [node(k, width=28, height=12, data=data, fgOpacity=fga)], still
        yield f'{k}/bgOpacity450', [node(k, width=28, height=12, data=data, bgOpacity=450, bg=0x3a2f4c)], still
    # Edges of the old arithmetic: substituted glyphs, degenerate and
    # overflowing geometry, clamped data, the hue parameters, and nodes that
    # extend past the screen.
    yield 'text/substituted', [node('text', text='café ☕ ✦ ⠿ ½ → ×', width=24, height=2)], still
    yield 'box/degenerate', [node('box', text='One row', width=20, height=1)], still
    yield 'box/long-title', [node('box', text='A title longer than its box', width=14, height=4)], still
    yield 'button/wide-label', [node('button', text='Wider than the box', width=12, height=4)], still
    yield 'item/long', [node('item', text='An item longer than its row', width=14, height=1)], still
    yield 'item/wrapping', [node('item', text='An item that wraps to a second row', width=14, height=3)], still
    for st in range(5, 10):
        yield f'cursor/style{st}', [node('cursor', style=st, width=1, height=1)], [0, 470]
    yield 'bars/clamped', [node('bars', width=24, height=6, data=[-200, 1400, 500])], still
    yield 'pie/negative', [node('pie', width=28, height=12, data=[3, -5, 2, 4])], still
    yield 'pie/tiny', [node('pie', width=2, height=1, data=[1, 2])], still
    yield 'donut/small', [node('donut', width=6, height=3, data=[1, 2, 3])], still
    yield 'scatter/odd', [node('scatter', width=20, height=6, data=[100, 300, 700, 200, 900])], still
    yield 'edge/single', [node('edge', width=20, height=6, data=[100, 300, 700])], TIMES[:2]
    yield 'edge/unclamped', [node('edge', width=20, height=6, data=[-100, 300, 1100, 600, 500, 900])], TIMES
    for a in (1, 3):
        yield f'text/hue-parameters/anim{a}', [node('text', text=TEXT, width=24, height=4, colorAnimation=a, hueBase=200,
                                                    hueStep=-41, hueSpeed=-300, hueSaturation=380, hueBrightness=560)], TIMES
    yield 'progress/clamped', [node('progress', width=20, height=1, value=1800, fromValue=-400, changedMs=0,
                                    durationMs=900)], TIMES
    yield 'text/offscreen', [node('text', text=TEXT, x=-5, y=-1, width=24, height=4)], still
    yield 'box/offscreen', [node('box', text='Edge', x=70, y=20, width=20, height=8)], still
    yield 'line/offscreen', [node('line', x=-6, y=18, width=30, height=8, data=[100, 900, 300, 700])], still
    # Pattern materials: a node naming material slot N - 1 takes the pattern's
    # color at each screen cell on the frame clock, glyphs, dots and fills alike.
    palettes = [[0x2e1a47, 0x6a2c70, 0xb83b5e, 0xf08a5d, 0xf9ed69], [0x0b3c5d, 0x328cc1, 0xd9b310, 0x1d2731]]
    kinds = ['solid', 'linear', 'diagonal', 'wave', 'rotating-linear', 'plasma', 'concentric', 'moire', 'aurora',
             'interference', 'chevrons', 'diamond']
    for i, pattern in enumerate(kinds):
        material = {'op': 'material', 'id': 3, 'pattern': {
            'kind': pattern, 'periodMs': 1800 + 300 * i, 'brightnessMilli': 1000, 'saturationMilli': 900,
            'palette': palettes[i % 2], 'baseRgb': 0x101319, 'gradientWrap': ['loop', 'mirror', 'hard-stops'][i % 3],
            'focusMode': ['none', 'row', 'column', 'radial', 'diagonal-band'][i % 5],
            'rotationMode': ['fixed', 'continuous', 'pendulum'][i % 3], 'reverse': bool(i % 2)}}
        for k, extra in [('text', {'text': TEXT, 'width': 24, 'height': 4}), ('box', {'text': 'Patterned', 'width': 26, 'height': 5}),
                         ('progress', {'value': 640, 'style': i % 3}), ('bars', {'data': [200, 900, 500, 750]}),
                         ('line', {'data': [100, 900, 300, 700, 500]}), ('scatter', {'data': [100, 300, 400, 800, 700, 200], 'style': 1}),
                         ('pie', {'data': [3, 5, 2, 4], 'width': 28, 'height': 12}), ('donut', {'data': [3, 5, 2, 4], 'width': 28, 'height': 12}),
                         ('digits', {'text': '42-7', 'width': 20, 'height': 5}), ('cursor', {'width': 1, 'height': 1, 'style': i % 5})]:
            yield f'material/{pattern}/{k}', [material, node(k, materialId=4, **extra)], [0, 470, 980, 1650]
        yield f'material/{pattern}/fill', [material, node('box', text='', width=26, height=5, materialId=4,
                                                         bgOpacity=600, bg=0x3a2f4c)], [0, 470, 980, 1650]
    yield 'material/slot-without-pattern', [node('text', text=TEXT, width=24, height=4, materialId=2, colorAnimation=2)], TIMES
    # Material alpha: every opacity a node writes scales by its material's
    # alpha track, with or without a pattern, stepping per node id when scoped.
    tracks = {'loop': {'initial': .2, 'rate': .7, 'min': 0, 'max': 1, 'periodMs': 900, 'boundary': 'loop'},
              'reverse': {'initial': .1, 'rate': 1.3, 'min': .05, 'max': .95, 'periodMs': 1000, 'boundary': 'reverse',
                          'easing': 'smooth'},
              'ease-in': {'initial': 0, 'rate': .5, 'min': 0, 'max': 1, 'periodMs': 1000, 'easing': 'ease-in'},
              'random': {'initial': 0, 'rate': 3, 'min': .1, 'max': .9, 'boundary': 'random', 'seed': 77},
              'smooth-random': {'initial': 0, 'rate': 2.5, 'min': 0, 'max': 1, 'boundary': 'smooth-random', 'seed': 5}}
    shapes = [('text', {'text': TEXT, 'width': 24, 'height': 4}),
              ('box', {'text': 'Faded', 'width': 26, 'height': 5, 'bgOpacity': 700, 'bg': 0x3a2f4c}),
              ('line', {'data': [100, 900, 300, 700, 500]}), ('pie', {'data': [3, 5, 2, 4], 'width': 28, 'height': 12})]
    for name, track in tracks.items():
        for k, extra in shapes:
            yield f'material/alpha-{name}/{k}', [{'op': 'material', 'id': 5, 'alpha': track},
                                                 node(k, materialId=6, **extra)], [0, 350, 800, 1400]
    pattern = {'kind': 'wave', 'periodMs': 2000, 'brightnessMilli': 1000, 'saturationMilli': 900,
               'palette': palettes[0], 'baseRgb': 0x101319}
    yield 'material/alpha-with-pattern', [{'op': 'material', 'id': 5, 'alpha': tracks['loop'], 'pattern': pattern},
                                          node('text', text=TEXT, width=24, height=4, materialId=6)], [0, 350, 800, 1400]
    yield 'material/alpha-scoped', [{'op': 'material', 'id': 5, 'scope': 'characters',
                                     'alpha': {'initial': .2, 'step': .15, 'min': 0, 'max': 1, 'boundary': 'loop'}},
                                    node('text', id=3, text='node three', width=24, height=1, materialId=6),
                                    node('text', id=9, y=7, text='node nine', width=24, height=1, materialId=6)], [0, 800]
    yield 'material/alpha-cursor-tint', [{'op': 'material', 'id': 5, 'alpha': tracks['loop']},
                                         node('text', text='under', width=10, height=1),
                                         node('cursor', style=5, x=9, width=1, height=1, materialId=6)], [0, 350, 800, 1400]
    # Overlap: later nodes join braille dots and fade the glyphs beneath.
    yield 'overlap/line-over-scatter', [node('scatter', width=30, height=8, data=[100, 300, 400, 800, 700, 200]),
                                        node('line', width=30, height=8, data=[100, 900, 300, 700], fg=0xe0a060)], TIMES[:4]
    yield 'overlap/fill-over-text', [node('text', text=TEXT, width=24, height=4),
                                     node('box', text='', width=16, height=3, bgOpacity=450, bg=0x3a2f4c)], still
    yield 'overlap/text-over-fill', [node('box', text='', width=26, height=5, bgOpacity=600, bg=0x3a2f4c),
                                     node('text', text='Over a translucent fill', width=24, height=1, fgOpacity=700)], still


def score(old, new, nodes, size=(W, H)):
    rect = set()
    for n in (n for n in nodes if not n.get('op')):
        for y in range(n['y'], n['y'] + n['height']):
            for x in range(n['x'], n['x'] + n['width']):
                if 0 <= x < size[0] and 0 <= y < size[1]:
                    rect.add((x, y))
    cells = [(x, y) for y in range(size[1]) for x in range(size[0])]
    diff = [p for p in cells if old[p] != new[p]]
    return {'cells': len(cells), 'equal': len(cells) - len(diff), 'rect': len(rect),
            'rect_equal': sum(old[p] == new[p] for p in rect), 'diff': diff}


def tile(old, new, nodes, label, size=(W, H)):
    nodes = [n for n in nodes if not n.get('op')]
    x0 = max(0, min(n['x'] for n in nodes) - 1); y0 = max(0, min(n['y'] for n in nodes) - 1)
    x1 = min(size[0], max(n['x'] + n['width'] for n in nodes) + 1)
    y1 = min(size[1], max(n['y'] + n['height'] for n in nodes) + 1)
    crop = lambda cells: {(x - x0, y - y0): c for (x, y), c in cells.items() if x0 <= x < x1 and y0 <= y < y1}
    a = compare.draw(crop(old), x1 - x0, y1 - y0, f'old / {label}')
    b = compare.draw(crop(new), x1 - x0, y1 - y0, 'SDK')
    out = Image.new('RGB', (a.width + b.width + 6, a.height), '#1b2433')
    out.paste(a, (0, 0)); out.paste(b, (a.width + 6, 0))
    return out


SHOW = ['text/anim1/reveal', 'text/anim3', 'box/style0/anim1', 'box/style2/anim3', 'button/style3/anim1',
        'item/state0/anim1', 'item/state2/anim3', 'item/state3/anim0', 'rule/style3/anim1', 'rule/style8/anim2',
        'rule/vertical/style2/anim1', 'progress/style0/anim1', 'progress/tween/anim3', 'progress/style2/anim0',
        'bars/tween/anim1', 'bars/narrow/anim3', 'pie/reveal', 'donut/reveal', 'scatter/style1/anim1', 'line/anim1',
        'edge/anim3', 'digits/zoom1/anim1', 'digits/zoom2/anim3', 'cursor/style4/anim1', 'cursor/tint/anim1',
        'text/bgOpacity450', 'overlap/line-over-scatter', 'overlap/text-over-fill', 'box/offscreen', 'text/substituted']


def sheet(tiles, columns=3):
    tw = max(t.width for t in tiles); th = max(t.height for t in tiles)
    rows = (len(tiles) + columns - 1) // columns
    img = Image.new('RGB', (columns * (tw + 10) + 10, rows * (th + 10) + 10), '#0b0f16')
    for i, t in enumerate(tiles):
        img.paste(t, (10 + (i % columns) * (tw + 10), 10 + (i // columns) * (th + 10)))
    return img


def save(parts, path):
    width = max(p.width for p in parts)
    img = Image.new('RGB', (width, sum(p.height for p in parts)), '#0b0f16')
    y = 0
    for p in parts:
        img.paste(p, (0, y)); y += p.height
    path.parent.mkdir(parents=True, exist_ok=True)
    img.save(path, optimize=True)
    print(path, img.size)


def frame_row(name, t, old, new, nodes, size=(W, H)):
    s = score(old, new, nodes, size)
    row = {'case': name, 'timeMs': t, 'cells': s['cells'], 'equal': s['equal'],
           'rect_cells': s['rect'], 'rect_equal': s['rect_equal']}
    if s['diff']:
        row['first_differences'] = [{'x': x, 'y': y, 'old': old[(x, y)], 'new': new[(x, y)]} for x, y in s['diff'][:6]]
    return row


def summarize(rows):
    return {'frames': len(rows), 'frames_exact': sum(r['equal'] == r['cells'] for r in rows),
            'cells': sum(r['cells'] for r in rows), 'cells_equal': sum(r['equal'] for r in rows),
            'cases': len({r['case'] for r in rows})}


def main():
    only = sys.argv[sys.argv.index('--only') + 1] if '--only' in sys.argv else None
    verbose = '--verbose' in sys.argv
    kinds, areas, kind_tiles, area_tiles = [], [], [], []
    fresh = '--fresh' in sys.argv
    for name, nodes, times in cases():
        if only and only not in name:
            continue
        live = None if fresh else new_frames(nodes, times)
        for t in times:
            old, new = old_render(nodes, t), new_render(nodes, t) if fresh else live[t]
            row = frame_row(name, t, old, new, nodes)
            kinds.append(row)
            if verbose or 'first_differences' in row:
                print(json.dumps(row))
            if name in SHOW and t == times[len(times) // 2]:
                kind_tiles.append(tile(old, new, nodes, f'{name} @ {t} ms'))
    for name, commands, times in area_cases():
        if only and only not in name:
            continue
        frames = [(t, *area_frame(commands, t)) for t in times]
        live = None if fresh else new_frames(frames[0][2], times)
        for t, old, nodes in frames:
            new = new_render(nodes, t) if fresh else live[t]
            rect = [{'x': max(0, n['x']), 'y': n['y'] + H if n['y'] < 0 else n['y'],
                     'width': min(n['width'], W - max(0, n['x'])), 'height': n['height']}
                    for n in nodes if n['kind'] != 'status' and not n.get('parent')]
            row = frame_row(name, t, old, new, rect)
            areas.append(row)
            if verbose or 'first_differences' in row:
                print(json.dumps(row))
            if t == times[len(times) // 2]:
                area_tiles.append(tile(old, new, rect, f'{name} @ {t} ms'))
    scenes, scene_tiles = [], []
    for name, values, events, over, times in scene_cases():
        if only and only not in name:
            continue
        frames = [(t, *scene_frame(values, events, over, t)) for t in times]
        palette = ','.join('%06x' % c for c in frames[0][3]['config']['palette'])
        base = '%06x' % frames[0][3]['config']['values']['baseColor']
        live = new_frames(frames[0][2], times, extra=['--palette', palette, '--base', base])
        for t, old, nodes, _ in frames:
            row = frame_row(name, t, old, live[t], over)
            scenes.append(row)
            if verbose or 'first_differences' in row:
                print(json.dumps(row))
            if t == times[len(times) // 2] and name.endswith(('pattern5', 'pattern8', 'quiet', 'origin')):
                scene_tiles.append(tile(old, live[t], [{'x': 0, 'y': 0, 'width': W, 'height': H}], f'{name} @ {t} ms'))
    atlas, stage_atlas, area_atlas = [], [], []
    if not only or 'atlas' in only:
        rows, stage_atlas = atlas_stage()
        atlas += rows
        rows, area_atlas = atlas_area()
        atlas += rows
    summary = {'kinds': summarize(kinds), 'areas': summarize(areas), 'scenes': summarize(scenes),
               'atlas': [{k: r[k] for k in ('entry', 'state', 'atlas_hash_match', 'cells', 'equal')} for r in atlas]}
    print(json.dumps(summary))
    OUT.mkdir(parents=True, exist_ok=True)
    if not only:
        json.dump({'summary': summary, 'kinds': kinds, 'areas': areas, 'scenes': scenes, 'atlas': atlas},
                  open(OUT / 'stage-parity.json', 'w'), indent=1)
        save(stage_atlas + [sheet(scene_tiles, 2), sheet(kind_tiles)], GALLERY / 'stage.png')
        save(area_atlas + [sheet(area_tiles, 2)], GALLERY / 'area.png')
    else:
        parts = stage_atlas + area_atlas + ([sheet(scene_tiles, 2)] if scene_tiles else []) + \
                ([sheet(kind_tiles[:30])] if kind_tiles else []) + \
                ([sheet(area_tiles[:30], 2)] if area_tiles else [])
        if parts:
            save(parts, OUT / 'stage-only.png')


if __name__ == '__main__':
    main()
