"""Compare the original Orbital Loom model (nocturne-tui-sdk's model-view,
4,608 colored triangles) with the SDK's stock model view component.

The old side replays native/examples/orbital-loom-model.json. The same
triangles are written as a Wavefront OBJ with vertex colors and shown by
examples/model-view through nt_spatial_mesh_decode_obj and
nt_model_view_mount, with the old camera. Writes
build-parity/model-parity.json and docs/gallery/parity/model.png."""
import base64, json, os, struct, subprocess, sys
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OLD_SDK, OUT, GALLERY, REPO, SCENIC_ART
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
MODEL_VIEW = Path(os.environ.get('MODEL_VIEW', REPO / 'build-model' / 'model_view'))
OUT.mkdir(parents=True, exist_ok=True)
lib = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
case = json.load(open(OLD_SDK / 'native/examples/orbital-loom-model.json'))
records = base64.b64decode(case['modelRecords'])

def write_obj(path):
    """Old records are nine Q8 coordinates and a color. The old world is
    left-handed, so z is negated for the SDK's right-handed space."""
    lines, index = ['# Orbital Loom, exported from nocturne-tui-sdk orbital-loom-model.json'], {}
    faces = []
    for at in range(0, len(records), 40):
        v = struct.unpack_from('<9iI', records, at); color = v[9]
        corner = []
        for k in range(3):
            key = (v[k * 3], v[k * 3 + 1], v[k * 3 + 2], color)
            if key not in index:
                index[key] = len(index) + 1
                r, g, b = (color >> 16) & 255, (color >> 8) & 255, color & 255
                lines.append(f'v {key[0] / 256:g} {key[1] / 256:g} {-key[2] / 256:g} {r / 255:.6f} {g / 255:.6f} {b / 255:.6f}')
            corner.append(index[key])
        faces.append('f %d %d %d' % tuple(corner))
    path.write_text('\n'.join(lines + faces) + '\n')

obj = OUT / 'orbital-loom.obj'; write_obj(obj)
bin_path = OUT / 'orbital-loom.records'; bin_path.write_bytes(records)
results, tiles = [], []
for state, time_us in [('default', 0), ('advanced', 1200000)]:
    with NativeScene(seed=2030, library=lib) as s:
        for command in case['commands']:
            s.command(command)
        s.set_model_records(records)
        s.advance_to(time_us)
        frame = s.render(); info = s.info(); camera = info['camera']; view = info['sourceModel']['view']
    world = list(view['worldQ'])
    old_json = OUT / f'model-old-{state}.json'
    json.dump({'width': frame.width, 'height': frame.height, 'cells': [list(c) for c in frame.words()]},
              open(old_json, 'w'))
    eye = camera['position']
    tsv = OUT / f'model-new-{state}.tsv'
    subprocess.run([MODEL_VIEW, obj, '--size', f'{frame.width}x{frame.height}', '--unlit',
                    '--eye', f'{eye[0]},{eye[1]},{eye[2]}', '--target', f'{eye[0]},{eye[1]},{eye[2] - 1}',
                    '--fov-x', str(camera['fov']), '--average', 'srgb-floor', '--background', '%06x' % case['commands'][0]['background'],
                    '--dump', tsv], check=True)
    # The same records through the original fixed-point projection and the SDK depth canvas.
    exact_tsv = OUT / f'model-new-{state}-source.tsv'
    subprocess.run([SCENIC_ART, 'pearl-cascade', '--model', bin_path, '--world', ','.join(map(str, world)),
                    '--detail', ','.join(map(str, view['detailQ'])), '--dump', exact_tsv], check=True)
    w, h, old = compare.load_old(old_json); _, _, new = compare.load_new(tsv)
    _, _, source = compare.load_new(exact_tsv)
    cells = [(x, y) for y in range(h) for x in range(w)]
    lit_old = {p for p in cells if old[p][0] != 32}; lit_new = {p for p in cells if new[p][0] != 32}
    both = lit_old & lit_new
    row = {'state': state, 'cells': len(cells),
           'source_projection_exact': sum(old[p] == source[p] for p in cells),
           'exact': sum(old[p] == new[p] for p in cells),
           'glyph': sum(old[p][0] == new[p][0] for p in cells),
           'lit_old': len(lit_old), 'lit_new': len(lit_new),
           'ink_overlap': round(len(both) / len(lit_old | lit_new), 4),
           'mean_fg_distance': round(sum(compare.math.dist(compare.rgb(old[p][1]), compare.rgb(new[p][1]))
                                         for p in both) / max(1, len(both)), 2)}
    results.append(row); print(json.dumps(row))
    a = compare.draw(old, w, h, f'old engine  /  Orbital Loom  /  {state}')
    b = compare.draw(new, w, h, f'SDK nt_model_view_mount  /  Orbital Loom  /  {state}')
    tile = Image.new('RGB', (a.width + b.width + 12, a.height), '#1b2433')
    tile.paste(a, (0, 0)); tile.paste(b, (a.width + 12, 0)); tiles.append(tile)
json.dump(results, open(OUT / 'model-parity.json', 'w'), indent=1)
sheet = Image.new('RGB', (tiles[0].width, sum(t.height for t in tiles) + 10 * (len(tiles) - 1)), '#0b0f16')
y = 0
for t in tiles:
    sheet.paste(t, (0, y)); y += t.height + 10
GALLERY.mkdir(parents=True, exist_ok=True)
sheet.save(GALLERY / 'model.png', optimize=True); print(GALLERY / 'model.png', sheet.size)

# The model view's own options on two meshes: the Orbital Loom, lit, and a
# low-polygon knot written here, in the wire, combined and point modes.
def write_knot(path, around=48, across=8):
    """A (2,3) torus knot tube with a color per vertex."""
    import math, colorsys
    def center(t):
        r = 2 + math.cos(3 * t)
        return (r * math.cos(2 * t), r * math.sin(2 * t), -math.sin(3 * t))
    lines = []
    for i in range(around):
        t = 2 * math.pi * i / around; c = center(t); n = center(t + 1e-3)
        tangent = [n[k] - c[k] for k in range(3)]
        up = (0, 0, 1)
        side = [tangent[1] * up[2] - tangent[2] * up[1], tangent[2] * up[0] - tangent[0] * up[2],
                tangent[0] * up[1] - tangent[1] * up[0]]
        length = math.sqrt(sum(v * v for v in side)); side = [v / length for v in side]
        lift = [tangent[1] * side[2] - tangent[2] * side[1], tangent[2] * side[0] - tangent[0] * side[2],
                tangent[0] * side[1] - tangent[1] * side[0]]
        length = math.sqrt(sum(v * v for v in lift)); lift = [v / length for v in lift]
        for j in range(across):
            a = 2 * math.pi * j / across
            p = [c[k] + .45 * (math.cos(a) * side[k] + math.sin(a) * lift[k]) for k in range(3)]
            r, g, b = colorsys.hls_to_rgb(i / around, .62, .55)
            lines.append('v %.4f %.4f %.4f %.3f %.3f %.3f' % (p[0], p[2], p[1], r, g, b))
    for i in range(around):
        for j in range(across):
            a = i * across + j; b = i * across + (j + 1) % across
            c = ((i + 1) % around) * across + (j + 1) % across; d = ((i + 1) % around) * across + j
            lines.append('f %d %d %d %d' % (a + 1, b + 1, c + 1, d + 1))
    path.write_text('\n'.join(lines) + '\n')

knot = OUT / 'knot.obj'; write_knot(knot)
modes = [(obj, 'faces', 'Orbital Loom, lit faces'), (knot, 'faces', 'knot, lit faces'),
         (knot, 'wire', 'knot, wire'), (knot, 'both', 'knot, faces and wire'), (knot, 'points', 'knot, points'),
         (obj, 'points', 'Orbital Loom, points')]
tiles = []
for mesh, draw, label in modes:
    tsv = OUT / f'model-mode-{mesh.stem}-{draw}.tsv'
    subprocess.run([MODEL_VIEW, mesh, '--size', '64x30', '--draw', draw, '--time', '900', '--turn', '0.6',
                    '--background', '0b0f16', '--dump', tsv], check=True)
    w, h, cells = compare.load_new(tsv)
    tiles.append(compare.draw(cells, w, h, f'nt_model_view_mount  /  {label}'))
sheet = Image.new('RGB', (tiles[0].width * 2 + 10, tiles[0].height * 3 + 20), '#1b2433')
for i, t in enumerate(tiles):
    sheet.paste(t, ((i % 2) * (t.width + 10), (i // 2) * (t.height + 10)))
sheet.save(GALLERY / 'model-modes.png', optimize=True); print(GALLERY / 'model-modes.png', sheet.size)
