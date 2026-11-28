"""Side-by-side gallery stills: the old engine (left) and examples/scenic-art
through nt_cell_sample (right). Both sides are cell dumps drawn by one Python
cell renderer (compare.draw), not terminal screenshots.

Pearl Cascade, Copper Causeway, Tidal Glass and Silt use the atlas
"advanced" state (run atlas_parity.py first). Red Shift has no atlas entry,
so it uses the default-configuration run (run scenic_parity.py first)."""
import json, sys
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent)); import compare
from paths import OUT, GALLERY as GAL
GAL.mkdir(parents=True, exist_ok=True)
TITLES = {'pearl-cascade': 'Pearl Cascade', 'copper-causeway': 'Copper Causeway',
          'tidal-glass': 'Tidal Glass', 'silt': 'Silt', 'red-shift': 'Red Shift'}

def pair(old, new, w, h, title):
    a = compare.draw(old, w, h, f'nocturne-tui-sdk 1.0.0  /  {title}')
    b = compare.draw(new, w, h, f'nocturne-sdk, scenic-art on the SDK depth canvas  /  {title}')
    img = Image.new('RGB', (a.width + b.width + 12, a.height), '#1b2433')
    img.paste(a, (0, 0)); img.paste(b, (a.width + 12, 0)); return img

for scene, title in TITLES.items():
    if scene == 'red-shift':
        d = json.load(open(OUT / 'old-red-shift-1200.json')); w = d['width']
        # Rows 1 to 34 of the 36-row viewport; the old chrome covers the other two.
        old = {(i % w, i // w - 1): compare.visible(*c[:3]) for i, c in enumerate(d['cells']) if 1 <= i // w < 35}
        _, _, new = compare.load_new(OUT / 'new-red-shift-1200-srgb-floor.tsv'); h = 34
        new = {(x, y - 1): c for (x, y), c in new.items() if 1 <= y < 35}
        label = f'{title}  /  default configuration  /  1.2 s'
    else:
        w, h, old = compare.load_old(OUT / f'atlas-{scene}-advanced.json')
        _, _, new = compare.load_new(OUT / f'atlas-new-{scene}-advanced-srgb-floor.tsv')
        label = f'{title}  /  atlas state "advanced"  /  1.2 s'
    pair(old, new, w, h, label).save(GAL / f'{scene}.png', optimize=True)
    print(GAL / f'{scene}.png')
