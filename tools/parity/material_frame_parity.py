"""The atlas `material` entry as a whole frame: nocturne-tui-sdk replaying its
recipe (mixed-materials, 160 x 52) against examples/mixed-materials.

Both atlas states (0 and 1.2 s) are replayed exactly as the atlas captured
them and checked against its cell hash; the same recipe is also sampled
across the donuts' 1.6 s reveal and after it. Every one of the 8,320 cells
is scored: glyph, foreground and background, with only the invisible
foreground of a space normalized (compare.visible), and separately with the
old engine's empty upper half blocks normalized as widget_parity.py does.
Writes build-parity/material-frame-parity.json and
docs/gallery/parity/material-frame.png (old left, SDK right)."""
import hashlib, json, os, subprocess, sys
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OLD_SDK, OUT, GALLERY, REPO
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
EXAMPLE = Path(os.environ.get('MIXED_MATERIALS', REPO / 'build-mixed' / 'mixed_materials'))
SWEEP_MS = [0, 100, 200, 400, 600, 800, 1000, 1200, 1400, 1600, 2000, 3000]


def norm(c):
    g, f, b = c
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)


def old_frame(capture, recipe, time_us):
    with NativeScene(seed=2030, library=LIB) as s:
        s.command({'op': 'resize', 'width': capture['width'], 'height': capture['height']})
        for command in recipe['commands']: s.command(command)
        if time_us: s.command({'op': 'pause', 'paused': False})
        s.advance_to(time_us)
        f = s.render()
        return f.width, hashlib.sha256(f.bytes).hexdigest(), [tuple(c[:3]) for c in f.words()]


def main():
    (OUT / 'material').mkdir(parents=True, exist_ok=True)
    captures = [c for c in json.load(open(OLD_SDK / 'docs/current/images/CAPTURES.json'))['captures']
                if c['component'] == 'material']
    recipe = next(r for r in json.load(open(OLD_SDK / 'native/recipes.json'))
                  if r['id'] == captures[0]['request']['recipeId'])
    runs = [(c['state'], c['timeUs'], c) for c in captures] + \
           [(f'sweep-{t}ms', t * 1000, None) for t in SWEEP_MS]
    rows, tiles = [], []
    for label, time_us, capture in runs:
        width, digest, old = old_frame(capture or captures[0], recipe, time_us)
        tsv = OUT / 'material' / f'new-{label}.tsv'
        subprocess.run([EXAMPLE, '--time', str(time_us // 1000), '--dump', tsv], check=True)
        _, _, new = compare.load_new(tsv)
        new = [new[(i % width, i // width)] for i in range(len(old))]
        exact = sum(compare.visible(*a) == compare.visible(*b) for a, b in zip(old, new))
        normalized = sum(norm(a) == norm(b) for a, b in zip(old, new))
        row = {'state': label, 'time_ms': time_us // 1000, 'cells': len(old), 'cells_equal': exact,
               'cells_equal_normalized': normalized,
               'differences': [{'x': i % width, 'y': i // width, 'old': list(a), 'sdk': list(b)}
                               for i, (a, b) in enumerate(zip(old, new)) if norm(a) != norm(b)][:12]}
        if capture: row['old_matches_atlas_hash'] = digest == capture['cellSha256']
        rows.append(row); print(json.dumps({k: v for k, v in row.items() if k != 'differences'}))
        if label in ('default', 'advanced', 'sweep-400ms'):
            cells = lambda frame: {(i % width, i // width): norm(c) for i, c in enumerate(frame)}
            a = compare.draw(cells(old), width, len(old) // width, f'nocturne-tui-sdk / material {label}')
            b = compare.draw(cells(new), width, len(old) // width, f'nocturne-sdk / material {label}')
            tile = Image.new('RGB', (a.width * 2 + 12, a.height), '#1b2433')
            tile.paste(a, (0, 0)); tile.paste(b, (a.width + 12, 0)); tiles.append(tile)
    json.dump(rows, open(OUT / 'material-frame-parity.json', 'w'), indent=1)
    sheet = Image.new('RGB', (tiles[0].width, sum(t.height + 10 for t in tiles)), '#0b0f16')
    y = 0
    for t in tiles: sheet.paste(t, (0, y)); y += t.height + 10
    GALLERY.mkdir(parents=True, exist_ok=True)
    sheet.save(GALLERY / 'material-frame.png', optimize=True)
    print(GALLERY / 'material-frame.png', sheet.size)
    print('frames exact:', sum(r['cells_equal'] == r['cells'] for r in rows), 'of', len(rows))


if __name__ == '__main__':
    main()
