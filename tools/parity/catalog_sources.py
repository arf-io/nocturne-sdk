"""The exact old command sequences the catalog proof replays.

Each item is {group, entry, state, timeUs, seed, commands, actions, capture,
source}: commands run in order on a fresh old scene (seed), each action at
its time, then the scene advances to timeUs. `capture` is the atlas
capture's cell hash (docs/current/images/CAPTURES.json) when the item is an
atlas state; the proof checks the old render against it, so a replay that
is not the sequence the atlas captured is caught.
"""
import json, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK

def _load(path):
    return json.load(open(OLD_SDK / path))

def captures():
    return {(c['component'], c['state']): c for c in _load('docs/current/images/CAPTURES.json')['captures']}

def atlas_inline():
    """Atlas states whose commands the atlas carries itself."""
    caps = captures()
    out = []
    for entry in _load('docs/current/components.json')['components']:
        for state in entry['states']:
            if 'commands' not in state:
                continue
            cap = caps.get((entry['id'], state['id']))
            out.append({'group': 'atlas', 'entry': entry['id'], 'state': state['id'], 'timeUs': state['timeUs'], 'seed': 2030,
                        'commands': state['commands'], 'actions': [], 'capture': cap and cap['cellSha256'],
                        'source': 'components.json'})
    return out

def widget_variations():
    """Widget commands the atlas does not hold, written from the op's fields,
    to show the translation is the old op's and not the atlas's: other
    places, sizes, data, values, modes, borders, padding, reveal, the
    default starfield beneath, and updates of one widget."""
    base = [{'op': 'resize', 'width': 72, 'height': 22}]
    solid = base + [{'op': 'environment', 'style': 'solid', 'background': 0x15161d, 'stars': 0}]
    cases = {
        'text-over-stars': base + [{'op': 'widget', 'id': 3, 'kind': 'text', 'x': 4, 'y': 3, 'width': 30, 'height': 4, 'text': 'Over the stars', 'alpha': .5}],
        'line-six': solid + [{'op': 'widget', 'id': 2, 'kind': 'line', 'x': 2, 'y': 2, 'width': 40, 'height': 8,
                              'data': [.1, .9, .4, .2, .7, .5], 'sampling': 'braille'}],
        'bars-reveal': solid + [{'op': 'widget', 'id': 2, 'kind': 'bars', 'x': 5, 'y': 4, 'width': 36, 'height': 9,
                                 'data': [.3, .6, .9, .2, .5], 'revealMs': 800, 'sampling': 'braille'}],
        'pie-turned': solid + [{'op': 'widget', 'id': 4, 'kind': 'pie', 'x': 10, 'y': 2, 'width': 24, 'height': 10,
                                'data': [1, 2, 3], 'startAngle': 45, 'sweepAngle': 270, 'sampling': 'braille'}],
        'donut-inner': solid + [{'op': 'widget', 'id': 4, 'kind': 'donut', 'x': 10, 'y': 2, 'width': 24, 'height': 10,
                                 'data': [2, 0, 3, 1, 4], 'innerRadius': .4, 'sampling': 'braille'}],
        'digits-five': solid + [{'op': 'widget', 'id': 5, 'kind': 'digits', 'x': 3, 'y': 6, 'width': 20, 'height': 8, 'value': 5,
                                 'max': 100, 'sampling': 'braille'}],
        'scrollbar-half': solid + [{'op': 'widget', 'id': 6, 'kind': 'scrollbar', 'x': 60, 'y': 2, 'width': 1, 'height': 8, 'value': .5}],
        'progress-range': solid + [{'op': 'widget', 'id': 7, 'kind': 'progress', 'x': 2, 'y': 12, 'width': 40, 'height': 3,
                                    'value': 30, 'min': 10, 'max': 60, 'sampling': 'braille'}],
        'rule-mode': solid + [{'op': 'widget', 'id': 8, 'kind': 'rule', 'x': 1, 'y': 15, 'width': 50, 'height': 1, 'mode': 4}],
        'bordered-scatter': solid + [{'op': 'widget', 'id': 9, 'kind': 'scatter', 'x': 2, 'y': 2, 'width': 30, 'height': 10,
                                      'border': 'rounded', 'padding': 1, 'mode': 1, 'data': [.2, .2, .5, .9, .8, .4], 'sampling': 'braille'}],
        'pulse-disabled': solid + [{'op': 'widget', 'id': 10, 'kind': 'button', 'x': 6, 'y': 8, 'width': 20, 'height': 3,
                                    'text': 'Pulse', 'active': True, 'enabled': False}],
        'update-kind': solid + [{'op': 'widget', 'id': 11, 'kind': 'checkbox', 'x': 3, 'y': 3, 'width': 24, 'height': 3, 'text': 'First'},
                                {'op': 'widget', 'id': 11, 'kind': 'radio', 'selected': True, 'text': 'Then a radio', 'y': 5}],
        'cursor-over-stars': base + [{'op': 'widget', 'id': 12, 'kind': 'cursor', 'x': 30, 'y': 9, 'width': 2, 'height': 2}],
        # Components that write their own cells over the default starfield (no solid environment).
        'rule-over-stars': base + [{'op': 'widget', 'id': 13, 'kind': 'rule', 'x': 0, 'y': 1, 'width': 72, 'height': 1, 'mode': 2}],
        'scrollbar-over-stars': base + [{'op': 'widget', 'id': 14, 'kind': 'scrollbar', 'x': 25, 'y': 1, 'width': 1, 'height': 18, 'value': .3}],
        'materials-over-stars': base + [
            {'op': 'material', 'id': 5, 'space': 'hsl', 'channels': {'h': 300, 's': .6, 'l': .62}},
            {'op': 'material', 'id': 6, 'space': 'oklab', 'channels': {'l': .7, 'a': -.1, 'b': .05}},
            {'op': 'widget', 'id': 1, 'kind': 'text', 'x': 2, 'y': 2, 'width': 30, 'height': 3, 'text': 'Material five', 'material': 5, 'alpha': .4},
            {'op': 'widget', 'id': 2, 'kind': 'rule', 'x': 0, 'y': 1, 'width': 72, 'height': 1, 'material': 6},
            {'op': 'widget', 'id': 3, 'kind': 'bars', 'x': 36, 'y': 5, 'width': 30, 'height': 6, 'data': [.3, .6, .9, .2, .5], 'sampling': 'braille', 'material': 5},
            {'op': 'widget', 'id': 4, 'kind': 'button', 'x': 2, 'y': 8, 'width': 20, 'height': 3, 'text': 'Press', 'material': 6, 'border': 'rounded'},
            {'op': 'widget', 'id': 5, 'kind': 'scrollbar', 'x': 25, 'y': 1, 'width': 1, 'height': 18, 'value': .3, 'material': 9}],
        'charts-over-stars': base + [
            {'op': 'widget', 'id': 2, 'kind': 'line', 'x': 2, 'y': 5, 'width': 30, 'height': 6, 'data': [.1, .9, .4, .2, .7, .5], 'sampling': 'braille'},
            {'op': 'widget', 'id': 3, 'kind': 'bars', 'x': 36, 'y': 5, 'width': 30, 'height': 6, 'data': [.3, .6, .9, .2, .5], 'sampling': 'braille'},
            {'op': 'widget', 'id': 4, 'kind': 'pie', 'x': 2, 'y': 12, 'width': 20, 'height': 8, 'data': [1, 2, 3], 'sampling': 'braille'},
            {'op': 'widget', 'id': 6, 'kind': 'progress', 'x': 24, 'y': 12, 'width': 30, 'height': 3, 'value': .6, 'sampling': 'braille'},
            {'op': 'widget', 'id': 7, 'kind': 'digits', 'x': 24, 'y': 15, 'width': 20, 'height': 5, 'value': 42, 'max': 100, 'sampling': 'braille'},
            {'op': 'widget', 'id': 8, 'kind': 'scatter', 'x': 46, 'y': 12, 'width': 22, 'height': 8, 'data': [.2, .2, .5, .9, .8, .4], 'sampling': 'braille'}],
    }
    out = []
    for key, commands in cases.items():
        for t in (0, 420000, 1300000):
            out.append({'group': 'widget-variations', 'entry': key, 'state': 'replay', 'timeUs': t, 'seed': 2030,
                        'commands': commands, 'actions': [], 'capture': None, 'source': 'written from the widget op'})
    return out

class Recorder:
    def __init__(self): self.commands = []
    def command(self, c): self.commands.append(c)

def recipe_book():
    """Every recipe the public old tree has, by id: native/recipes.json, the
    Gallery cases (native/examples/gallery_cases.py) and shared_ocean.py."""
    sys.path.insert(0, str(OLD_SDK / 'native/examples'))
    import gallery_cases, shared_ocean
    book = {c['id']: c for c in gallery_cases.build_cases()}
    book.update({r['id']: r for r in _load('native/recipes.json')})
    r = Recorder(); shared_ocean.build_scene(r)
    book['scenic-shared-ocean-isolated'] = {'id': 'scenic-shared-ocean-isolated', 'commands': r.commands}
    return book

def _variants(recipe, width, height, time_us):
    """How the old Gallery may have replayed a recipe for its capture."""
    size = {'op': 'resize', 'width': width, 'height': height}
    cmds = recipe['commands']
    unpause = [{'op': 'pause', 'paused': False}] if time_us else []
    actions = [a for a in recipe.get('actions', []) if a['timeUs'] <= time_us]
    for name, commands in (('resize first', [size] + cmds), ('resize last', cmds + [size]),
                           ('reset, resize', [{'op': 'reset'}, size] + cmds)):
        for acts in ((actions, ' with actions'), ([], '')) if actions else (([], ''),):
            yield name + (', unpaused' if unpause else '') + acts[1], commands + unpause, acts[0]
        if recipe.get('originalScenic') and time_us:
            # The Gallery plays a landscape continuously: the art clock follows
            # the scene clock and travel the route's 100 mph (old_atlas_scene.py).
            art = {'op': 'scene-art', 'timeMs': time_us // 1000, 'controls': {'travel': time_us / 1e6 * 100 * .44704}}
            yield name + ', unpaused, continuous', commands + unpause, [{'timeUs': time_us, 'command': art}]

_frames = {}
def old_hash(commands, actions, time_us, seed=2030, records=None):
    import hashlib
    sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
    from nocturne_native import NativeScene
    lib = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
    with NativeScene(seed=seed, library=lib) as s:
        try:
            if records: s.set_model_records(records)
            for c in commands: s.command(c)
            for a in actions:
                s.advance_to(a['timeUs']); s.command(a['command'])
            s.advance_to(time_us)
            return hashlib.sha256(s.render().bytes).hexdigest()
        except Exception as e:
            return 'error: ' + str(e)

WITHHELD = {'screen-prompt-marquee-isolated': 'prompt', 'input-workflow-reader-owner-isolated': 'reader',
            'screen-cell-art-background-isolated': 'cell-art', 'scenic-spatial-water-isolated': 'flow',
            'electrical-graphs-connected-leaders-isolated': 'electrical'}

def atlas_recipes():
    """Atlas states the atlas names by recipe: the replay whose old render
    hashes to the capture, or the first candidate with the reason it fails."""
    book = recipe_book()
    out = []
    for cap in _load('docs/current/images/CAPTURES.json')['captures']:
        rid = cap['request'].get('recipeId')
        if not rid or rid in WITHHELD:
            continue
        recipe, t = book[rid], cap['timeUs']
        import base64
        records = base64.b64decode(recipe['modelRecords']) if isinstance(recipe.get('modelRecords'), str) else None
        found = None
        for how, commands, actions in _variants(recipe, cap['width'], cap['height'], t):
            if old_hash(commands, actions, t, records=records) == cap['cellSha256']:
                found = (how, commands, actions)
                break
        how, commands, actions = found or next(_variants(recipe, cap['width'], cap['height'], t))
        out.append({'group': 'atlas', 'entry': cap['component'], 'state': cap['state'], 'timeUs': t, 'seed': 2030,
                    'commands': commands, 'actions': actions, 'capture': cap['cellSha256'], 'modelRecords': recipe.get('modelRecords'),
                    'source': f'recipe {rid} ({how})' if found else f'recipe {rid}: no replay found that hashes to the capture'})
    return out

def withheld():
    """The atlas entries whose recipe the public old tree does not have:
    sequences written from the ops for the same subject, scored against the
    old engine running the same commands (no capture hash applies)."""
    size = {'op': 'resize', 'width': 160, 'height': 52}
    subjects = {
        'prompt': [size, {'op': 'draft', 'text': 'A marquee prompt holds its caret on the last column while the text scrolls past it', 'caret': 79}],
        # The reader: F6 opens the selected window's retained text full screen (commands.c key F6, ui.c drawWindowReader).
        'reader': [size, {'op': 'window', 'id': 1, 'title': 'Field notes', 'width': 30, 'height': 10,
                          'text': '\n'.join(f'Line {i:02d}: the reader pages through retained window text' for i in range(24))},
                   {'op': 'key', 'key': 'F6'}, {'op': 'key', 'key': 'PageDown'}],
        'cell-art': [size, {'op': 'cell-art', 'id': 1, 'x': 10, 'y': 6, 'width': 4, 'height': 2, 'layer': 'background',
                            'cells': [[0x2588, 0x86d5c0, 0x101a26]] * 8}],
        # Spray from a flow's stage collecting on a surface cell (the
        # reconstruction of docs/parity/SIM.md, sim_parity.py flow).
        'flow': simulation_scene('flow')[0],
        # Connected leaders over the floor: a branching tree and a repeating
        # arc, both in the old default material.
        'electrical': [size, {'op': 'floor', 'visible': True, 'alpha': .2},
                       {'op': 'electrical-arc', 'id': 1, 'seed': 7, 'speed': 12, 'holdMs': 1500, 'fadeMs': 400,
                        'points': [{'position': [0, 14, 0], 'parent': -1}, {'position': [-4, 9, 2], 'parent': 0},
                                   {'position': [4, 8, -1], 'parent': 0}, {'position': [-7, 3, 1], 'parent': 1},
                                   {'position': [-2, 2, 3], 'parent': 1}, {'position': [7, 2, 0], 'parent': 2}]},
                       {'op': 'electrical-arc', 'id': 2, 'speed': 20, 'delayMs': 300, 'repeatMs': 2500, 'jitter': .3,
                        'points': [{'position': [10, 10, 0], 'parent': -1}, {'position': [12, 4, 1], 'parent': 0},
                                   {'position': [8, 3, -2], 'parent': 1}]}],
    }
    return [{'group': 'atlas-withheld', 'entry': k, 'state': 'written', 'timeUs': t, 'seed': 2030, 'commands': v, 'actions': [],
             'capture': None, 'source': 'written from the ops (the atlas recipe is not in the public old tree)'}
            for k, v in subjects.items() for t in (0, 1200000)]

def screen_variations():
    """Screen-plane sequences the atlas does not hold, written from the ops
    of the text, material, cell-art, prompt, status and indicator families,
    scored against the old engine running the same commands."""
    size = {'op': 'resize', 'width': 100, 'height': 32}
    solid = [size, {'op': 'environment', 'style': 'solid', 'background': 0x15161d, 'stars': 0}]
    block = [[0x2588, 0x86d5c0, 0x101a26]]
    long_text = 'A source-painted run long enough to wrap at the screen width less ten columns, then clip'
    cases = {
        'art-layers': [size, {'op': 'cell-art', 'id': 1, 'x': 10, 'y': 6, 'width': 4, 'height': 2, 'cells': block * 8},
                       {'op': 'cell-art', 'id': 2, 'x': 12, 'y': 7, 'width': 3, 'height': 1, 'layer': 'overlay', 'alpha': .5,
                        'cells': [[65, 0xff0000, 0x0000ff], [0, 0, 0], [0x2580, 0x00ff00, 0x111111]]},
                       {'op': 'widget', 'id': 1, 'kind': 'text', 'x': 8, 'y': 5, 'width': 20, 'height': 4, 'text': 'under the overlay'},
                       {'op': 'cell-art', 'id': 3, 'x': 0, 'y': 0, 'width': 2, 'height': 1, 'layer': 'overlay', 'alpha': .75,
                        'cells': [[66, 0xffffff, 0], [67, 0xffffff, 0]]},
                       {'op': 'remove-cell-art', 'id': 1},
                       {'op': 'cell-art', 'id': 5, 'x': 11, 'y': 6, 'width': 2, 'height': 1, 'cells': [[0x2588, 0x86d5c0, 0x101a26], [46, 1, 2]]}],
        'prompt-editing': solid + [{'op': 'draft', 'text': 'Write a message', 'caret': 3, 'emitWeather': False},
                                   {'op': 'prompt-appearance', 'cursor': {'shape': 'block', 'color': '#a3cabe', 'colorMode': 'pulse', 'blinkMs': 500}},
                                   {'op': 'input', 'text': 'ab'}, {'op': 'key', 'key': 'Backspace'}, {'op': 'key', 'key': 'ArrowLeft'},
                                   {'op': 'paste', 'text': ' pasted '}, {'op': 'key', 'key': 'e', 'ctrl': True}, {'op': 'key', 'key': '!'}],
        'prompt-fields': [size, {'op': 'draft', 'text': 'Drafted words spawn silk tides', 'caret': 7}, {'op': 'input', 'text': 'xyz'}],
        'prompt-grow': [size, {'op': 'prompt', 'mode': 'grow', 'minRows': 2, 'maxRows': 4, 'alpha': .5},
                        {'op': 'draft', 'text': 'First line of a growing prompt\nsecond line that is long enough to wrap around the '
                                                'hundred column screen width when it keeps on going', 'emitWeather': False}],
        'prompt-inactive': [size, {'op': 'prompt', 'active': False}, {'op': 'widget', 'id': 1, 'kind': 'text', 'x': 2, 'y': 28,
                                                                       'width': 30, 'height': 2, 'text': 'where the prompt was'}],
        'status-recipe-solid': solid + [c for c in _recipe('notifications') if c['op'] != 'environment'],
        'status-lifecycle': solid + [{'op': 'area', 'id': 2, 'x': 4, 'y': 3, 'width': 60, 'height': 6, 'layout': 'queue', 'gapMs': 200},
                                     {'op': 'status', 'id': 7, 'area': 2, 'text': 'First queued', 'durationMs': 400, 'mode': 'fade'},
                                     {'op': 'status', 'id': 8, 'area': 2, 'text': 'Second, higher priority', 'priority': 50, 'durationMs': 0},
                                     {'op': 'status', 'id': 9, 'area': 2, 'text': 'Important', 'important': True, 'durationMs': 0},
                                     {'op': 'ack-status', 'id': 9}, {'op': 'dismiss', 'id': 7}, {'op': 'purge-status', 'id': 7},
                                     {'op': 'status', 'text': 'On the bottom row', 'mode': 'horizontal'}],
        'indicator-in-area': solid + [{'op': 'area', 'id': 3, 'x': 20, 'y': 10, 'width': 30, 'height': 5, 'border': 'heavy'},
                                      {'op': 'indicator', 'id': 1, 'area': 3, 'x': 2, 'y': 2, 'sequence': '\u25d0\u25d3\u25d1\u25d2', 'stepMs': 150},
                                      {'op': 'indicator', 'id': 2, 'area': 3, 'x': 40, 'y': 2, 'sequence': 'xy'},
                                      {'op': 'indicator', 'id': 3, 'x': 5, 'y': 20, 'stepMs': 70}],
        'text-canonical-material': [size, {'op': 'material', 'id': 6, 'space': 'hsl', 'channels': {'h': {'initial': 30, 'rate': 40, 'max': 360, 'boundary': 'loop'}, 's': .6, 'l': .62}},
                                    {'op': 'text', 'id': 1, 'text': 'Canonical ink from a moving material', 'x': 6, 'y': 10, 'width': 40,
                                     'effect': 'text/glyph-rain', 'material': 6, 'hueSpread': 7, 'durationMs': 900}],
        'text-source-gradient': [size, {'op': 'material', 'id': 7, 'gradient': [[.7, .1, 30], [.8, .12, 200]], 'index': {'initial': 0, 'rate': .2, 'boundary': 'loop'},
                                        'scope': 'characters', 'spacing': .1},
                                 {'op': 'text', 'id': 1, 'text': 'Source paint through a gradient', 'x': 6, 'y': 10, 'width': 60,
                                  'effect': 'text/prism-weave', 'phaseModel': 'source-paint', 'material': 7}],
        'text-glyph-fall-source': [size, {'op': 'text', 'id': 1, 'text': 'Falling in the source phase', 'x': 10, 'y': 8, 'width': 60,
                                          'effect': 'text/glyph-fall', 'phaseModel': 'source', 'phase': 'hide'}],
        'resize-after': [size, {'op': 'text', 'id': 1, 'text': long_text, 'x': 4, 'y': 9, 'width': 90, 'effect': 'text/comet-stitch',
                                'phaseModel': 'source-paint'},
                         {'op': 'status', 'text': 'bottom row message'}, {'op': 'draft', 'text': 'drafted words', 'emitWeather': False},
                         {'op': 'resize', 'width': 70, 'height': 30}],
    }
    return [{'group': 'screen-variations', 'entry': k, 'state': 'replay', 'timeUs': t, 'seed': 2030, 'commands': v, 'actions': [],
             'capture': None, 'source': 'written from the screen-plane ops'} for k, v in cases.items() for t in (0, 600000, 1400000)]

def _recipe(rid):
    return [r for r in _load('native/recipes.json') if r['id'] == rid][0]['commands']

EFFECT_TIMES = (300000, 900000, 1600000, 2600000)
def effects():
    """One recipe per catalogue identity: the old Gallery's isolated study."""
    sys.path.insert(0, str(OLD_SDK / 'native/examples'))
    import gallery_cases
    cases = {c['id']: c for c in gallery_cases.build_cases()}
    out = []
    for e in _load('native/catalogue.json'):
        case = cases['study-' + e['id'].replace('/', '-') + '-isolated']
        for t in EFFECT_TIMES:
            out.append({'group': 'effects', 'entry': e['id'], 'state': e['contract'], 'timeUs': t, 'seed': 2030,
                        'commands': case['commands'], 'actions': case.get('actions', []), 'capture': None,
                        'source': f"gallery case {case['id']}"})
    return out

def projects():
    """The three old projects: their nocturne.project.v1 presets compiled by
    the old composition_project.mjs projectPlan (tools/parity/catalog_projects.mjs)."""
    import subprocess
    plans = json.loads(subprocess.run(['node', str(Path(__file__).parent / 'catalog_projects.mjs'), str(OLD_SDK)],
                                      capture_output=True, text=True, check=True).stdout)
    caps = captures()
    out = []
    for pid, plan in plans.items():
        for state in ('default', 'advanced'):
            cap = caps[('project-' + pid, state)]
            t = cap['timeUs'] if state == 'advanced' else plan['project']['timeUs']
            out.append({'group': 'projects', 'entry': pid, 'state': state, 'timeUs': cap['timeUs'], 'seed': plan['seed'],
                        'commands': plan['commands'], 'actions': plan['timeline'], 'capture': cap['cellSha256'],
                        'source': 'composition_presets.mjs + projectPlan'})
    return out

def world_variations():
    """World commands written from the ops' fields (the old default world,
    the floor guide, environment styles), scored against the old engine
    running the same commands."""
    base = [{'op': 'resize', 'width': 96, 'height': 30}]
    floor = lambda **k: {'op': 'floor', 'visible': True, **k}
    cases = {
        'floor-default': base + [floor()],
        'floor-cell': base + [floor(sampling='cell', alpha=.4)],
        'floor-half': base + [floor(sampling='half', alpha=.3)],
        'floor-braille': base + [floor(sampling='braille', alpha=.5)],
        'floor-hybrid': base + [floor(sampling='hybrid', alpha=.6)],
        'floor-height': base + [{'op': 'environment', 'stars': 0}, floor(height=-4, alpha=.45)],
        'floor-camera': base + [{'op': 'camera', 'position': [6, 14, 30], 'yaw': 20, 'pitch': -20, 'fov': 75}, floor(alpha=.5, sampling='braille')],
        'floor-hidden-again': base + [floor(alpha=.5), {'op': 'floor', 'visible': False, 'enabled': False}],
        'floor-canvas': base + [{'op': 'environment', 'presentation': 'canvas'}, floor(alpha=.35)],
    }
    env = lambda **k: {'op': 'environment', **k}
    for style in ('solid', 'linear', 'plasma', 'wave', 'caustic', 'contours'):
        cases['style-' + style] = base + [env(style=style, background=0x1a1420)]
    cases.update({
        'stars-far': base + [env(stars=900, starFar=420)],
        'stars-near': base + [env(stars=300, starFar=20), {'op': 'camera', 'position': [3, 2, 10], 'yaw': 40}],
        'sampling-braille': base + [env(style='plasma', sampling='braille', stars=400)],
        'sampling-cell': base + [env(style='wave', sampling='cell', stars=400)],
        'sampling-half': base + [env(style='caustic', sampling='half', stars=400)],
        'canvas-contours': base + [env(style='contours', presentation='canvas', stars=60)],
        'style-floor': base + [env(style='linear', stars=0), floor(sampling='braille', alpha=.7)],
    })
    pts = lambda *p: [{'position': list(q[:3]), 'parent': q[3]} for q in p]
    arc = lambda i, points, **k: {'op': 'electrical-arc', 'id': i, 'points': points, **k}
    tree = pts((0, 14, 0, -1), (-5, 8, 2, 0), (5, 9, -1, 0), (-9, 3, 0, 1), (2, 2, 4, 1))
    cases.update({
        'arc-defaults': base + [arc(1, tree)],
        'arc-straight-slow': base + [arc(3, pts((-12, 8, 0, -1), (12, 8, 0, 0)), jitter=0, speed=40, holdMs=2000, alpha=.9, flicker=0)],
        'arc-repeat-seeded': base + [arc(9, tree, seed=4242, speed=25, repeatMs=1300, holdMs=200, fadeMs=300, jitter=1.5)],
        'arc-removed': base + [arc(1, tree, holdMs=3000), arc(2, pts((8, 12, 0, -1), (10, 2, 0, 0)), holdMs=3000),
                               {'op': 'remove-electrical-arc', 'id': 1}],
        'arc-moved-camera': base + [{'op': 'camera', 'position': [10, 6, 24], 'yaw': 25, 'pitch': 5, 'fov': 50},
                                    arc(4, tree, holdMs=4000, speed=10)],
    })
    cam = lambda **k: {'op': 'camera', **k}
    cases.update({
        'camera-ortho-floor': base + [cam(position=[0, 8, 40], pitch=-8, orthographic=True, span=50), floor(alpha=.5, sampling='half')],
        'camera-ortho-wide': base + [cam(orthographic=True, span=400, pitch=-30), floor(alpha=.6, sampling='braille'), env(stars=600)],
        'camera-ortho-arc': base + [cam(orthographic=True, span=40, position=[0, 8, 30]), arc(5, tree, holdMs=4000)],
        'camera-near-far': base + [cam(near=20, far=60, position=[0, 20, 30], pitch=-35), floor(alpha=.8), env(stars=900, starFar=500)],
        'camera-roll-back': base + [cam(roll=30, yaw=180, position=[0, 6, -40]), floor(alpha=.5)],
        'camera-ortho-off': base + [cam(orthographic=True, span=20), cam(orthographic=False), floor(alpha=.5)],
    })
    fld = lambda effect='silk-tide', **k: {'op': 'field', 'effect': 'surface-field/' + effect, **k}
    cases.update({
        'field-atlas-pair': base + [env(style='plasma', stars=180), fld(x=30, y=12, lifeMs=7000, strength=.68, width=1.7, speed=9),
                                    fld('opal-fronts', x=70, y=18, lifeMs=8000, strength=.52, width=1.2, speed=7)],
        'field-defaults': base + [fld(), fld('satin-rings', x=20, y=8)],
        'field-controls': base + [fld('interference-tide', x=40, y=14, continuous=True, falloff=4, frequency=240, phase=30,
                                      interference=.6, seed=99)],
        'field-drift-surface': base + [fld('opal-fronts', x=10, y=6, velocity=[9, 3], surface={'x': 0, 'y': 0, 'width': 60, 'height': 22},
                                           lifeMs=6000, speed=5, width=2)],
        'field-rings': base + [fld(x=48, y=15, rings=5, lifeMs=5000, speed=6)],
        'field-optics-silk': base + [fld(x=30, y=12, optics='source', rings=4)],
        'field-optics-satin': base + [fld('satin-rings', x=60, y=16, optics='source', phase=40)],
        'field-optics-opal': base + [fld('opal-fronts', x=48, y=15, optics='source')],
        'field-optics-tide': base + [fld('interference-tide', x=40, y=10, optics='source', continuous=True)],
        'field-paint-moved': base + [fld(x=30.6, y=11.4, optics='source', paint='source', speed=6, width=2.5, strength=.7, lifeMs=5000, rings=4)],
        'field-paint-satin': base + [fld('satin-rings', x=70, y=20, paint='source', speed=20, strength=.9, seed=12)],
        'field-paint-opal': base + [fld('opal-fronts', x=25, y=9, paint='source', speed=30, lifeMs=4000, seed=7)],
        'field-paint-tide': base + [fld('interference-tide', x=60, y=12, paint='source', speed=15, lifeMs=3000, strength=.5)],
        'field-paint-drift': base + [fld('opal-fronts', x=20, y=10, paint='source', velocity=[6, 2])],
        'field-removed': base + [fld(x=20, y=10, lifeMs=9000), fld('opal-fronts', x=60, y=14, lifeMs=9000), {'op': 'remove-field', 'id': 1}],
    })
    wide = [{'op': 'resize', 'width': 160, 'height': 52}]
    ocam = lambda **k: {'op': 'camera', 'profile': 'original', **k}
    oblique = ocam(navigation='fly', position=[0, 0, 0], yaw=-18, pitch=8, roll=12, fov=70, near=.1, far=1000)
    source = env(starProfile='source', worldSeed=2030, skyDensity=9, skyRadius=280, skyExposure=6500, trailMs=100, textLightness=.83, textChroma=.1)
    flight = lambda **k: {'op': 'flight', 'profile': 'original', **k}
    cases.update({
        'flight-cruise-sky': wide + [oblique, source, flight(cruise={'speed': 14, 'heading': {'yaw': 28, 'pitch': 12}})],
        'flight-banked-sky': wide + [oblique, source, flight(steps=[{'kind': 'turn', 'durationMs': 18000, 'yaw': -90, 'speed': 9, 'coordinated': True, 'bank': 32}])],
        'flight-climb-sky': base + [oblique, env(starProfile='source', skyDensity=14, trailMs=200, textChroma=.2, style='wave'),
                                    flight(steps=[{'kind': 'climb', 'durationMs': 900, 'pitch': 22, 'speed': 9}, {'kind': 'roll', 'durationMs': 600, 'roll': 60, 'speed': 9},
                                                  {'kind': 'dive', 'durationMs': 1200, 'pitch': 35, 'speed': 9}])],
        'original-still-sky': base + [ocam(position=[3, 4, 20], yaw=400, pitch=-10, roll=-370), env(starProfile='source', worldSeed=77, skyRadius=120)],
        'original-floor-half': base + [ocam(position=[0, 6, 30], pitch=-10), floor(alpha=.6, sampling='half')],
        'original-floor-braille': base + [ocam(position=[0, 6, 30], pitch=-10), floor(alpha=.6, sampling='braille')],
        'original-floor-wrapped': base + [ocam(position=[0, 6, 30], yaw=400, pitch=-10, roll=-370), floor(alpha=.6)],
        'flight-cruise-stars': base + [ocam(position=[0, 10, 40], fov=80), env(stars=900), flight(cruise={'speed': 30})],
    })
    times = {k: (100000, 450000, 1200000, 2600000) for k in cases if k.startswith(('arc-', 'field-', 'flight-', 'original-'))}
    out = []
    for key, commands in cases.items():
        for t in times.get(key, (0, 700000)):
            out.append({'group': 'world-variations', 'entry': key, 'state': 'replay', 'timeUs': t, 'seed': 2030,
                        'commands': commands, 'actions': [], 'capture': None, 'source': 'written from the world ops'})
    return out

def window_variations():
    """Window sequences off the recipes, written from the window ops: one
    generated-content window under each action (minimize and restore,
    maximize, roll) and every original shape and a swept scope; two
    Atelier windows under every action, chrome profile and the cloud and
    polygon shapes; and the Spatial Atelier application at other
    backdrops, samplings, star densities, frame rates and drafts. The
    old window tools' scripts (old_windows.py) at three times each."""
    import old_windows as ow
    screen = [{'op': 'resize', 'width': 120, 'height': 40},
              {'op': 'environment', 'presentation': 'canvas', 'style': 'solid', 'background': 0x101319, 'stars': 0},
              {'op': 'floor', 'enabled': False, 'visible': False}, {'op': 'prompt', 'active': False},
              {'op': 'camera', 'position': [0, 0, 62], 'yaw': 0, 'pitch': 0, 'roll': 0, 'near': .1, 'far': 100000, 'fov': 67,
               'orthographic': False}]
    times = {'minimize-restore': (1300000, 1750000, 3450000), 'maximize': (1450000, 2000000, 3450000),
             'roll': (1400000, 2000000, 3400000), 'fade': (1450000, 2000000, 3450000), 'close-restore': (1300000, 1750000, 3450000)}
    def script(name, scripts):
        return [{'timeUs': at, 'command': {'op': 'window-action', 'id': 1, 'action': a}} for at, a in scripts[name]]
    def content(effect, name, shape='rectangle', waveform='flat'):
        return screen + [{'op': 'window', 'id': 1, 'title': ow.CONTENT_TITLE, 'text': ow.CONTENT_TEXT, 'shape': shape,
                          'position': [-4, 0, 0], 'width': 34, 'height': 18, 'durationMs': 0, 'sourceGeometry': True, 'seed': 2030},
                         {'op': 'window-content', 'id': 1, 'label': 'pearl', 'waveform': ow.content_waveform(waveform)},
                         {'op': 'window', 'id': 1, 'effect': 'window-transition/' + effect, 'durationMs': 850}], script(name, ow.CONTENT_SCRIPTS)
    def atelier(effect, name, chrome='mac', shape='rectangle', custom=None, draft=None, app=None):
        cmds = list(screen) + ([{'op': 'draft', 'text': draft, 'emitWeather': False}] if draft is not None else [])
        for wid, pos, yaw, title in [(1, [-22, 4, 0], 12, 'PEARL / signal'), (2, [24, -6, -10], -15, 'ATLAS / flight')]:
            cmds += [{'op': 'window', 'id': wid, 'title': title, 'text': 'Atelier', 'shape': shape, 'position': pos, 'yaw': yaw,
                      'width': 44, 'height': 22, 'durationMs': 0, 'seed': 2030, **({'polygon': ow.ATELIER_POLYGON} if shape == 'polygon' else {})},
                     {'op': 'window-content', 'id': wid, 'label': title.split()[0].lower(), 'sourceIndex': wid - 1, 'profile': 'atelier',
                      'chrome': chrome, **(custom or {})},
                     {'op': 'window', 'id': wid, 'effect': 'window-transition/' + effect, 'durationMs': 850}]
        if app: cmds.append({'op': 'window-application', 'paletteWindowId': 1, 'scene': 'atelier-windows', 'novaRegularity': 0, **app})
        return cmds, script(name, ow.ATELIER_SCRIPTS)
    cases = {}
    for name in ('minimize-restore', 'maximize', 'roll'):
        for effect in ('lamp-genie', 'circular-iris', 'shard-burst'):
            cases[f'content-{effect}-{name}'] = content(effect, name) + (times[name],)
    for shape in ('rounded', 'ellipse', 'hexagon', 'diamond', 'capsule', 'ticket', 'squircle', 'petal', 'wave'):
        cases[f'content-{shape}'] = content('lamp-genie', 'minimize-restore', shape) + (times['minimize-restore'],)
    cases['content-sine-maximize'] = content('lamp-genie', 'maximize', 'rectangle', 'sine') + (times['maximize'],)
    for name in ('minimize-restore', 'maximize', 'roll', 'fade', 'close-restore'):
        cases[f'atelier-{name}'] = atelier('silk-dissolve', name) + (times[name],)
    cases['atelier-windows'] = atelier('ribbon-genie', 'minimize-restore', 'windows') + (times['minimize-restore'],)
    cases['atelier-custom'] = atelier('ribbon-genie', 'minimize-restore', 'custom', custom={
        'customSide': 'left', 'customOrder': ['close', 'fade', 'maximize', 'minimize'], 'customGlyphs': ['x', '*', '+', '-'],
        'toolWidth': 7, 'toolHeight': 3, 'toolColors': {'close': 0xff0000}}) + (times['minimize-restore'],)
    for shape in ('ellipse', 'cloud', 'polygon', 'petal'):
        cases[f'atelier-{shape}'] = atelier('petal-bloom', 'minimize-restore', 'mac', shape) + (times['minimize-restore'],)
    for key, style, sampling, density, fps, draft, effect in [
            ('plasma-braille', 'plasma', 'braille', .1, 30, 'draw a window', 'petal-bloom'),
            ('checker-cell', 'checker', 'cell', .02, 120, '', 'lamp-genie'),
            ('vortex-vertical', 'vortex', 'vertical', .3, 60, 'x' * 200, 'ribbon-genie')]:
        cases[f'application-{key}'] = atelier(effect, 'minimize-restore', draft=draft, app={
            'backgroundStyle': style, 'sampling': sampling, 'starDensity': density, 'fps': fps}) + ((300000, 1450000, 3450000),)
    # The windows follow a later camera and screen size.
    cmds, actions = content('lamp-genie', 'minimize-restore')
    cases['content-later-camera-resize'] = (cmds, [
        {'timeUs': 500000, 'command': {'op': 'camera', 'position': [6, -3, 70], 'yaw': 4, 'pitch': 2, 'roll': 0, 'near': .1, 'far': 100000,
                                       'fov': 60}},
        {'timeUs': 700000, 'command': {'op': 'resize', 'width': 110, 'height': 38}}] + actions, (600000, 900000, 1450000))
    return [{'group': 'window-variations', 'entry': key, 'state': 'replay', 'timeUs': t, 'seed': 2030, 'commands': cmds,
             'actions': actions, 'capture': None, 'source': 'written from the window ops'}
            for key, (cmds, actions, ts) in cases.items() for t in ts]

def items(groups=('atlas',)):
    out = []
    if 'atlas' in groups:
        out += atlas_inline() + atlas_recipes()
    if 'atlas-withheld' in groups:
        out += withheld()
    if 'effects' in groups:
        out += effects()
    if 'projects' in groups:
        out += projects()
    if 'widget-variations' in groups:
        out += widget_variations()
    if 'screen-variations' in groups:
        out += screen_variations()
    if 'world-variations' in groups:
        out += world_variations()
    if 'window-variations' in groups:
        out += window_variations()
    if 'simulation' in groups:
        out += simulation()
    return out


# ---- the simulation family (catalog/vocabulary/glue/simulation.c) ----

SIMULATION_TIMES = (0, 250000, 500000, 750000, 1000000, 1200000, 2000000, 3000000, 4000000)
# Ops of other families the sequences below leave out until those land:
# prompt and status (SCREEN), material (no family), node and path-travel,
# pause (the old default is unpaused), stop (WORLD), and define, whose
# old-shaped binding the scene's value layer rejects.
SIMULATION_ABSENT = {'prompt', 'status', 'material', 'node', 'path-travel', 'pause', 'stop', 'define'}

def simulation_scene(name):
    """A scene of tools/parity/sim_parity.py: (commands, [(timeUs, command)])."""
    import sim_parity
    return sim_parity.SCENES[name][0]()

def simulation_sequences():
    """name: (commands, actions, source) for each simulation sequence."""
    out = {}
    for name in ('surface', 'float'):
        recipe = next(i for i in atlas_recipes() if i['entry'] == name and i['state'] == 'advanced')
        out['atlas-' + name] = ([c for c in recipe['commands'] if c['op'] not in SIMULATION_ABSENT], [],
                                f"atlas {name} recipe without {', '.join(sorted({c['op'] for c in recipe['commands']} & SIMULATION_ABSENT))}")
    for name in ('flow', 'waterfall', 'channel', 'thickness', 'foam', 'retention', 'relift', 'floor', 'rate', 'endings',
                 'ellipsoid', 'late', 'full'):
        commands, events = simulation_scene(name)
        dropped = sorted(({c['op'] for c in commands} | {c['op'] for _, c in events}) & SIMULATION_ABSENT)
        out[name] = ([c for c in commands if c['op'] not in SIMULATION_ABSENT],
                     [{'timeUs': t, 'command': c} for t, c in events if c['op'] not in SIMULATION_ABSENT],
                     f"sim_parity.py {name}" + (f" without {', '.join(dropped)}" if dropped else ''))
    out.update(simulation_written())
    return out

def simulation_written():
    """Sequences written from the simulation ops, for what the scenes above
    leave out: geometry editing, surface and body updates and removals over
    time, and the world mounted after the simulation's history began."""
    base = [{'op': 'resize', 'width': 160, 'height': 52}, {'op': 'environment', 'background': 0x0d1520, 'stars': 0, 'sampling': 'braille'},
            {'op': 'camera', 'position': [0, 12, 22], 'pitch': -28, 'fov': 60}, {'op': 'floor', 'enabled': False, 'visible': True}]
    rain = {'op': 'emitter', 'id': 1, 'effect': 'weather/rain-threads', 'count': 160, 'runningTimeMs': 3000, 'position': [0, 9, 0],
            'extent': [16, 0, 8], 'wind': [0, 0, 0], 'windVariation': [0, 0, 0], 'lifetimeMinMs': 3000, 'lifetimeMaxMs': 3000,
            'colliders': {'surfaces': [1]}}
    out = {}
    out['geometry'] = (base + [
        {'op': 'surface', 'id': 1, 'wetnessGain': .2, 'wetnessDarkening': .7},
        {'op': 'surface', 'id': 2, 'renderVisible': False},
        {'op': 'mesh', 'subdivisions': 3, 'sampling': 'half', 'triangles': [
            {'a': [-12, 0, -6], 'b': [-2, 0, -6], 'c': [-7, 1, 6], 'surfaceId': 1, 'color': 0x51707c, 'alpha': .9},
            {'a': [2, 0, -6], 'b': [12, 0, -6], 'c': [7, 2, 6], 'surfaceId': 2, 'color': 0x7c5a51}]},
        {'op': 'model-import', 'schema': 'nocturne.model/v1', 'units': 'centimeters', 'coordinates': 'right-handed-y-up', 'append': True,
         'transform': {'position': [0, 0, -7], 'orientation': [0, 30, 0], 'scale': [2, 1, 1]},
         'vertices': [[-150, 0, 0], [-150, 200, 0], [150, 0, 0], [150, 200, 0]], 'materials': [{'color': 0x9a8c73, 'alpha': .8}, {'color': 0x6a8c73}],
         'triangles': [{'indices': [0, 1, 2], 'material': 0}, {'indices': [2, 1, 3], 'material': 1, 'surfaceId': 1}]},
        {'op': 'ribbon', 'append': True, 'points': [[-10, .5, 8], [0, 1.5, 7], [10, .5, 8]], 'widths': [1, 2.5, 1], 'up': [0, 1, .2],
         'color': 0x79716a, 'alpha': .85, 'surfaceId': 2},
        {'op': 'ribbon', 'append': True, 'points': [[-4, 3, -2], [4, 3, -2], [4, 3, 2], [-4, 3, 2]], 'closed': True, 'width': .6,
         'miterLimit': 2, 'color': 0xc4b28a},
        {'op': 'mesh-style', 'triangleIndex': 3, 'color': 0xd08a4a, 'alpha': .6},
        rain], [
        {'timeUs': 1000000, 'command': {'op': 'mesh-style', 'alpha': .7, 'sampling': 'braille'}},
        {'timeUs': 1500000, 'command': {'op': 'mesh', 'append': True, 'triangles': [
            {'a': [-3, 4, 4], 'b': [3, 4, 4], 'c': [0, 6, 4], 'surfaceId': 1, 'color': 0x88aacc}]}}],
        'written: mesh subdivisions and append, model-import transform and materials, ribbon widths, up, closed and miter, mesh-style')
    out['updates'] = (base + [
        {'op': 'surface', 'id': 1, 'wetnessGain': .3, 'wetnessDarkening': .8, 'evaporation': .5},
        {'op': 'mesh', 'triangles': [{'a': [-12, 0, -6], 'b': [12, 0, -6], 'c': [0, 0, 8], 'surfaceId': 1, 'color': 0x5a7a86}]},
        {'op': 'surface-waves', 'surfaceId': 1, 'waves': [[.2, .5, .1, 1.5, 0]]},
        {'op': 'surface-foam', 'surfaceId': 1, 'sourceRate': .8, 'curvatureThreshold': .02, 'impactGain': .2},
        {'op': 'float-body', 'id': 4, 'surfaceId': 1, 'position': [-3, 0, 0], 'radius': .6, 'mass': 300, 'color': 0xf5b642},
        {'op': 'float-body', 'id': 9, 'surfaceId': 1, 'position': [3, 0, 2], 'radius': .5},
        dict(rain, deposit=False)], [
        {'timeUs': 750000, 'command': {'op': 'surface', 'id': 1, 'wetnessGain': .05, 'heatColor': 0x66aaff, 'renderVisible': True}},
        {'timeUs': 1000000, 'command': {'op': 'float-body', 'id': 4, 'drag': 6, 'fluidDensity': 1400}},
        {'timeUs': 1200000, 'command': {'op': 'remove-float-body', 'id': 9}},
        {'timeUs': 1500000, 'command': {'op': 'surface-waves', 'surfaceId': 1, 'waves': [[.1, -.3, .6, 2, 1], [.05, .9, .2, 3, 0]]}},
        {'timeUs': 2000000, 'command': {'op': 'surface-foam', 'surfaceId': 1, 'decay': 2, 'color': 0xffe0c0}},
        {'timeUs': 2500000, 'command': {'op': 'float-body', 'id': 6, 'surfaceId': 1, 'position': [0, 1, -3], 'visible': True}}],
        'written: surface, surface-waves, surface-foam and float-body changed and removed over time')
    flow = {'op': 'flow', 'id': 2, 'flux': 1.2, 'stages': [{'name': 'run', 'delayUs': 100000, 'tailUs': 400000},
                                                           {'name': 'out', 'delayUs': 150000, 'tailUs': 200000}]}
    out['late-world'] = (base + [{'op': 'surface', 'id': 1, 'wetnessDarkening': .5}, flow], [
        {'timeUs': 1000000, 'command': {'op': 'ribbon', 'points': [[-10, 1, 0], [0, 1.5, -2], [10, 1, 0]], 'width': 3, 'surfaceId': 1,
                                        'color': 0x65bad6, 'alpha': .85}},
        {'timeUs': 1000000, 'command': {'op': 'flow-surface', 'surfaceId': 1, 'flowId': 2, 'stage': 'out', 'referenceFlux': 1.5}},
        {'timeUs': 1500000, 'command': {'op': 'flow-rate', 'id': 2, 'flux': 2.5}},
        {'timeUs': 2000000, 'command': {'op': 'flow-thickness', 'surfaceId': 1, 'width': 3, 'speed': 1.2, 'maxDepth': .8}},
        {'timeUs': 2500000, 'command': {'op': 'flow-thickness-settings', 'surfaceId': 1, 'speed': 2.4}},
        {'timeUs': 3000000, 'command': {'op': 'remove-flow-thickness', 'surfaceId': 1}},
        {'timeUs': 3500000, 'command': {'op': 'remove-flow-surface', 'surfaceId': 1}}],
        'written: the world mounted after the flow began; flow-surface, flow-thickness, its settings and removals over time')
    weather = [
        {'op': 'resize', 'width': 80, 'height': 30},
        {'op': 'environment', 'background': 0x0d1520, 'stars': 0, 'sampling': 'braille'},
        {'op': 'camera', 'position': [0, 10, 22], 'pitch': 0, 'fov': 60},
        {'op': 'surface', 'id': 1},
        {'op': 'mesh', 'triangles': [
            {'a': [-8, -2, -3], 'b': [8, -2, -3], 'c': [0, -1, 5], 'surfaceId': 1, 'color': 0x5a7a86}]},
    ]
    emitter = {'op': 'emitter', 'id': 1, 'count': 24}
    out['weather-burst'] = (weather + [dict(emitter, effect='weather/corona-flare', topology=1,
                                           birthOrientation=[35, 0, 30], coreMs=320)], [],
                            'written: oriented ring burst with an extended core and residual streak')
    out['weather-pressure-shell'] = (weather + [dict(emitter, effect='weather/pressure-shell', nearDistance=.1,
                                                    farDistance=35, farFadeDistance=10)], [],
                                     'written: Fibonacci nova shell with view-distance fade')
    out['weather-arc'] = (weather + [dict(emitter, effect='weather/pinfire', gravity=[0, -40, 0], drag=2, wind=[30, 0, 0])], [],
                          'written: arc emitter ignores steady forces')
    material = {'op': 'material', 'id': 7, 'channels': {'l': .81, 'c': .11, 'h': 55}}
    out['weather-material'] = (weather + [material, dict(emitter, effect='weather/autumn-drift', material=7,
                                                         position=[0, 10, 0], extent=[14, 1, 6], runningTimeMs=800)],
                               [{'timeUs': 600000, 'command': dict(material, channels={'h': 225})}],
                               'written: opaque static material slot changes the ink of live particles')
    return out

def simulation():
    return [{'group': 'simulation', 'entry': name, 'state': 'replay', 'timeUs': t, 'seed': 2030, 'commands': commands,
             'actions': actions, 'capture': None, 'source': source}
            for name, (commands, actions, source) in simulation_sequences().items() for t in SIMULATION_TIMES]
