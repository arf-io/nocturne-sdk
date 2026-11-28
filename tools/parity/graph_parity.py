"""Compare the atlas `graph` component (the work-graph recipe) between
nocturne-tui-sdk and examples/graph-3d, cell by cell, at several times of
its layout transition, and the node positions of both layout families.

Regions scored per frame:
  frame   all 160 x 52 cells.
  graph   the graph view's card clip (rows 1..48, every column), which is
          what the graph component owns: background, stars, edges, cards.
Cells are normalized first: a half block whose foreground equals its
background, and a space, show only the background.

Writes build-parity/graph-parity.json and docs/gallery/parity/graph.png.
usage: graph_parity.py [--skip-layouts]
"""
import hashlib, json, math, os, subprocess, sys
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OLD_SDK, OUT, GALLERY, REPO
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
EXAMPLE = Path(os.environ.get('GRAPH_3D', REPO / 'build-graph3d' / 'graph_3d'))
LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
TIMES = [0, 100000, 250000, 400000, 550000, 700000, 800000, 1200000]
GRAPH_ROWS = range(1, 49)
TILES = {('atlas', 0), ('atlas', 400000), ('atlas', 1200000), ('source', 250000), ('overlap', 1200000),
         ('select', 1250000), ('select', 2200000), ('click', 1400000), ('link', 1750000),
         ('source-select', 1400000), ('source-click', 2200000), ('scroll', 1600000)}

def recipe(name):
    data = json.load(open(OLD_SDK / 'native/recipes.json'))
    def find(o):
        if isinstance(o, dict):
            if o.get('id') == name: return o
            for v in o.values():
                r = find(v)
                if r: return r
        elif isinstance(o, list):
            for v in o:
                r = find(v)
                if r: return r
    return find(data)

SOURCE_LAYOUT = {'op': 'layout', 'profile': 'source', 'dimensions': 3}
NODE_FAMILY = 0x10000000
EXTRA_KINDS = ['depends', 'parent', 'reference', 'produces', 'related']
SELECT_TIMES = [1000000, 1100000, 1250000, 1400000, 1600000, 1900000, 2200000]
CLICK = (90, 35, 1000000)
LINK = (130, 20, 1500000)
DETAIL = '\n'.join(f'Line {i:02d}' for i in range(1, 51))
SCROLLS = [(3, 1200000), (40, 1400000), (-2, 1800000)]
SCROLL_TIMES = [1000000, 1200000, 1300000, 1400000, 1600000, 1800000, 2200000]
# name: (old-engine variation, example flags, times)
SCENES = {
    'atlas': ({}, [], TIMES),
    'source': ({'source': True}, ['--source'], TIMES),
    'overlap': ({'overlap': True}, ['--overlap'], TIMES),
    'select': ({'select': (3, 1000000)}, ['--select', '3@1000000'], SELECT_TIMES),
    'click': ({'click': CLICK}, ['--click', f'{CLICK[0]},{CLICK[1]}@{CLICK[2]}'], SELECT_TIMES),
    # Select node 3, then click its child's label in the inspector.
    'link': ({'select': (3, 1000000), 'click': LINK}, ['--select', '3@1000000', '--click', f'{LINK[0]},{LINK[1]}@{LINK[2]}'],
             [1500000, 1600000, 1750000, 1900000, 2100000, 2400000, 2600000]),
    'source-select': ({'source': True, 'select': (3, 1000000)}, ['--source', '--select', '3@1000000'], SELECT_TIMES),
    'source-click': ({'source': True, 'click': (104, 30, 1000000)}, ['--source', '--click', '104,30@1000000'],
                     SELECT_TIMES),
    # Node 8 with 50 lines of detail, selected, its inspector scrolled down,
    # past its end (clamped) and back.
    'scroll': ({'detail': 8, 'select': (8, 1000000), 'scrolls': SCROLLS},
               ['--detail', '8', '--select', '8@1000000'] + [a for rows, at in SCROLLS for a in ('--scroll', f'{rows}@{at}')],
               SCROLL_TIMES),
}

def old_frame(time_us, source=False, overlap=False, select=None, click=None, detail=None, scrolls=()):
    """Replay the recipe as the atlas capture does: reset, 160 x 52, commands,
    play. source swaps its layout command for the packed (source) profile;
    overlap adds one edge 3 -> 4 of each remaining kind after the recipe's
    edges; select issues a select command at a time; click presses the
    primary button on a cell at a time, after rendering the frame it hits."""
    with NativeScene(library=LIB, seed=2030) as s:
        s.command({'op': 'resize', 'width': 160, 'height': 52})
        for c in recipe('work-graph')['commands']:
            if c['op'] == 'edge' and detail and c['from'] == 1 and c['to'] == 2:
                s.command({'op': 'node', 'id': detail, 'detail': DETAIL})
            if c['op'] == 'layout' and overlap:
                for kind in EXTRA_KINDS:
                    s.command({'op': 'edge', 'from': 3, 'to': 4, 'kind': kind})
            s.command(SOURCE_LAYOUT if source and c['op'] == 'layout' else c)
        if time_us:
            s.command({'op': 'pause', 'paused': False})
        if select and select[1] <= time_us:
            s.advance_to(select[1])
            s.command({'op': 'select', 'id': select[0]})
        if click and click[2] <= time_us:
            s.advance_to(click[2])
            s.render()
            for phase in ('down', 'up'):
                s.command({'op': 'pointer', 'x': click[0], 'y': click[1], 'phase': phase, 'button': 0})
        for rows, at in scrolls:
            if at <= time_us:
                s.advance_to(at)
                s.command({'op': 'inspector-scroll', 'rows': rows})
        s.advance_to(time_us)
        f = s.render()
        words = f.words()
        return f.width, f.height, [w[:3] for w in words], hashlib.sha256(f.bytes).hexdigest(), [w[3] for w in words]

def norm(c):
    g, f, b = c
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)

def score(old, new, cells):
    exact = sum(old[p] == new[p] for p in cells)
    glyph = sum(old[p][0] == new[p][0] for p in cells)
    return {'cells': len(cells), 'exact': exact, 'glyph': glyph, 'exact_ratio': round(exact / len(cells), 6)}

def main():
    OUT.mkdir(parents=True, exist_ok=True)
    atlas = json.load(open(OLD_SDK / 'docs/current/images/CAPTURES.json'))
    hashes = {c['timeUs']: c['cellSha256'] for c in atlas['captures'] if c['component'] == 'graph'}
    rows, tiles = [], []
    picked = [a[8:] for a in sys.argv if a.startswith('--scene=')]
    for scene, (variation, flags, times) in SCENES.items():
      if picked and scene not in picked: continue
      for t in times:
        source = scene == 'source'
        w, h, words, digest, ids = old_frame(t, **variation)
        old = {(i % w, i // w): norm(c) for i, c in enumerate(words)}
        tsv = OUT / f'graph-new-{scene}-{t}.tsv'
        hits_path = OUT / f'graph-hits-{scene}-{t}.tsv'
        subprocess.run([EXAMPLE, 'frame', str(t), '--dump', tsv, '--hits', hits_path] + flags, check=True)
        _, _, raw = compare.load_new(tsv)
        new = {p: norm(c) for p, c in raw.items()}
        frame = [(x, y) for y in range(h) for x in range(w)]
        graph = [(x, y) for y in GRAPH_ROWS for x in range(w)]
        diff = [p for p in frame if old[p] != new[p]]
        # The old engine stamps every card cell with its node; the view's hit test must agree.
        hits = agree = 0
        for line in open(hits_path):
            x, y, kind, ident = map(int, line.split())
            old_id = ids[y * w + x]
            old_node = old_id & 0xffff if old_id & 0xff000000 == NODE_FAMILY else 0
            new_node = ident if kind == 1 else 0
            hits += 1; agree += old_node == new_node
        row = {'scene': scene, 'time_us': t, 'old_cell_sha256': digest,
               'atlas_cell_sha256': hashes.get(t) if scene == 'atlas' else None,
               'frame': score(old, new, frame), 'graph': score(old, new, graph),
               'node_hits': {'cells': hits, 'agree': agree},
               'mismatches': [{'cell': p, 'old': old[p], 'new': new[p]} for p in diff[:12]]}
        rows.append(row)
        print(json.dumps({k: row[k] for k in ('scene', 'time_us', 'frame', 'graph', 'node_hits')}))
        if (scene, t) in TILES:
            a = compare.draw(old, w, h, f'old  /  graph {scene}  t={t / 1e6:.2f}s', cw=6, ch=12)
            b = compare.draw(new, w, h, f'SDK  /  graph {scene}  t={t / 1e6:.2f}s', cw=6, ch=12)
            tile = Image.new('RGB', (a.width * 2 + 8, a.height), '#1b2433')
            tile.paste(a, (0, 0)); tile.paste(b, (a.width + 8, 0)); tiles.append(tile)
    result = {'frames': rows}
    if '--skip-layouts' not in sys.argv:
        import graph_layouts
        result['layouts'] = [graph_layouts.compare(case) for case in graph_layouts.cases()]
        bad = [r for r in result['layouts'] if r.get('printed_equal') != r.get('nodes') or r.get('bit_equal') != r.get('nodes')]
        print(json.dumps({'layout_cases': len(result['layouts']), 'not_bit_equal': [r['case'] for r in bad]}))
    json.dump(result, open(OUT / 'graph-parity.json', 'w'), indent=1)
    tw, th = tiles[0].size
    sheet = Image.new('RGB', (tw + 20, len(tiles) * (th + 10) + 10), '#0b0f16')
    for i, t in enumerate(tiles):
        sheet.paste(t, (10, 10 + i * (th + 10)))
    GALLERY.mkdir(parents=True, exist_ok=True)
    sheet.save(GALLERY / 'graph.png', optimize=True)
    print(GALLERY / 'graph.png', sheet.size)

if __name__ == '__main__':
    main()
