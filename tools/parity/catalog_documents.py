"""Write the old command sequences as Gallery documents and manifest entries.

Every atlas entry (49) and every catalogue identity (111) becomes a
document in catalog/scenes/ whose steps are the exact old commands, with
actions placed at their times ({"advance": us} then the command), played by
a scene created for the catalog vocabulary ({"vocabulary": "catalog"}).
The manifest gallery/catalogue.json gets one entry per document (replacing
earlier catalog entries); an entry gets a byte-identity `check` against the
native catalog_run only when every frame of it is exact in
build-parity/catalog-parity.json.

usage: catalog_documents.py   (after catalog_parity.py)
"""
import json, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import catalog_sources
from paths import OUT, REPO, OLD_SDK

SCENES = REPO / 'catalog' / 'scenes'
MANIFEST = REPO / 'gallery' / 'catalogue.json'
FAMILIES = ['Old atlas', 'Old effects', 'Old projects']

def steps(item):
    out = list(item['commands'])
    for a in item['actions']:
        out += [{'advance': a['timeUs']}, a['command']]
    return out

def old_size(item):
    sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
    from nocturne_native import NativeScene
    lib = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
    with NativeScene(seed=item['seed'], library=lib) as s:
        try:
            for c in item['commands']:
                s.command(c)
        except ValueError:
            pass
        f = s.render()
        return [f.width, f.height]

def main():
    rows = json.load(open(OUT / 'catalog-parity.json'))['rows']
    exact = {}
    for r in rows:
        key = (r['group'], r['entry'])
        exact.setdefault(key, []).append(r)
    items = catalog_sources.items(('atlas', 'atlas-withheld', 'effects', 'projects'))
    chosen = {}
    for i in items:   # one document per atlas entry (its last state), identity and project
        group = {'atlas': 'atlas', 'atlas-withheld': 'atlas', 'effects': 'effects', 'projects': 'projects'}[i['group']]
        key = (group, i['entry'])
        if key not in chosen or i['timeUs'] >= chosen[key]['timeUs']:
            chosen[key] = i
    SCENES.mkdir(parents=True, exist_ok=True)
    manifest = json.load(open(MANIFEST))
    manifest['entries'] = [e for e in manifest['entries'] if not e['id'].startswith('old-')]
    for f in FAMILIES:
        if f not in manifest['families']:
            manifest['families'].append(f)
    for (group, entry), i in sorted(chosen.items()):
        slug = entry.replace('/', '-')
        doc = {'vocabulary': 'catalog', 'seed': i['seed'], 'size': old_size(i), 'timeUs': i['timeUs'], 'steps': steps(i)}
        if i.get('modelRecords'):
            doc['modelRecords'] = i['modelRecords']
        path = SCENES / f'{group}-{slug}.json'
        path.write_text(json.dumps(doc, indent=1) + '\n')
        frames = exact.get((i['group'], entry), [])
        passing = frames and all(r['cells'] and r['equal'] == r['cells'] for r in frames)
        end = max(i['timeUs'], 2600000 if group == 'effects' else 1200000)
        e = {'id': f'old-{group}-{slug}', 'title': f'{entry} (old commands)',
             'family': {'atlas': 'Old atlas', 'effects': 'Old effects', 'projects': 'Old projects'}[group],
             'description': f"The old engine's own command sequence ({i['source']}), replayed through the catalog vocabulary.",
             'document': str(path.relative_to(REPO)), 'tags': ['old', group] + ([i['state']] if group == 'effects' else []),
             'timeline': {'startUs': 0, 'endUs': end, 'defaultUs': i['timeUs'] or end // 2, 'loop': group == 'effects'}}
        if passing:
            times = sorted({r['timeUs'] // 1000 for r in frames})
            e['check'] = {'runner': 'catalog', 'dumpStyle': 'raw', 'samplesMs': (times + [times[-1] + 400])[:max(2, len(times))]}
        manifest['entries'].append(e)
    MANIFEST.write_text(json.dumps(manifest, indent=1, ensure_ascii=False) + '\n')
    print(len(chosen), 'documents;', sum('check' in e for e in manifest['entries'] if e['id'].startswith('old-')), 'checked')

if __name__ == '__main__':
    main()
