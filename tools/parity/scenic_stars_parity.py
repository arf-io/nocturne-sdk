"""The five original landscapes with the old engine's default starfield on
(150 stars, reach 150, seed 2030), against scenic-art --stars 150. The
starfield projects through the landscape's fixed-point raster and is
depth-tested against its depth plane in both. As in scenic_parity.py the
old workbench draws the landscape into a 120 x 36 viewport and covers rows
0 and 35 with chrome; the 34 rows between are scored. Writes
build-parity/scenic-stars-parity.json and docs/gallery/parity/scenic-stars.png."""
import json, subprocess, sys
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OUT, SCENIC_ART as NEW, GALLERY
ROOT = Path(__file__).resolve().parent
OUT.mkdir(parents=True, exist_ok=True)
H, VISIBLE = 36, range(1, 35)
TIMES = [0, 1200, 4000, 9000]
results, tiles = [], []
for scene in ['pearl-cascade', 'copper-causeway', 'red-shift', 'tidal-glass', 'silt']:
    for t in TIMES:
        old_json = OUT / f'old-stars-{scene}-{t}.json'
        subprocess.run([sys.executable, ROOT / 'old_scene.py', scene, '120', '40', str(t * 1000), old_json, 'stars'],
                       check=True, stderr=subprocess.DEVNULL)
        old = json.load(open(old_json)); W = old['width']
        O = {(i % W, i // W): compare.visible(*c[:3]) for i, c in enumerate(old['cells'])}
        tsv = OUT / f'new-stars-{scene}-{t}.tsv'
        subprocess.run([NEW, scene, '--size', f'120x{H}', '--time', str(t), '--stars', '150', '--dump', tsv], check=True)
        _, _, cells = compare.load_new(tsv)
        N = {p: compare.visible(*c) for p, c in cells.items()}
        keys = [(x, y) for (x, y) in N if y in VISIBLE]
        exact = sum(O[p] == N[p] for p in keys)
        bare_json = OUT / f'old-nostars-{scene}-{t}.json'
        subprocess.run([sys.executable, ROOT / 'old_scene.py', scene, '120', '40', str(t * 1000), bare_json],
                       check=True, stderr=subprocess.DEVNULL)
        bare = json.load(open(bare_json))['cells']
        # Cells the starfield changes in the old engine: what this measures.
        stars = sum(1 for (x, y) in keys if O[(x, y)] != compare.visible(*bare[y * W + x][:3]))
        row = {'scene': scene, 'time_ms': t, 'cells': len(keys), 'exact': exact, 'ratio': round(exact / len(keys), 6),
               'cells_changed_by_stars_in_old': stars,
               'first_differences': [{'x': x, 'y': y, 'old': O[(x, y)], 'sdk': N[(x, y)]} for (x, y) in keys if O[(x, y)] != N[(x, y)]][:6]}
        results.append(row); print(json.dumps({k: v for k, v in row.items() if k != 'first_differences'}))
        if t == 4000:
            crop = lambda c: {(x, y - 1): v for (x, y), v in c.items() if y in VISIBLE}
            a = compare.draw(crop(O), 120, 34, f'old (stars on)  /  {scene} at {t} ms')
            b = compare.draw(crop(N), 120, 34, f'SDK (stars on)  /  {scene} at {t} ms')
            tile = Image.new('RGB', (a.width * 2 + 6, a.height), '#1b2433'); tile.paste(a, (0, 0)); tile.paste(b, (a.width + 6, 0))
            tiles.append(tile)
json.dump(results, open(OUT / 'scenic-stars-parity.json', 'w'), indent=1)
tw, th = tiles[0].size
sheet = Image.new('RGB', (tw + 20, len(tiles) * (th + 10) + 10), '#0b0f16')
for i, t in enumerate(tiles): sheet.paste(t, (10, 10 + i * (th + 10)))
GALLERY.mkdir(parents=True, exist_ok=True)
sheet.save(GALLERY / 'scenic-stars.png', optimize=True); print(GALLERY / 'scenic-stars.png', sheet.size)
