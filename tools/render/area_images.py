#!/usr/bin/env python3
"""Make the pictures in docs/gallery/areas/ and docs/gallery/look-*.png
from the examples' own cell dumps.

usage: area_images.py [NAME...]        (default: every picture)

The examples are expected in the build directories that
tools/scenes/check_documents.py --build makes (build-text, build-window,
...), and catalog_run in build-catalog. Each picture is one or more dumps,
cropped to the part of the screen that holds the subject, drawn by
cells2png.py and laid out as a sheet. Needs Pillow.
"""
import subprocess, sys, tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import cells2png

REPO = Path(__file__).resolve().parents[2]
OUT = REPO / 'docs' / 'gallery'
B = lambda *p: str(REPO.joinpath(*p))
KINDS = 'text box rule button item cursor progress bars pie donut scatter line digits edge checkbox radio select scrollbar'.split()

# name: (output, [(argv with {dump}, crop (x0, y0, x1, y1) or None)], columns, scale)
PICTURES = {
    'text-transitions': ('areas/text-transitions.png', [
        ([B('build-text', 'text_transitions'), n, '--time-ms', str(ms), '--dump', '{dump}'], (26, 13, 52, 23))
        for n in ('glyph-rain', 'comet-stitch') for ms in (350, 1100, 2300, 4000)], 4, 1.0),
    'windows': ('areas/windows.png', [
        ([B('build-window', 'window_catalog'), 'transition', n, 'native', 'enter', '400000', '--dump', '{dump}'], (12, 3, 68, 28))
        for n in ('lamp-genie', 'portal-fold', 'venetian')], 3, 1.0),
    'widgets': ('areas/widgets.png', [
        ([B('build-widgets', 'widget_sheet'), k, 'active', '--dump', '{dump}'], (6, 3, 70, 18)) for k in KINDS], 3, 0.7),
    'plots': ('areas/plots.png', [([B('build-mixed', 'mixed_materials'), '--time', '1200', '--dump', '{dump}'], None)], 1, 0.8),
    'graphs': ('areas/graphs.png', [([B('build-graph3d', 'graph_3d'), 'frame', '1200000', '--dump', '{dump}'], None)], 1, 0.8),
    'spatial': ('areas/spatial.png', [
        ([B('build-scenic', 'scenic_art'), 'copper-causeway', '--dump', '{dump}'], None),
        ([B('build-model', 'model_view'), B('build-scenes', 'knot.obj'), '--size', '64x30', '--draw', 'faces',
          '--time', '900', '--turn', '0.6', '--background', '0b0f16', '--dump', '{dump}'], None)], 2, 0.8),
    'camera': ('areas/camera.png', [
        ([B('build-sky', 'camera_sky'), 'sky', n, '--time', ms, '--size', '100x30', '--app-sampling', 'braille',
          '--dump', '{dump}'], None)
        for n, ms in (('caustic', '1500'), ('contours', '4000'), ('app-moire', '4000'), ('app-woven', '4000'))], 2, 0.7),
    'stage': ('areas/stage.png', [([B('build-stage', 'stage_sheet'), '--nodes', '{nodes}', '--size', '80x24',
                                    '--time', '1600', '--dump', '{dump}'], None)], 1, 1.0),
    'weather': ('areas/weather.png', [
        ([B('build-weather', 'weather_catalog'), 'weather/' + n, '--time', s, '--dump', '{dump}'], None)
        for n, s in (('pearl-bloom', '3'), ('starburst', '3'), ('snowglobe', '2.4'), ('autumn-drift', '3'))], 2, 0.6),
    'simulation': ('areas/simulation.png', [
        ([B('build-float', 'surface_flow_float'), n, '--time', '3000000', '--dump', '{dump}'], None)
        for n in ('float', 'waterfall')], 2, 0.6),
    'simulation-view': ('areas/simulation-view.png', [
        ([B('build-float', 'surface_flow_float'), n, '--time', '3000000', '--dump', '{dump}'], None)
        for n in ('channel', 'foam')], 2, 0.6),
    'assets': ('areas/assets.png', [
        ([B('build-asset', 'asset_lab'), 'tdf', 'NOCTURNE', '--dump', '{dump}'], None),
        ([B('build-asset', 'asset_lab'), 'cell-art', '0.5', '--dump', '{dump}'], None)], 1, 1.0),
    'catalogue': ('areas/catalogue.png', [
        ([B('build-catalog', 'catalog_run'), B('catalog', 'scenes', f'atlas-{n}.json'), '--time', '1200000', '--dump', '{dump}'],
         None) for n in ('text', 'material', 'field')], 3, 0.5),
    'model-modes': ('model-view-modes.png', [
        ([B('build-model', 'model_view'), B('build-scenes', 'knot.obj'), '--size', '48x24', '--draw', mode,
          '--time', '900', '--turn', '0.6', '--background', '0b0f16', '--dump', '{dump}'], None)
        for mode in ('faces', 'wire', 'both', 'points')], 4, 1.0),
    'look-landscape': ('look-landscape.png', [
        ([B('build-scenic', 'scenic_art'), 'copper-causeway', '--size', '160x48', '--dump', '{dump}'], None)], 1, 0.8),
    'look-samplings': ('look-samplings.png', [
        ([B('build-widgets', 'widget_sheet'), 'donut', 'active', '--sampling', s, '--dump', '{dump}'], (6, 3, 38, 18))
        for s in ('cell', 'half', 'braille')], 3, 1.0),
}


# The stage picture's nodes: one line per node, as stage_sheet --nodes reads them.
STAGE_NODES = '''kind=text x=3 y=1 width=40 height=1 colorAnimation=1 texthex=4e6f637475726e65207374616765
kind=box x=2 y=3 width=36 height=3 style=0 hueSpeed=40 texthex=5374616765206e6f646573
kind=rule x=2 y=13 width=76 height=1 style=3 colorAnimation=1
kind=donut x=42 y=2 width=16 height=10 data=5,2,3 colorAnimation=2
kind=pie x=60 y=2 width=16 height=10 data=4,3,2,1 colorAnimation=2
kind=progress x=3 y=16 width=34 height=1 style=1 value=720 colorAnimation=1
kind=digits x=42 y=15 width=34 height=6 texthex=32303330 colorAnimation=1
'''


def crop(path, box):
    """Keep the cells inside box, renumbered from its corner."""
    x0, y0, x1, y1 = box
    lines = []
    for line in Path(path).read_text().splitlines():
        f = line.split()
        x, y = int(f[0]), int(f[1])
        if x0 <= x < x1 and y0 <= y < y1:
            lines.append(' '.join([str(x - x0), str(y - y0)] + f[2:]))
    Path(path).write_text('\n'.join(lines) + '\n')


def make(name):
    output, runs, columns, scale = PICTURES[name]
    with tempfile.TemporaryDirectory() as tmp:
        dumps = []
        nodes = Path(tmp) / 'nodes.txt'
        nodes.write_text(STAGE_NODES)
        for i, (argv, box) in enumerate(runs):
            dump = str(Path(tmp) / f'{i}.cells')
            subprocess.run([a.replace('{dump}', dump).replace('{nodes}', str(nodes)) for a in argv], check=True,
                           stdout=subprocess.DEVNULL)
            if box:
                crop(dump, box)
            dumps.append(dump)
        target = OUT / output
        target.parent.mkdir(parents=True, exist_ok=True)
        sys.argv = ['cells2png.py', *dumps, str(target), '--columns', str(columns), '--scale', str(scale)]
        cells2png.main()


if __name__ == '__main__':
    for name in sys.argv[1:] or PICTURES:
        make(name)
