"""Compare the 18 old widget kinds (old_widgets.py dumps) with the stock-component
widget-sheet example. Cells are normalized first: the old engine fills empty
cells with an upper half block whose foreground equals its background, which
is visually a space. Writes build-parity/widget-parity.json and a contact
sheet at docs/gallery/parity/widgets.png."""
import json, os, subprocess, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OUT, GALLERY, REPO
SHEET = Path(os.environ.get('WIDGET_SHEET', REPO / 'build-widgets' / 'widget_sheet'))
SIZE = {'text': (60, 3), 'box': (60, 10), 'rule': (60, 3), 'button': (60, 3), 'item': (60, 3),
        'cursor': (2, 2), 'progress': (60, 10), 'bars': (60, 10), 'pie': (28, 12), 'donut': (28, 12),
        'scatter': (60, 10), 'line': (60, 10), 'digits': (30, 10), 'edge': (60, 10), 'checkbox': (60, 3),
        'radio': (60, 3), 'select': (60, 3), 'scrollbar': (2, 12)}
KINDS = ['text', 'box', 'rule', 'button', 'item', 'cursor', 'progress', 'bars', 'pie', 'donut',
         'scatter', 'line', 'digits', 'edge', 'checkbox', 'radio', 'select', 'scrollbar']

def norm(c):
    g, f, b = c
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)

def region(cells):
    return {(x, y): norm(c) for (x, y), c in cells.items() if 1 <= y <= 19}

results, tiles = [], []
for kind in KINDS:
    row = {'kind': kind}
    for state in ['default', 'active']:
        w, h, old = compare.load_old(OUT / 'widgets' / f'{kind}-{state}.json')
        tsv = OUT / 'widgets' / f'new-{kind}-{state}.tsv'
        subprocess.run([SHEET, kind, state, '--dump', tsv], check=True)
        _, _, new = compare.load_new(tsv)
        o, n = region(old), region(new)
        ink_o = {p for p, c in o.items() if c[0] != 32}; ink_n = {p for p, c in n.items() if c[0] != 32}
        w0, h0 = SIZE[kind]
        rect = [(x, y) for y in range(5, 5 + h0) for x in range(8, 8 + w0)]
        row[state] = {
            # Scored inside the widget rectangle only, so empty screen does not count.
            'rect_cells_equal': round(sum(o[p] == n[p] for p in rect) / len(rect), 4),
            'outside_rect_equal': all(o[p] == n[p] for p in o if p not in set(rect)),
            # Intersection over union of non-space cells; None when neither side has ink.
            'ink_overlap': round(len(ink_o & ink_n) / len(ink_o | ink_n), 4) if ink_o | ink_n else None,
        }
        if state == 'active':
            crop = lambda cells: {(x, y - 3): c for (x, y), c in cells.items() if 3 <= y < 19}
            a = compare.draw(crop(o), 72, 16, f'old  /  {kind}')
            b = compare.draw(crop(n), 72, 16, f'SDK  /  {kind}')
            tile = Image.new('RGB', (a.width * 2 + 6, a.height), '#1b2433')
            tile.paste(a, (0, 0)); tile.paste(b, (a.width + 6, 0)); tiles.append(tile)
    results.append(row); print(json.dumps(row))
json.dump(results, open(OUT / 'widget-parity.json', 'w'), indent=1)
cols = 2; tw, th = tiles[0].size
sheet = Image.new('RGB', (cols * tw + (cols + 1) * 10, ((len(tiles) + cols - 1) // cols) * (th + 10) + 10), '#0b0f16')
for i, t in enumerate(tiles):
    sheet.paste(t, (10 + (i % cols) * (tw + 10), 10 + (i // cols) * (th + 10)))
GALLERY.mkdir(parents=True, exist_ok=True)
sheet.save(GALLERY / 'widgets.png', optimize=True); print(GALLERY / 'widgets.png', sheet.size)
