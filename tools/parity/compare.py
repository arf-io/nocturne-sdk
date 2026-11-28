"""Compare an old-engine cell dump (JSON) with a new-SDK cell dump (TSV).

Reports glyph agreement, exact-cell agreement and mean foreground color
distance, and writes a side-by-side PNG (old left, new right) drawn from
the cells with one font and cell renderer for both.
"""
import json, sys, math
from PIL import Image, ImageDraw, ImageFont

FONTS = ['/System/Library/Fonts/Menlo.ttc', 'DejaVuSansMono.ttf',
         '/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf',
         '/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf',
         'consola.ttf', 'cour.ttf']

def monospace(size):
    """The first monospace face this machine has, or NOCTURNE_PARITY_FONT."""
    import os
    for path in [os.environ.get('NOCTURNE_PARITY_FONT')] + FONTS:
        if not path:
            continue
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            pass
    return ImageFont.load_default()

def visible(g, f, b):
    """A space shows only its background, so its foreground is not compared."""
    return (g, b, b) if g == 32 else (g, f, b)

def load_old(path):
    d = json.load(open(path)); w, h = d['width'], d['height']
    return w, h, {(i % w, i // w): visible(c[0], c[1], c[2]) for i, c in enumerate(d['cells'])}

def load_new(path):
    cells = {}
    for line in open(path):
        x, y, g, f, b = map(int, line.split()); cells[(x, y)] = visible(g, f, b)
    w = max(x for x, _ in cells) + 1; h = max(y for _, y in cells) + 1
    return w, h, cells

def rgb(v): return ((v >> 16) & 255, (v >> 8) & 255, v & 255)

def draw(cells, w, h, title, cw=8, ch=16):
    font, small = monospace(14), monospace(13)
    img = Image.new('RGB', (w * cw, h * ch + 26), '#0b0f16'); d = ImageDraw.Draw(img)
    d.text((6, 6), title, font=small, fill='#cfd8e6')
    for (x, y), (g, f, b) in cells.items():
        X, Y = x * cw, y * ch + 26
        d.rectangle((X, Y, X + cw - 1, Y + ch - 1), fill=rgb(b))
        if 0x2800 <= g <= 0x28ff:  # draw braille dots geometrically for a font-independent view
            bits = g - 0x2800
            for k, (dx, dy) in enumerate([(0,0),(0,1),(0,2),(1,0),(1,1),(1,2),(0,3),(1,3)]):
                if bits & (1 << k):
                    cx, cy = X + 2 + dx * 4, Y + 2 + dy * 4
                    d.rectangle((cx, cy, cx + 1, cy + 1), fill=rgb(f))
        elif g > 32:
            d.text((X, Y), chr(g), font=font, fill=rgb(f))
    return img

def main(old_path, new_path, out_png, label, skip_rows=''):
    ow, oh, old = load_old(old_path); nw, nh, new = load_new(new_path)
    w, h = min(ow, nw), min(oh, nh)
    skip = {int(r) for r in skip_rows.split(',') if r}
    total = glyph = exact = lit_old = lit_both = 0; dist = 0.0
    for y in range(h):
        if y in skip: continue
        for x in range(w):
            a, b = old[(x, y)], new[(x, y)]; total += 1
            glyph += a[0] == b[0]; exact += a == b
            if a[0] > 32: lit_old += 1
            if a[0] > 32 and a[0] == b[0]:
                lit_both += 1
                fa, fb = rgb(a[1]), rgb(b[1]); dist += math.dist(fa, fb)
    res = {'scene': label, 'cells': total, 'glyph_match': round(glyph / total, 4),
           'exact_cell_match': round(exact / total, 4),
           'lit_cells_old': lit_old, 'lit_glyph_match': round(lit_both / lit_old, 4) if lit_old else None,
           'mean_fg_rgb_distance_on_matching_lit': round(dist / lit_both, 2) if lit_both else None}
    a = draw(old, ow, oh, f'nocturne-tui-sdk 1.0.0 (old engine)  /  {label}')
    b = draw(new, nw, nh, f'nocturne-sdk (new SDK)  /  {label}')
    img = Image.new('RGB', (a.width + b.width + 12, max(a.height, b.height)), '#1b2433')
    img.paste(a, (0, 0)); img.paste(b, (a.width + 12, 0)); img.save(out_png)
    print(json.dumps(res))

if __name__ == '__main__':
    main(*sys.argv[1:])
