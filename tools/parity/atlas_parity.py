"""Compare the eight original-landscape atlas states (default at 0 s, advanced
at 1.2 s) with examples/scenic-art drawing the same effective configuration.
The old side is replayed from the Gallery recipe and checked against the
atlas cell hash first. Writes build-parity/atlas-parity.json."""
import json, math, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OUT, SCENIC_ART
ROOT = Path(__file__).parent; OUT.mkdir(parents=True, exist_ok=True)
results = []
for scene in ['pearl-cascade', 'copper-causeway', 'tidal-glass', 'silt']:
    for state in ['default', 'advanced']:
        old_json = OUT / f'atlas-{scene}-{state}.json'
        subprocess.run([sys.executable, ROOT / 'old_atlas_scene.py', scene, state, old_json, '--continuous'],
                       check=True, stdout=subprocess.DEVNULL)
        old = json.load(open(old_json)); W = old['width']
        O = {(i % W, i // W): compare.visible(*c[:3]) for i, c in enumerate(old['cells'])}
        row = {'scene': scene, 'state': state, 'old_matches_atlas_hash': old['cellSha256'] == old['atlasCellSha256']}
        # srgb-floor and linear use the original projection into the SDK depth
        # canvas; sdk-raster draws the same art with nt_spatial_rasterize.
        for sampler in ['srgb-floor', 'linear', 'sdk-raster']:
            tsv = OUT / f'atlas-new-{scene}-{state}-{sampler}.tsv'
            route = ['--raster', 'sdk'] if sampler == 'sdk-raster' else ['--average', sampler]
            subprocess.run([SCENIC_ART, scene, '--world', ','.join(map(str, old['world'])),
                            '--detail', ','.join(map(str, old['detail'])), '--time', str(old['timeMs'] or 0),
                            '--dump', tsv] + route, check=True)
            n = exact = glyph = lit = 0; dist = 0.0
            for line in open(tsv):
                x, y, g, f, b = map(int, line.split()); o = O[(x, y)]; n += 1
                exact += o == compare.visible(g, f, b); glyph += o[0] == g
                if o[0] == g and g > 32: lit += 1; dist += math.dist(compare.rgb(o[1]), compare.rgb(f))
            row[sampler] = {'cells': n, 'exact': exact, 'glyph': glyph,
                            'mean_fg_distance': round(dist / lit, 2) if lit else 0}
        results.append(row); print(json.dumps(row))
json.dump(results, open(OUT / 'atlas-parity.json', 'w'), indent=1)
