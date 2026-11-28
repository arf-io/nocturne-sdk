"""Replay old engine command sequences through NtScene and the catalog
vocabulary (catalog_run), and compare the whole frame with the old engine.

Every cell of the screen is compared as (glyph scalar, fg RGB, bg RGB) with
compare.visible only (a space's foreground is not compared). Nothing is
excluded. The old render of an atlas state must hash to its capture.

usage: catalog_parity.py [--group atlas] [--only SUBSTRING]
Writes build-parity/catalog-parity.json, contact sheets
docs/gallery/parity/catalog-<group>.png, and the results table in
docs/parity/CATALOG.md (between the parity markers).
"""
import argparse, hashlib, json, os, subprocess, sys
from concurrent.futures import ProcessPoolExecutor
from tempfile import TemporaryDirectory
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare, catalog_sources
from paths import OLD_SDK, OUT, GALLERY, REPO
RUNNER = Path(os.environ.get('CATALOG_RUN', REPO / 'build-catalog' / 'catalog_run'))
DOC = REPO / 'docs' / 'parity' / 'CATALOG.md'
WORK = OUT / 'catalog'

def old_render(item):
    try:
        return _old_render(item)
    except Exception as e:
        return None, None, None, 'old engine rejected the sequence: ' + str(e)

def _old_render(item):
    sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
    from nocturne_native import NativeScene
    lib = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
    with NativeScene(seed=item['seed'], library=lib) as s:
        if item.get('modelRecords'):
            import base64
            s.set_model_records(base64.b64decode(item['modelRecords']))
        for c in item['commands']:
            s.command(c)
        for a in item['actions']:
            if a['timeUs'] <= item['timeUs']:
                s.advance_to(a['timeUs']); s.command(a['command'])
        s.advance_to(item['timeUs'])
        f = s.render()
        return f.width, f.height, [tuple(w[:3]) for w in f.words()], hashlib.sha256(f.bytes).hexdigest()

def name(item):
    return f"{item['group']}-{item['entry']}-{item['state']}-{item['timeUs']}".replace('/', '-')

def new_render(item):
    doc = WORK / (name(item) + '.json'); tsv = WORK / (name(item) + '.tsv')
    json.dump({'seed': item['seed'], 'timeUs': item['timeUs'], 'commands': item['commands'], 'actions': item['actions'],
               **({'modelRecords': item['modelRecords']} if item.get('modelRecords') else {})}, open(doc, 'w'))
    run = subprocess.run([RUNNER, doc, '--dump', tsv], capture_output=True, text=True)
    if run.returncode:
        return None, run.stderr.strip().splitlines()[0] if run.stderr.strip() else f'exit {run.returncode}'
    return compare.load_new(tsv), None

def score(item, old):
    w, h, cells, digest = old
    if w is None:
        return {'group': item['group'], 'entry': item['entry'], 'state': item['state'], 'timeUs': item['timeUs'], 'size': [0, 0],
                'cells': 0, 'equal': 0, 'source': item['source'], 'captureMatch': None, 'error': digest}, {}, None
    new, error = new_render(item)
    o = {(i % w, i // w): compare.visible(*c) for i, c in enumerate(cells)}
    row = {'group': item['group'], 'entry': item['entry'], 'state': item['state'], 'timeUs': item['timeUs'],
           'size': [w, h], 'cells': w * h, 'source': item['source'],
           'captureMatch': None if not item.get('capture') else digest == item['capture']}
    if error:
        row.update(equal=0, error=error)
        return row, o, None
    nw, nh, n = new
    row['equal'] = sum(1 for p, c in o.items() if n.get(p) == c)
    if (nw, nh) != (w, h): row['error'] = f'size {nw}x{nh}, old {w}x{h}'
    return row, o, n

def sheet(group, tiles):
    if not tiles:
        return
    cols = 2
    tw = max(size[0] for _, size in tiles)
    th = max(size[1] for _, size in tiles)
    img = Image.new('RGB', (cols * tw + (cols + 1) * 10, ((len(tiles) + cols - 1) // cols) * (th + 10) + 10), '#0b0f16')
    for i, (path, _) in enumerate(tiles):
        with Image.open(path) as frame:
            img.paste(frame, (10 + (i % cols) * (tw + 10), 10 + (i // cols) * (th + 10)))
    GALLERY.mkdir(parents=True, exist_ok=True)
    img.save(GALLERY / f'catalog-{group}.png', optimize=True)
    img.close()

def tile(row, o, n):
    w, h = row['size']
    label = f"{row['entry']} {row['state']} {row['timeUs'] // 1000} ms: {row['equal']}/{row['cells']}"
    a = compare.draw(o, w, h, 'old / ' + label, cw=4, ch=8)
    b = compare.draw(n or {}, w, h, 'catalog / ' + label, cw=4, ch=8)
    t = Image.new('RGB', (a.width + b.width + 6, a.height), '#1b2433'); t.paste(a, (0, 0)); t.paste(b, (a.width + 6, 0))
    return t

def compare_item(task):
    item, tile_dir = task
    row, old_cells, new_cells = score(item, old_render(item))
    if tile_dir is None or not row['cells']:
        return row, None
    path = Path(tile_dir) / (name(item) + '.png')
    with tile(row, old_cells, new_cells) as frame:
        frame.save(path)
        return row, (path, frame.size)

def table(rows):
    out = ['| Group | Entry | State | Time (ms) | Size | Cells equal | Capture hash | Note |', '|---|---|---|---|---|---|---|---|']
    for r in rows:
        cap = '-' if r['captureMatch'] is None else ('match' if r['captureMatch'] else 'DIFFERS')
        pct = f"{r['equal']}/{r['cells']} ({100 * r['equal'] / r['cells']:.2f}%)" if r['cells'] else '-'
        out.append(f"| {r['group']} | {r['entry']} | {r['state']} | {r['timeUs'] // 1000} | {r['size'][0]}x{r['size'][1]} | {pct} | {cap} | {r.get('error', '')} |")
    return '\n'.join(out)

def main():
    group_names = ('atlas', 'atlas-withheld', 'widget-variations', 'effects', 'projects',
                   'world-variations', 'screen-variations', 'window-variations', 'simulation')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--group', help='comma-separated catalogue groups', default=','.join(group_names))
    parser.add_argument('--only', help='only compare cases whose name contains this text')
    parser.add_argument('--require-exact', action='store_true',
                        help='fail if any selected frame, dimensions or reference capture differs')
    args = parser.parse_args()
    groups = args.group.split(',')
    if unknown := set(groups) - set(group_names):
        parser.error('unknown group(s): ' + ', '.join(sorted(unknown)))
    only = args.only
    items = [i for i in catalog_sources.items(groups) if not only or only in name(i)]
    if not items:
        parser.error('no frames matched the selection')
    WORK.mkdir(parents=True, exist_ok=True)
    rows = []
    tiles = {group: [] for group in groups}
    jobs = max(1, int(os.environ.get('NOCTURNE_JOBS', '8')))
    with TemporaryDirectory(prefix='catalog-tiles-', dir=WORK) as tile_dir:
        with ProcessPoolExecutor(max_workers=jobs) as pool:
            tasks = ((item, None if only else tile_dir) for item in items)
            for row, image in pool.map(compare_item, tasks):
                rows.append(row)
                if image is not None:
                    tiles[row['group']].append(image)
        for group, images in tiles.items():
            sheet(group, images)
    for r in rows:
        if r['equal'] != r['cells'] or r['captureMatch'] is False:
            print(json.dumps(r))
    path = OUT / 'catalog-parity.json'
    previous = json.load(open(path)) if path.exists() else {'rows': []}
    updated = {(r['group'], r['entry'], r['state'], r['timeUs']) for r in rows}
    if only:
        keep = [r for r in previous['rows'] if (r['group'], r['entry'], r['state'], r['timeUs']) not in updated]
    else:
        # A full group run also retires fixtures that were removed from its source.
        keep = [r for r in previous['rows'] if r['group'] not in groups]
    allrows = sorted(keep + rows, key=lambda r: (r['group'], r['entry'], r['state'], r['timeUs']))
    summary = {g: {'items': sum(r['group'] == g for r in allrows), 'exact': sum(r['group'] == g and r['cells'] > 0 and r['equal'] == r['cells'] for r in allrows),
                   'cells': sum(r['cells'] for r in allrows if r['group'] == g), 'equal': sum(r['equal'] for r in allrows if r['group'] == g)}
               for g in sorted({r['group'] for r in allrows})}
    json.dump({'summary': summary, 'rows': allrows}, open(path, 'w'), indent=1)
    print(json.dumps(summary))
    text = DOC.read_text()
    if '<!-- parity:begin -->' in text:
        head, rest = text.split('<!-- parity:begin -->', 1)
        lines = [f"- **{g}**: {s['exact']} of {s['items']} frames exact; {s['equal']} of {s['cells']} cells equal." for g, s in summary.items()]
        DOC.write_text(head + '<!-- parity:begin -->\n' + '\n'.join(lines) + '\n\n' + table(allrows) + '\n<!-- parity:end -->' +
                       rest.split('<!-- parity:end -->', 1)[1])

    if args.require_exact:
        return int(any(r.get('error') or r['equal'] != r['cells'] or r['captureMatch'] is False for r in rows))
    return 0

if __name__ == '__main__':
    sys.exit(main())
