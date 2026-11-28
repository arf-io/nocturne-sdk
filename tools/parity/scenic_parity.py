"""Render each original landscape with the old engine and with the new-SDK
scenic-art example, then compare cells. In its default workbench
presentation the old engine draws the landscape into a 120 x 36 viewport
(its effective scene configuration reports that size) and covers row 0 and
row 35 with its chrome and prompt; the comparison uses the 34 rows between.
The starfield is turned off. Writes build-parity/scenic-parity.json."""
import json, subprocess, sys, math
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OUT, SCENIC_ART as NEW
ROOT = Path(__file__).resolve().parent
OUT.mkdir(parents=True, exist_ok=True)
H, VISIBLE = 36, range(1, 35)
results = []
for scene in ['pearl-cascade', 'copper-causeway', 'red-shift', 'tidal-glass', 'silt']:
    for t in [0, 1200, 4000]:
        old_json = OUT / f'old-{scene}-{t}.json'
        subprocess.run([sys.executable, ROOT / 'old_scene.py', scene, '120', '40', str(t * 1000), old_json],
                       check=True, stderr=subprocess.DEVNULL)
        old = json.load(open(old_json)); W = old['width']
        O = {(i % W, i // W): compare.visible(*c[:3]) for i, c in enumerate(old['cells'])}
        row = {'scene': scene, 'time_ms': t}
        for sampler in ['srgb-floor', 'linear']:
            tsv = OUT / f'new-{scene}-{t}-{sampler}.tsv'
            subprocess.run([NEW, scene, '--size', f'120x{H}', '--time', str(t), '--average', sampler,
                            '--dump', tsv], check=True)
            exact = glyph = n = 0; dist = 0.0; lit = 0
            for line in open(tsv):
                x, y, g, f, b = map(int, line.split())
                if y not in VISIBLE: continue
                o = O[(x, y)]; n += 1
                exact += o == compare.visible(g, f, b); glyph += o[0] == g
                if o[0] == g and g > 32:
                    lit += 1; dist += math.dist(compare.rgb(o[1]), compare.rgb(f))
            row[sampler] = {'exact_cell': round(exact / n, 4), 'glyph': round(glyph / n, 4),
                            'mean_fg_distance': round(dist / lit, 2) if lit else 0}
        results.append(row); print(json.dumps(row))
json.dump(results, open(OUT / 'scenic-parity.json', 'w'), indent=1)
