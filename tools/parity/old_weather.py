"""Old-engine side of the weather parity: the 28 weather identities and 4
surface fields exactly as nocturne-tui-sdk's catalogue studies author them
(native/examples/gallery_cases.py, `study-<identity>-isolated`, routed
through the original weather and gallery routes), plus the atlas states of
`emitter`, `field` and `floor` from native/recipes.json.

For every frame it also renders a backdrop: the same commands without the
emitter, the field and the source style. The weather and field painters of
the old engine run after the cell resolve, over this backdrop, so the SDK
example paints onto it (`--backdrop`). Cells are kept raw (no normalization).
"""
import hashlib, json, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
sys.path.insert(0, str(OLD_SDK / 'native/examples'))
from nocturne_native import NativeScene

LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
TIMES_US = [100000, 500000, 1000000, 2000000, 3000000, 4000000, 8000000]
WEATHER_OPS = {'emitter', 'field', 'electrical-arc'}

def catalogue():
    return json.load(open(OLD_SDK / 'native/catalogue.json'))

def items():
    """(identity, family) for every weather identity and surface field."""
    return [(e['id'], e['contract']) for e in catalogue() if e['contract'] in ('ParticleEmitter', 'SurfaceField')]

_cases = None
def study(identity):
    global _cases
    if _cases is None:
        import gallery_cases
        _cases = {c['id']: c for c in gallery_cases.build_cases()}
    return _cases['study-' + identity.replace('/', '-') + '-isolated']['commands']

def backdrop_commands(commands):
    return [c for c in commands if c['op'] not in WEATHER_OPS and not c['op'].endswith('-style')]

def render(commands, time_us, seed=2030):
    with NativeScene(seed=seed, library=LIB) as s:
        for command in commands:
            s.command(command)
        s.advance_to(time_us)
        f = s.render()
        return {'width': f.width, 'height': f.height, 'cells': [list(c[:3]) for c in f.words()],
                'cellSha256': hashlib.sha256(f.bytes).hexdigest()}

def atlas_recipe(component):
    atlas = json.load(open(OLD_SDK / 'docs/current/components.json'))
    entry = next(c for c in atlas['components'] if c['id'] == component)
    recipes = {r['id']: r for r in json.load(open(OLD_SDK / 'native/recipes.json'))}
    captures = json.load(open(OLD_SDK / 'docs/current/images/CAPTURES.json'))['captures']
    out = []
    for state in entry['states']:
        capture = next(c for c in captures if c['component'] == component and c['state'] == state['id'])
        recipe = recipes.get(state['recipeId'])
        out.append({'state': state['id'], 'timeUs': state['timeUs'], 'recipe': state['recipeId'],
                    'commands': recipe['commands'] if recipe else None, 'atlasCellSha256': capture['cellSha256']})
    return out

def write_tsv(frame, path):
    w = frame['width']
    with open(path, 'w') as out:
        for i, (g, f, b) in enumerate(frame['cells']):
            out.write(f'{i % w}\t{i // w}\t{g}\t{f}\t{b}\n')

if __name__ == '__main__':
    out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
    for identity, family in items():
        commands = study(identity)
        for t in TIMES_US:
            stem = identity.replace('/', '-') + f'-{t}'
            json.dump(render(commands, t), open(out / f'old-{stem}.json', 'w'))
            write_tsv(render(backdrop_commands(commands), t), out / f'backdrop-{stem}.tsv')
    print('ok')
