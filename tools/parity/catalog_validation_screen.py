"""Differential validation of the screen-plane ops of the catalog vocabulary:
the same command sequences go to the old engine and to catalog_run, and
accept/reject must agree on the last command of each.

Each case is (name, setup commands, probe command). The old side runs a fresh
NativeScene per case; the new side runs catalog_run on the same sequence (an
exit status of zero accepts). A catalog rejection that names an unsupported
op or field is reported apart ("unsupported"): it is not a validation
disagreement, but it is not agreement either.

usage: catalog_validation_screen.py [--only SUBSTRING]
Writes build-parity/catalog-validation-screen.json.
"""
import json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK, OUT, REPO
RUNNER = Path(os.environ.get('CATALOG_RUN', REPO / 'build-catalog' / 'catalog_run'))
WORK = OUT / 'catalog-validation'

SIZE = {'op': 'resize', 'width': 100, 'height': 40}
T = lambda **k: dict({'op': 'text', 'id': 1, 'text': 'Nocturne'}, **k)
M = lambda **k: dict({'op': 'material'}, **k)

CASES = [
    # text
    ('text plain', [], T()),
    ('text no id', [], {'op': 'text', 'text': 'x'}),
    ('text id 0', [], T(id=0)),
    ('text id 65536', [], T(id=65536)),
    ('text id fraction', [], T(id=1.5)),
    ('text unknown effect', [], T(effect='text/nope')),
    ('text window effect', [], T(effect='window-transition/glass-dissolve')),
    ('text every identity', [], T(effect='text/zipper-type')),
    ('text phase hide', [], T(phase='hide')),
    ('text phase bad', [], T(phase='both')),
    ('text phaseModel source-paint', [], T(phaseModel='source-paint')),
    ('text phaseModel source on glyph-fall', [], T(effect='text/glyph-fall', phaseModel='source')),
    ('text phaseModel source on ash-type', [], T(effect='text/ash-type', phaseModel='reverse-show')),
    ('text phaseModel source on comet', [], T(effect='text/comet-stitch', phaseModel='source')),
    ('text phaseModel source default effect', [], T(phaseModel='source')),
    ('text phaseModel bad', [], T(phaseModel='canonical')),
    ('text width 0', [], T(width=0)),
    ('text x negative', [], T(x=-40, y=-3)),
    ('text material 15', [], T(material=15)),
    ('text material 16', [], T(material=16)),
    ('text batchSize 0', [], T(batchSize=0)),
    ('text batchSize 128', [], T(batchSize=128)),
    ('text batchSize 129', [], T(batchSize=129)),
    ('text seed max', [], T(seed=4294967295)),
    ('text seed over', [], T(seed=4294967296)),
    ('text seed negative', [], T(seed=-1)),
    ('text durationMs max', [], T(durationMs=60000)),
    ('text durationMs over', [], T(durationMs=60000.001)),
    ('text durationMs sub-microsecond', [], T(durationMs=0.0005)),
    ('text staggerMs over', [], T(staggerMs=10001)),
    ('text jitterMs negative', [], T(jitterMs=-1)),
    ('text delayMs', [], T(delayMs=250)),
    ('text distance over', [], T(distance=101)),
    ('text scatter max', [], T(scatter=120)),
    ('text variation over', [], T(variation=2.5)),
    ('text wind low', [], T(wind=-101)),
    ('text overshoot', [], T(overshoot=3)),
    ('text cycles over', [], T(cycles=51)),
    ('text scrambleHz over', [], T(scrambleHz=121)),
    ('text hueSpread low', [], T(hueSpread=-361)),
    ('text easing bounce', [], T(easing='bounce')),
    ('text easing bad', [], T(easing='spring')),
    ('text trailLength 8', [], T(trailLength=8)),
    ('text trailLength 9', [], T(trailLength=9)),
    ('text alphabet empty', [], T(alphabet='')),
    ('text alphabet 256', [], T(alphabet=''.join(chr(0x4e00 + k) for k in range(256)))),
    ('text alphabet 257', [], T(alphabet=''.join(chr(0x4e00 + k) for k in range(257)))),
    ('text control character', [], T(text='a\u0001b')),
    ('text tab and newline', [], T(text='a\tb\nc')),
    ('text 2048 code points', [], T(text='x' * 2048)),
    ('text 2049 code points', [], T(text='x' * 2049)),
    ('text unknown field', [], T(colour=3)),
    ('text reverseOrder', [], T(reverseOrder=True, randomOrder=False)),
    ('text local', [], T(local=True)),
    ('text capacity 24', [T(id=k) for k in range(1, 24)], T(id=24)),
    ('text capacity 25', [T(id=k) for k in range(1, 25)], T(id=25)),
    # material
    ('material default id', [], M(channels={'l': .5})),
    ('material id 15', [], M(id=15, space='oklch', channels={'l': .83, 'c': .1, 'h': {'initial': 0, 'rate': 12, 'min': 0, 'max': 360, 'boundary': 'loop'}}, hueStep=13, alpha=1, scope='characters')),
    ('material id 16', [], M(id=16)),
    ('material space bad', [], M(id=4, space='xyz')),
    ('material channel of other space', [], M(id=4, space='hsl', channels={'l': .5, 'c': .1})),
    ('material hsl', [], M(id=4, space='hsl', channels={'h': 300, 's': .5, 'l': .5})),
    ('material hsl hue over', [], M(id=4, space='hsl', channels={'h': 361})),
    ('material oklab a negative', [], M(id=4, space='oklab', channels={'a': -.4})),
    ('material oklab a low', [], M(id=4, space='oklab', channels={'a': -.6})),
    ('material oklch chroma .5', [], M(id=4, channels={'c': .5})),
    ('material oklch chroma .6', [], M(id=4, channels={'c': .6})),
    ('material track members', [], M(id=4, channels={'h': {'initial': 10, 'rate': -20, 'min': 0, 'max': 360, 'step': 3, 'periodMs': 500, 'boundary': 'reverse', 'easing': 'sine', 'seed': 9}})),
    ('material track bad member', [], M(id=4, channels={'h': {'speed': 1}})),
    ('material track min over max', [], M(id=4, channels={'l': {'min': .8, 'max': .2}})),
    ('material track period 0', [], M(id=4, channels={'l': {'periodMs': 0}})),
    ('material track rate over', [], M(id=4, channels={'l': {'rate': 10001}})),
    ('material track boundary bad', [], M(id=4, channels={'l': {'boundary': 'wrap'}})),
    ('material track easing cubic', [], M(id=4, channels={'l': {'easing': 'cubic'}})),
    ('material alpha over', [], M(id=4, alpha=1.5)),
    ('material alpha track', [], M(id=4, alpha={'initial': .5, 'rate': .1, 'boundary': 'reverse'})),
    ('material hueStep over', [], M(id=4, hueStep=400)),
    ('material spacing', [], M(id=4, spacing=-100)),
    ('material scope bad', [], M(id=4, scope='glyphs')),
    ('material blend screen', [], M(id=4, blend='screen')),
    ('material blend bad', [], M(id=4, blend='plus')),
    ('material gradient', [], M(id=4, gradient=[[.7, .1, 30], [.8, .12, 200]], index={'initial': 0, 'rate': .2, 'boundary': 'loop'})),
    ('material gradient 17', [], M(id=4, gradient=[[.5, .1, 10]] * 17)),
    ('material gradient two channels', [], M(id=4, gradient=[[.5, .1]])),
    ('material gradient hue over', [], M(id=4, gradient=[[.5, .1, 361]])),
    ('material gradient hsl hue over 1', [], M(id=4, space='hsl', gradient=[[.5, .1, 2]])),
    ('material indexed without colors', [], M(id=4, space='indexed')),
    ('material indexed', [], M(id=4, space='indexed', colors=[0x112233, 0x445566], channels={'i': {'initial': 0, 'rate': 2, 'max': 64, 'boundary': 'loop'}})),
    ('material colors 65', [], M(id=4, space='indexed', colors=[1] * 65)),
    ('material colors over', [], M(id=4, space='indexed', colors=[0x1000000])),
    ('material then text', [M(id=6, channels={'l': .7, 'c': .12, 'h': 30})], T(material=6)),
    ('material space change keeps id', [M(id=4, space='hsl')], M(id=4, space='oklch', channels={'h': 200})),
    # prompt, draft, input, paste, key, prompt-appearance, pause
    ('prompt inactive', [], {'op': 'prompt', 'active': False}),
    ('prompt grow', [], {'op': 'prompt', 'mode': 'grow', 'minRows': 2, 'maxRows': 5}),
    ('prompt rows inverted', [], {'op': 'prompt', 'minRows': 6, 'maxRows': 5}),
    ('prompt rows merged', [{'op': 'prompt', 'maxRows': 3}], {'op': 'prompt', 'minRows': 4}),
    ('prompt minRows 0', [], {'op': 'prompt', 'minRows': 0}),
    ('prompt alpha over', [], {'op': 'prompt', 'alpha': 1.5}),
    ('prompt border bad', [], {'op': 'prompt', 'border': 'thick'}),
    ('prompt padding 5', [], {'op': 'prompt', 'padding': 5}),
    ('prompt mode bad', [], {'op': 'prompt', 'mode': 'scroll'}),
    ('prompt presentation bad', [], {'op': 'prompt', 'presentation': 'boxed'}),
    ('prompt unknown field', [], {'op': 'prompt', 'colour': 1}),
    ('draft', [], {'op': 'draft', 'text': 'hello', 'caret': 2}),
    ('draft no text', [], {'op': 'draft', 'caret': 0}),
    ('draft caret over', [], {'op': 'draft', 'text': 'hello', 'caret': 6}),
    ('draft caret negative', [], {'op': 'draft', 'text': 'hello', 'caret': -1}),
    ('draft emitWeather', [], {'op': 'draft', 'text': 'hello', 'emitWeather': False}),
    ('draft emitWeather bad', [], {'op': 'draft', 'text': 'hello', 'emitWeather': 1}),
    ('input', [], {'op': 'input', 'text': 'abc'}),
    ('input no text', [], {'op': 'input'}),
    ('input caret field', [], {'op': 'input', 'text': 'a', 'caret': 1}),
    ('paste', [], {'op': 'paste', 'text': 'pasted words'}),
    ('paste empty', [], {'op': 'paste', 'text': ''}),
    ('key letter', [], {'op': 'key', 'key': 'x'}),
    ('key Enter', [], {'op': 'key', 'key': 'Enter'}),
    ('key Backspace empty', [], {'op': 'key', 'key': 'Backspace'}),
    ('key Left', [{'op': 'draft', 'text': 'abc', 'emitWeather': False}], {'op': 'key', 'key': 'ArrowLeft'}),
    ('key ctrl e', [{'op': 'draft', 'text': 'abc', 'caret': 0, 'emitWeather': False}], {'op': 'key', 'key': 'e', 'ctrl': True}),
    ('key ctrl x', [], {'op': 'key', 'key': 'x', 'ctrl': True}),
    ('key alt a', [], {'op': 'key', 'key': 'a', 'alt': True}),
    ('key unknown', [], {'op': 'key', 'key': 'F12'}),
    ('key two letters', [], {'op': 'key', 'key': 'ab'}),
    ('key no key', [], {'op': 'key'}),
    ('key unit bad', [], {'op': 'key', 'key': 'x', 'unit': 'word'}),
    ('key Escape', [], {'op': 'key', 'key': 'Escape'}),
    ('appearance bar', [], {'op': 'prompt-appearance', 'cursor': {'shape': 'bar', 'color': '#a3cabe', 'blinkMs': 0}}),
    ('appearance blink 20', [], {'op': 'prompt-appearance', 'cursor': {'blinkMs': 20}}),
    ('appearance color short', [], {'op': 'prompt-appearance', 'cursor': {'color': '#abc'}}),
    ('appearance glyph two', [], {'op': 'prompt-appearance', 'cursor': {'shape': 'custom', 'glyph': 'ab'}}),
    ('appearance glyph control', [], {'op': 'prompt-appearance', 'cursor': {'shape': 'custom', 'glyph': '\u0007'}}),
    ('appearance unknown cursor field', [], {'op': 'prompt-appearance', 'cursor': {'size': 2}}),
    ('appearance period low', [], {'op': 'prompt-appearance', 'cursor': {'colorPeriodMs': 39}}),
    ('appearance weather', [], {'op': 'prompt-appearance', 'weather': {'style': 'snow', 'lifeMs': 8000, 'speed': 50}}),
    ('appearance weather life low', [], {'op': 'prompt-appearance', 'weather': {'lifeMs': 100}}),
    ('appearance weather style bad', [], {'op': 'prompt-appearance', 'weather': {'style': 'hail'}}),
    ('appearance unknown field', [], {'op': 'prompt-appearance', 'caret': {}}),
    ('pause false', [], {'op': 'pause', 'paused': False}),
    ('pause bad', [], {'op': 'pause', 'paused': 'no'}),
    # area, status, ack-status, dismiss, purge-status, indicator
    ('area', [], {'op': 'area', 'id': 2, 'x': 3, 'y': 4, 'width': 30, 'height': 5}),
    ('area no id', [], {'op': 'area', 'x': 3}),
    ('area self parent', [], {'op': 'area', 'id': 2, 'parent': 2}),
    ('area missing parent', [], {'op': 'area', 'id': 2, 'parent': 7}),
    ('area nested', [{'op': 'area', 'id': 2}], {'op': 'area', 'id': 3, 'parent': 2, 'x': 1, 'y': 1}),
    ('area cycle', [{'op': 'area', 'id': 2}, {'op': 'area', 'id': 3, 'parent': 2}], {'op': 'area', 'id': 2, 'parent': 3}),
    ('area padding 9', [], {'op': 'area', 'id': 2, 'padding': 9}),
    ('area speedY over', [], {'op': 'area', 'id': 2, 'speedY': 31}),
    ('area layout bad', [], {'op': 'area', 'id': 2, 'layout': 'stack'}),
    ('area gapMs fraction', [], {'op': 'area', 'id': 2, 'gapMs': 0.0004}),
    ('area capacity 16', [{'op': 'area', 'id': k} for k in range(1, 16)], {'op': 'area', 'id': 16}),
    ('area capacity 17', [{'op': 'area', 'id': k} for k in range(1, 17)], {'op': 'area', 'id': 17}),
    ('status bar', [], {'op': 'status', 'text': 'Hello'}),
    ('status no text', [], {'op': 'status', 'id': 3}),
    ('status missing area', [], {'op': 'status', 'text': 'x', 'area': 4}),
    ('status priority over', [], {'op': 'status', 'text': 'x', 'priority': 101}),
    ('status duration fraction', [], {'op': 'status', 'text': 'x', 'durationMs': 1.5}),
    ('status mode bad', [], {'op': 'status', 'text': 'x', 'mode': 'blink'}),
    ('status coalesce without key', [], {'op': 'status', 'text': 'x', 'coalesce': 'count'}),
    ('status coalesce important', [], {'op': 'status', 'text': 'x', 'coalesce': 'count', 'key': 'k', 'important': True}),
    ('status coalesce count', [{'op': 'status', 'text': 'x', 'coalesce': 'count', 'key': 'k'}], {'op': 'status', 'text': 'x', 'coalesce': 'count', 'key': 'k'}),
    ('status coalesce count differs', [{'op': 'status', 'text': 'x', 'coalesce': 'count', 'key': 'k'}], {'op': 'status', 'text': 'y', 'coalesce': 'count', 'key': 'k'}),
    ('status dwell and duration', [], {'op': 'status', 'text': 'x', 'dwellPerCharacterMs': 10, 'durationMs': 5}),
    ('status dwell bounds', [], {'op': 'status', 'text': 'x', 'dwellPerCharacterMs': 10, 'minDurationMs': 900, 'maxDurationMs': 800}),
    ('status min without dwell', [], {'op': 'status', 'text': 'x', 'minDurationMs': 900}),
    ('status actions', [], {'op': 'status', 'text': 'x', 'actions': [{'id': 1, 'label': 'Go', 'event': '/go', 'value': 2}]}),
    ('status action bad path', [], {'op': 'status', 'text': 'x', 'actions': [{'id': 1, 'label': 'Go', 'event': 'go'}]}),
    ('status action dot path', [], {'op': 'status', 'text': 'x', 'actions': [{'id': 1, 'label': 'Go', 'event': '/a/../b'}]}),
    ('status action duplicate', [], {'op': 'status', 'text': 'x', 'actions': [{'id': 1, 'label': 'A', 'event': '/a'}, {'id': 1, 'label': 'B', 'event': '/b'}]}),
    ('status five actions', [], {'op': 'status', 'text': 'x', 'actions': [{'id': k, 'label': 'A', 'event': '/a'} for k in range(1, 6)]}),
    ('status important replace', [{'op': 'status', 'id': 4, 'text': 'x', 'important': True}], {'op': 'status', 'id': 4, 'text': 'y'}),
    ('ack missing', [], {'op': 'ack-status', 'id': 4}),
    ('ack', [{'op': 'status', 'id': 4, 'text': 'x', 'important': True}], {'op': 'ack-status', 'id': 4}),
    ('dismiss', [{'op': 'status', 'id': 4, 'text': 'x'}], {'op': 'dismiss', 'id': 4}),
    ('purge live', [{'op': 'status', 'id': 4, 'text': 'x'}], {'op': 'purge-status', 'id': 4}),
    ('purge dismissed', [{'op': 'status', 'id': 4, 'text': 'x'}, {'op': 'dismiss', 'id': 4}], {'op': 'purge-status', 'id': 4}),
    ('purge important', [{'op': 'status', 'id': 4, 'text': 'x', 'important': True}, {'op': 'dismiss', 'id': 4}], {'op': 'purge-status', 'id': 4}),
    ('indicator', [], {'op': 'indicator', 'id': 1, 'x': 3, 'y': 3, 'sequence': 'abc', 'stepMs': 100}),
    ('indicator empty sequence', [], {'op': 'indicator', 'id': 1, 'sequence': ''}),
    ('indicator step 0', [], {'op': 'indicator', 'id': 1, 'stepMs': 0}),
    ('indicator in area', [{'op': 'area', 'id': 2, 'x': 4, 'y': 4}], {'op': 'indicator', 'id': 1, 'area': 2, 'x': 1, 'y': 1}),
    ('indicator material 16', [], {'op': 'indicator', 'id': 1, 'material': 16}),
    # cell-art
    ('cell-art', [], {'op': 'cell-art', 'id': 1, 'width': 2, 'height': 1, 'cells': [[65, 1, 2], [0, 0, 0]]}),
    ('cell-art no cells', [], {'op': 'cell-art', 'id': 1, 'width': 2, 'height': 1}),
    ('cell-art count', [], {'op': 'cell-art', 'id': 1, 'width': 2, 'height': 1, 'cells': [[65, 1, 2]]}),
    ('cell-art too big', [], {'op': 'cell-art', 'id': 1, 'width': 64, 'height': 64, 'cells': []}),
    ('cell-art control scalar', [], {'op': 'cell-art', 'id': 1, 'width': 1, 'height': 1, 'cells': [[7, 1, 2]]}),
    ('cell-art surrogate', [], {'op': 'cell-art', 'id': 1, 'width': 1, 'height': 1, 'cells': [[55296, 1, 2]]}),
    ('cell-art color over', [], {'op': 'cell-art', 'id': 1, 'width': 1, 'height': 1, 'cells': [[65, 16777216, 2]]}),
    ('cell-art move keeps cells', [{'op': 'cell-art', 'id': 1, 'width': 1, 'height': 1, 'cells': [[65, 1, 2]]}], {'op': 'cell-art', 'id': 1, 'x': 5}),
    ('cell-art resize needs cells', [{'op': 'cell-art', 'id': 1, 'width': 1, 'height': 1, 'cells': [[65, 1, 2]]}], {'op': 'cell-art', 'id': 1, 'width': 2}),
    ('cell-art layer bad', [], {'op': 'cell-art', 'id': 1, 'width': 1, 'height': 1, 'cells': [[65, 1, 2]], 'layer': 'top'}),
    ('cell-art fifth', [{'op': 'cell-art', 'id': k, 'width': 1, 'height': 1, 'cells': [[65, 1, 2]]} for k in range(1, 5)],
     {'op': 'cell-art', 'id': 5, 'width': 1, 'height': 1, 'cells': [[65, 1, 2]]}),
    ('remove-cell-art missing', [], {'op': 'remove-cell-art', 'id': 9}),
    ('remove-cell-art', [{'op': 'cell-art', 'id': 1, 'width': 1, 'height': 1, 'cells': [[65, 1, 2]]}], {'op': 'remove-cell-art', 'id': 1}),
]

def old_accepts(setup, probe):
    sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
    from nocturne_native import NativeScene
    lib = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
    with NativeScene(seed=2030, library=lib) as s:
        for c in [SIZE] + setup:
            s.command(c)
        try:
            s.command(probe)
            return True, ''
        except Exception as e:
            return False, str(e)

def new_accepts(name, setup, probe):
    doc = WORK / (name.replace(' ', '-').replace('/', '-') + '.json')
    json.dump([SIZE] + setup + [probe], open(doc, 'w'))
    run = subprocess.run([RUNNER, doc], capture_output=True, text=True)
    message = run.stderr.strip().splitlines()[0] if run.stderr.strip() else ''
    return run.returncode == 0, message

def main():
    args = sys.argv[1:]
    only = args[args.index('--only') + 1] if '--only' in args else None
    WORK.mkdir(parents=True, exist_ok=True)
    cases = [c for c in CASES if not only or only in c[0]]
    def one(case):
        name, setup, probe = case
        old, why = old_accepts(setup, probe)
        new, message = new_accepts(name, setup, probe)
        unsupported = not new and 'not supported by the catalog vocabulary' in message
        verdict = 'agree' if old == new else 'unsupported' if unsupported and old else 'DISAGREE'
        return {'case': name, 'old': old, 'new': new, 'verdict': verdict, 'oldError': why, 'newError': message}
    if not cases:
        sys.exit('no validation cases matched')
    with ThreadPoolExecutor(max_workers=4) as pool:
        rows = list(pool.map(one, cases))
    for r in rows:
        if r['verdict'] != 'agree': print(json.dumps(r))
    summary = {v: sum(r['verdict'] == v for r in rows) for v in ('agree', 'unsupported', 'DISAGREE')}
    summary['cases'] = len(rows)
    print(json.dumps(summary))
    json.dump({'summary': summary, 'rows': rows}, open(OUT / 'catalog-validation-screen.json', 'w'), indent=1)

    return int(any(r['verdict'] == 'DISAGREE' for r in rows))

if __name__ == '__main__':
    sys.exit(main())
