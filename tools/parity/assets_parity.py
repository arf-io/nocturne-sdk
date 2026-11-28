"""Old engine against SDK for the ASSETS stream: cell art, materials on a
widget over time, TheDraw and TrueType lettering, palettes, and the
`cell-art` / `material` atlas states.

  assets_parity.py   (env: NOCTURNE_TUI_SDK, ASSET_LAB, NUMERIC_TEST,
                      CELL_ART_TEST, MATERIAL_TEST, PALETTE_TEST)

Both sides read one definition: examples/asset-lab prints the original
engine's commands (`asset_lab old ...`) for every scene it renders. The old
side is replayed through the native library; cells are normalized as in
widget_parity.py (an upper half block whose ink equals its background is a
space). Scores: every cell of the scene outside the original's status and
prompt rows, and the art or widget rectangle alone. Also runs the decoder
and math oracles (numeric, ANSI, tracks/OKLCH), the TheDraw pipeline check
against tdfiglet's layout feeding the original ANSI importer, and TrueType
coverage against FreeType. Writes build-parity/assets-parity.json and
docs/gallery/parity/assets.png, materials.png.
"""
import hashlib, io, json, os, subprocess, sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OLD_SDK, OUT, GALLERY, REPO
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
sys.path.insert(0, str(OLD_SDK / 'integrations'))
from tdfiglet_bridge import parseAnsi

LAB = Path(os.environ.get('ASSET_LAB', REPO / 'build-asset-lab' / 'asset_lab'))
BUILD = REPO / 'build'
LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
PALETTES = OLD_SDK / 'native/palettes.json'
TIMES = [0, 400000, 1200000, 3000000]
work = OUT / 'assets'; work.mkdir(parents=True, exist_ok=True)

def lab(*args, capture=True):
    return subprocess.run([str(LAB), *map(str, args)], check=True, capture_output=capture, text=True).stdout

def old_render(commands, time_us):
    with NativeScene(library=LIB) as s:
        for command in commands: s.command(command)
        s.advance_to(time_us)
        f = s.render()
        return f.width, f.height, {(i % f.width, i // f.width): tuple(c[:3]) for i, c in enumerate(f.words())}

def norm(c):
    g, f, b = c
    return (32, b, b) if g == 32 or (g == 0x2580 and f == b) else (g, f, b)

def score(old, new, w, h, rect):
    """Cells equal over the scene without the original's chrome rows (the
    status row and the prompt rows from h - 4), and inside rect."""
    rows = range(1, h - 4)
    scene = [(x, y) for y in rows for x in range(w)]
    inside = [(x, y) for (x, y) in scene if rect[0] <= x < rect[2] and rect[1] <= y < rect[3]]
    diff = [p for p in scene if norm(old[p]) != norm(new[p])]
    return {'scene_cells_equal': f'{len(scene) - len(diff)}/{len(scene)}',
            'rect_cells_equal': f'{sum(norm(old[p]) == norm(new[p]) for p in inside)}/{len(inside)}',
            'differing': [{'x': x, 'y': y, 'old': '%x %06x %06x' % old[(x, y)], 'sdk': '%x %06x %06x' % new[(x, y)]}
                          for x, y in diff[:6]]}

def run_scene(name, sdk_args, old_args, time_us, rect):
    tsv = work / f'{name}.tsv'
    lab(*sdk_args, '--dump', tsv)
    commands = json.loads(lab('old', *old_args))
    w, h, old = old_render(commands, time_us)
    _, _, new = compare.load_new(tsv)
    result = score(old, new, w, h, rect)
    return result, (old, new, w, h)

def tile(old, new, w, h, label, rows=None):
    top, bottom = rows or (1, h - 4)
    crop = lambda cells: {(x, y - top): norm(c) for (x, y), c in cells.items() if top <= y < bottom}
    a = compare.draw(crop(old), w, bottom - top, f'old  /  {label}')
    b = compare.draw(crop(new), w, bottom - top, f'SDK  /  {label}')
    t = Image.new('RGB', (a.width * 2 + 6, a.height), '#1b2433')
    t.paste(a, (0, 0)); t.paste(b, (a.width + 6, 0))
    return t

def sheet(tiles, path, columns=2):
    tw = max(t.width for t in tiles); th = max(t.height for t in tiles)
    out = Image.new('RGB', (columns * tw + (columns + 1) * 10, ((len(tiles) + columns - 1) // columns) * (th + 10) + 10), '#0b0f16')
    for i, t in enumerate(tiles):
        out.paste(t, (10 + (i % columns) * (tw + 10), 10 + (i // columns) * (th + 10)))
    GALLERY.mkdir(parents=True, exist_ok=True)
    out.save(path, optimize=True)
    return out.size

# TheDraw layout as tdfiglet printed it, transcribed from its printstr,
# printrow, printcolor and readchar (tat3r/tdfiglet, BSD-3-Clause, Trollforge),
# read back by the original importer: the pipeline that fed the original
# engine. It covers color fonts only, as upstream tdfiglet does.
def tdfiglet_ansi(font_bytes, text, subfont=0):
    b = font_bytes; at = 20; fonts = []
    while at + 4 <= len(b) and b[at:at + 4] == b'\x55\xaa\x00\xff':
        size = b[at + 23] | b[at + 24] << 8
        fonts.append((at, size)); at += 213 + size
    base, _ = fonts[subfont]
    kind, spacing = b[base + 21], b[base + 22]
    if kind != 2: raise ValueError('tdfiglet draws color fonts only')
    data = b[base + 213:]
    offset = lambda ch: b[base + 25 + 2 * (ord(ch) - 33)] | b[base + 26 + 2 * (ord(ch) - 33)] << 8
    font_height = max(data[offset(chr(c)) + 1] for c in range(33, 127) if offset(chr(c)) != 0xffff)
    def glyph(ch):
        p = offset(ch); width, height = data[p], data[p + 1]; p += 2
        cells = [[(' ', 0)] * width for _ in range(font_height)]; row = col = 0
        while data[p]:
            c = data[p]; p += 1
            if c == 13: row += 1; col = 0; continue
            color = data[p]; p += 1
            cells[row][col] = (' ' if c < 0x20 else bytes([c]).decode('cp437'), color); col += 1
        return width, height, cells
    fg = [30, 34, 32, 36, 31, 35, 33, 37, 90, 94, 92, 96, 91, 95, 93, 97]; bg = [40, 44, 42, 46, 41, 45, 43, 47]
    glyphs = [glyph(ch) for ch in text if 33 <= ord(ch) <= 126 and offset(ch) != 0xffff]
    out = ''
    for row in range(max(g[1] for g in glyphs)):
        for width, _, cells in glyphs:
            last = None
            for i in range(width):
                ch, color = cells[row][i]
                if i == 0 or color != last:
                    out += f'\x1b[{fg[color & 15]};{bg[(color & 0xf0) >> 4]}m'; last = color
                out += ch
            out += '\x1b[0m' + '\x1b[0m' + ' ' * spacing
        out += '\x1b[0m\n'
    return out

def main():
    results = {'stream': 'ASSETS', 'old_engine': str(LIB.name)}
    asset_tiles, material_tiles = [], []

    # Cell art over half blocks, braille, a full block and text.
    rows = []
    for opacity in [1, .75, .5, .25, 0]:
        r, cells = run_scene(f'cell-art-{opacity}', ['cell-art', opacity], ['cell-art', opacity], 0, (2, 2, 9, 5))
        rows.append({'opacity': opacity, **r}); print('cell-art', opacity, r['scene_cells_equal'], r['rect_cells_equal'])
        if opacity in (1, .5, .25): asset_tiles.append(tile(*cells, f'cell art at {opacity}', (1, 7)))
    results['cell_art'] = rows

    # Art below (background layer) and above the original 0.3-alpha text
    # widget. These expose the SDK surface compositor, not the art: the
    # original mixes a translucent fill in encoded sRGB with nrMix and
    # flattens a half block's ink into the background when a glyph replaces
    # it; the SDK surface blends in linear light and keeps only the
    # background.
    rows = []
    for layer in ['background', 'overlay']:
        r, cells = run_scene(f'art-widget-{layer}', ['art-widget', layer], ['art-widget', layer], 0, (8, 5, 68, 8))
        rows.append({'layer': layer, **r}); print('art and widget', layer, r['scene_cells_equal'], r['rect_cells_equal'])
        asset_tiles.append(tile(*cells, f'art {layer} the 0.3 widget fill', (3, 10)))
    results['cell_art_with_widget'] = rows

    # The `cell-art` atlas entry's subject without its withheld recipe: cell
    # art as a whole screen's background (or overlay) layer behind the
    # 0.3-alpha text widget, the header and the stock prompt, fading and
    # sliding over time. Every cell of the frame is scored, chrome included.
    rows = []
    for layer in ['background', 'overlay']:
        for t in [0, 600000, 1200000]:
            tsv = work / f'art-screen-{layer}-{t}.tsv'
            lab('art-screen', layer, t, '--dump', tsv)
            w, h, old = old_render(json.loads(lab('old', 'art-screen', layer, t)), t)
            _, _, new = compare.load_new(tsv)
            diff = [(x, y) for y in range(h) for x in range(w) if norm(old[(x, y)]) != norm(new[(x, y)])]
            rows.append({'layer': layer, 'timeUs': t, 'frame_cells_equal': f'{w * h - len(diff)}/{w * h}'})
            print('art screen', layer, t, rows[-1]['frame_cells_equal'])
            if t == 600000: asset_tiles.append(tile(old, new, w, h, f'art screen, {layer} layer @0.6s', (0, h)))
    results['cell_art_screens'] = rows

    # Materials on widgets at several times, painted by the material hook
    # on a running tree: every material on the text widget's label, and
    # the pattern materials also on the rule.
    rows = []
    names = lab('materials').split()
    for name in names:
        extra = ['--palettes', PALETTES] if name.startswith('pattern-') else []
        for widget in (['text', 'rule'] if name.startswith('pattern-') else ['text']):
            entry = {'material': name, 'widget': widget}
            for t in TIMES:
                r, cells = run_scene(f'material-{name}-{widget}-{t}', ['material', name, t, *extra, '--widget', widget],
                                     ['material', name, *extra, '--widget', widget], t, (8, 5, 68, 8))
                entry[str(t)] = r
                if t == 1200000 and (widget == 'rule' or not name.startswith('pattern-') or name == 'pattern-plasma'):
                    material_tiles.append(tile(*cells, f'{name} on {widget} @1.2s', (3, 10)))
            rows.append(entry)
            print('material', name, widget, [entry[str(t)]['rect_cells_equal'] for t in TIMES])
    results['materials'] = rows

    # Pattern materials as SDK data (NtPaintField + NtPaletteRamp) instead of
    # the callback, where a field has the same geometry.
    rows = []
    for name in ['pattern-solid', 'pattern-linear', 'pattern-concentric', 'pattern-diamond', 'pattern-chevrons']:
        entry = {'material': name, 'path': 'SDK fields'}
        for t in TIMES:
            r, _ = run_scene(f'data-{name}-{t}', ['material', name, t, '--palettes', PALETTES, '--widget', 'rule', '--data'],
                             ['material', name, '--palettes', PALETTES, '--widget', 'rule'], t, (8, 5, 68, 8))
            entry[str(t)] = r['rect_cells_equal']
            entry.setdefault('examples', r['differing'][:2])
        rows.append(entry)
        print('data', name, [entry[str(t)] for t in TIMES])
    results['pattern_fields'] = rows

    # Lettering: SDK cells drawn by the SDK and by the original cell-art op.
    for kind, text in [('tdf', 'NOCTURNE'), ('ttf', 'ARF')]:
        commands = json.loads(lab('old', kind, text))
        art = commands[-1]
        r, cells = run_scene(f'{kind}-{text}', [kind, text], [kind, text], 0,
                             (2, 2, 2 + art['width'], 2 + art['height']))
        results[kind] = {'text': text, **r}
        asset_tiles.append(tile(*cells, f'{kind.upper()} "{text}"', (1, 2 + art['height'] + 1)))
        print(kind, r['scene_cells_equal'], r['rect_cells_equal'])

    # TheDraw: SDK lettering against tdfiglet's layout through the importer.
    font = work / 'lab.tdf'; lab('write-tdf', font)
    expected = parseAnsi(tdfiglet_ansi(font.read_bytes(), 'NOCTURNE'))
    art = json.loads(lab('old', 'tdf', 'NOCTURNE'))[-1]
    sdk = [word for cell in art['cells'] for word in [*cell, 0]]
    same = sum(a == b for a, b in zip(sdk, expected['cells']))
    results['tdf_pipeline'] = {'against': 'tdfiglet layout + original parseAnsi',
                               'size_equal': (art['width'], art['height']) == (expected['width'], expected['height']),
                               'cells_equal': f"{sum(sdk[i:i + 4] == expected['cells'][i:i + 4] for i in range(0, len(sdk), 4))}/{len(sdk) // 4}"
                               if len(sdk) == len(expected['cells']) else 'size differs'}
    print('tdf pipeline', results['tdf_pipeline'])

    # TrueType coverage against FreeType, glyph by glyph at the same em size
    # and pen position (Pillow rounds pen advances, so whole strings would
    # differ by placement, not by rasterization).
    ttf = work / 'lab.ttf'; lab('write-ttf', ttf)
    face = ImageFont.truetype(io.BytesIO(ttf.read_bytes()), 32, layout_engine=ImageFont.Layout.BASIC)
    totals = [0, 0, 0, 0]
    for letter in 'ABCDEFGHIJKLMNOPQRSTUVWXYZ':
        ours = {tuple(map(int, line.split())) for line in lab('coverage', letter).splitlines()}
        image = Image.new('L', (60, 40), 0)
        ImageDraw.Draw(image).text((2, 34), letter, font=face, fill=255, anchor='ls')
        theirs = {(x, y) for y in range(40) for x in range(60) if image.getpixel((x, y)) >= 128}
        for i, n in enumerate([len(ours), len(theirs), len(ours & theirs), len(ours | theirs)]): totals[i] += n
    results['ttf_coverage'] = {'against': 'FreeType 2 via Pillow, coverage >= 0.5, A-Z one glyph at a time',
                               'sdk_samples': totals[0], 'freetype_samples': totals[1], 'both': totals[2],
                               'iou': round(totals[2] / totals[3], 4)}
    print('ttf coverage', results['ttf_coverage'])
    # CFF: the outline test's OpenType CFF font, square, circle and rectangle.
    otf = work / 'test.otf'
    subprocess.run([os.environ.get('OUTLINE_TEST', BUILD / 'nocturne_outline_font'), '--write-cff', otf], check=True)
    face = ImageFont.truetype(str(otf), 32, layout_engine=ImageFont.Layout.BASIC)
    totals = [0, 0, 0, 0]
    for letter in 'ABC':
        ours = {tuple(map(int, line.split())) for line in lab('coverage', letter, '--font', otf).splitlines()}
        image = Image.new('L', (60, 40), 0)
        ImageDraw.Draw(image).text((2, 34), letter, font=face, fill=255, anchor='ls')
        theirs = {(x, y) for y in range(40) for x in range(60) if image.getpixel((x, y)) >= 128}
        for i, n in enumerate([len(ours), len(theirs), len(ours & theirs), len(ours | theirs)]): totals[i] += n
    results['cff_coverage'] = {'against': 'FreeType 2 via Pillow, coverage >= 0.5, three CFF glyphs',
                               'sdk_samples': totals[0], 'freetype_samples': totals[1], 'both': totals[2],
                               'iou': round(totals[2] / totals[3], 4)}
    print('cff coverage', results['cff_coverage'])

    # Palettes: every entry of the original palettes.json decodes to the same colors.
    palette_test = Path(os.environ.get('PALETTE_TEST', BUILD / 'nocturne_palette'))
    got = subprocess.run([palette_test, '--dump'], stdin=open(PALETTES), capture_output=True, text=True, check=True).stdout
    source = json.load(open(PALETTES))
    want = ''.join(' '.join([p['id'], p['background'][1:].lower(), p['ink'][1:].lower()] +
                            [c[1:].lower() for c in p['colors']]) + '\n' for p in source)
    results['palettes'] = {'entries': len(source), 'identical': got == want}
    lab('palettes', PALETTES, '--dump', work / 'palettes.tsv')

    # Decoder and math oracles.
    def oracle(script, *args):
        run = subprocess.run([sys.executable, str(Path(__file__).parent / script), *map(str, args)],
                             capture_output=True, text=True)
        return run.returncode
    results['oracles'] = {
        'numeric': oracle('numeric_parity.py', os.environ.get('NUMERIC_TEST', BUILD / 'nocturne_numeric')),
        'ansi': oracle('ansi_parity.py', os.environ.get('CELL_ART_TEST', BUILD / 'nocturne_cell_art')),
        'material': oracle('material_parity.py', os.environ.get('MATERIAL_TEST', BUILD / 'nocturne_material'), LAB)}
    for name in ['numeric', 'ansi', 'material']:
        path = OUT / f'{name}-parity.json'
        if path.exists(): results['oracles'][name + '_report'] = json.load(open(path))
    print('oracles exit codes', {k: v for k, v in results['oracles'].items() if not k.endswith('_report')})

    # Atlas states.
    captures = json.load(open(OLD_SDK / 'docs/current/images/CAPTURES.json'))['captures']
    recipes = json.load(open(OLD_SDK / 'native/recipes.json'))
    atlas = {}
    for component in ['cell-art', 'material']:
        for capture in [c for c in captures if c['component'] == component]:
            recipe = next((r for r in recipes if r['id'] == capture['request']['recipeId']), None)
            entry = {'recipe': capture['request']['recipeId'], 'timeUs': capture['timeUs']}
            if recipe is None:
                entry['replayed'] = False
                entry['why'] = 'recipe not in the public old tree (a withheld fixture generator)'
            else:
                def replay(commands):
                    with NativeScene(seed=2030, library=LIB) as s:
                        s.command({'op': 'resize', 'width': capture['width'], 'height': capture['height']})
                        for command in commands: s.command(command)
                        if capture['timeUs']: s.command({'op': 'pause', 'paused': False})
                        s.advance_to(capture['timeUs'])
                        frame = s.render()
                        return frame.bytes, [tuple(c[:3]) for c in frame.words()]
                full, cells = replay(recipe['commands'])
                entry['replayed'] = True
                entry['matches_atlas_hash'] = hashlib.sha256(full).hexdigest() == capture['cellSha256']
                # Attribute every cell: the same screen without widgets and
                # status is the environment backdrop alone.
                _, backdrop = replay([c for c in recipe['commands'] if c['op'] not in ('widget', 'status')])
                ops = sorted({c['op'] for c in recipe['commands']})
                entry['cells'] = len(cells)
                entry['backdrop_cells'] = sum(a == b for a, b in zip(cells, backdrop))
                entry['widget_or_status_cells'] = len(cells) - entry['backdrop_cells']
                entry['ops'] = ops
                entry['material_ops'] = sum(c['op'] == 'material' for c in recipe['commands'])
            atlas[f"{component}/{capture['state']}"] = entry
    results['atlas'] = atlas
    print('atlas', json.dumps(atlas))

    json.dump(results, open(OUT / 'assets-parity.json', 'w'), indent=1)
    print(GALLERY / 'assets.png', sheet(asset_tiles, GALLERY / 'assets.png', 1))
    print(GALLERY / 'materials.png', sheet(material_tiles, GALLERY / 'materials.png', 2))

if __name__ == '__main__':
    main()
