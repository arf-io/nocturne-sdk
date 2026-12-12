#!/usr/bin/env python3
"""Drive one Gallery exhibit with a scripted session and check the screen.

    run.py --gallery BIN --source DIR --test NAME [--work DIR] [--keep]

A test is DIR/NAME.script (the kit's --script steps: wait, key, text,
click, drag, wheel, dump). Its first lines say `# exhibit ID` and may say
`# size CxR`, and `# hall` to start in the hall in front of the exhibit
rather than inside it. The Gallery opens at the exhibit, steps inside (the piece is
the whole window, so script coordinates are the exhibit's cells) and runs
the script in a fresh directory with NK_TRACE set; then the check named
NAME below reads the dumps and fails with a reason. Any command the
exhibit's scene refused fails every test.

The test `hang` opens every exhibit in ORDER at the smallest, a middle and
the largest size an exhibit must lay out at and fails on any refusal.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def patient(seconds):
    """A time limit chosen for a free machine, stretched by how overcommitted this one is now: load over
    processors, at least 1 and at most 10 (the same rule as tools/gallery/chrome.mjs). On a runner with 142
    ready to run on 32 processors, the Studio's check of every choice ran past its 600 seconds with nothing
    wrong in it. Limits only, never a measurement. Where the load cannot be read, the limit is as written."""
    try:
        return seconds * min(max(os.getloadavg()[0] / (os.cpu_count() or 1), 1), 10)
    except (AttributeError, OSError):
        return seconds


class Failure(Exception):
    pass


def expect(condition, message):
    if not condition:
        raise Failure(message)


# ---- reading a dump ----------------------------------------------------------

def cells(path):
    """A dump as {(x, y): (scalar, fg, bg)}."""
    expect(os.path.exists(path), f'{os.path.basename(path)} was not written')
    out = {}
    with open(path) as f:
        for line in f:
            p = line.split()
            if len(p) >= 5:
                out[(int(p[0]), int(p[1]))] = (int(p[2]), int(p[3]), int(p[4]))
    return out


def size(grid):
    return (max(x for x, _ in grid) + 1, max(y for _, y in grid) + 1)


def row(grid, y, x0=0, x1=None):
    w, _ = size(grid)
    x1 = w if x1 is None else x1
    return ''.join(chr(c) if c >= 32 else ' ' for c in (grid.get((x, y), (32,))[0] for x in range(x0, x1)))


def screen(grid):
    _, h = size(grid)
    return '\n'.join(row(grid, y) for y in range(h))


def find(grid, needle):
    """(x, y) of the first row holding needle, or None."""
    _, h = size(grid)
    for y in range(h):
        x = row(grid, y).find(needle)
        if x >= 0:
            return (x, y)
    return None


def changed(a, b, x0, y0, x1, y1):
    """Cells of the rectangle whose glyph or colours differ between two dumps."""
    return sum(1 for y in range(y0, y1) for x in range(x0, x1) if a.get((x, y)) != b.get((x, y)))


def dump(work, name):
    return cells(os.path.join(work, name + '.cells'))


# ---- the checks --------------------------------------------------------------

def check_typed_once(work, out):
    shown = dump(work, 'typed_once')
    expect(find(shown, 'zq jx wvk'), 'what was typed is not on the page as it was typed:\n' + screen(shown))


def check_prompts(work, out):
    first = dump(work, 'prompts-0')
    expect(find(first, 'black-creme') and find(first, '01 / 16'), 'the room did not open at the first material, 01 / 16')
    expect(find(first, '"look": "black-creme"'), 'the scene command for the material is not on screen')
    typed = dump(work, 'prompts-1')
    expect(find(typed, 'type here hello nocturne'), 'typing did not reach the prompt:\n' + screen(typed))
    turned = dump(work, 'prompts-2')
    expect(find(turned, '02 / 16') and find(turned, '"look": "lavender-hush"'), 'page down did not change the material')
    expect(find(turned, 'braille'), 'the record does not show lavender-hush\'s braille stars')
    expect(find(turned, 'hello nocturne'), 'the typed text did not survive a change of material')
    expect(changed(typed, turned, 30, 5, 110, 30) > 200, 'the stage did not redraw for the new material')
    clicked = dump(work, 'prompts-3')
    expect(find(clicked, '09 / 16') and find(clicked, '"look": "nebula"'), 'clicking nebula in the list did not choose it')
    expect(find(clicked, 'plasma'), 'the record does not show nebula\'s plasma')
    walked = dump(work, 'prompts-4')
    expect(find(walked, '10 / 16') and find(walked, 'CHROMATIC TYPE'), 'down in the focused list did not move to chromatic-type')
    shown = dump(work, 'prompts-5')
    expect(find(shown, '"layout": "prompt"'), 'a field-only material is not shown with its input row and the option that gives it')
    expect(find(shown, 'hello nocturne!'), 'tab did not return the focus to the prompt for typing')
    long = dump(work, 'prompts-6')
    expect(find(long, 'tail end of a long line.'), 'after a long run of typing the prompt stopped taking input:\n' + screen(long))


def check_oblique(work, out):
    first = dump(work, 'oblique-0')
    expect(find(first, 'O B L I Q U E') and find(first, 'THE SKY'), 'the sky opened without its title or its panel')
    expect(find(first, 'heading 30\u00b0  slant 26\u00b0'), 'the readout does not show the stock heading and slant')
    expect(find(first, '\u276f heading'), 'no mark shows that heading is the chosen setting:\n' + screen(first))
    stars = sum(1 for (scalar, _, _) in first.values() if scalar in (0xb7, 0x2219, 0x22c6, 0x2726))
    hazy = sum(1 for (scalar, fg, bg) in first.values() if scalar == 0x2580 and fg != bg)
    expect(stars > 30, f'only {stars} stars in the sky')
    expect(hazy > 500, f'only {hazy} cells of haze')
    turned = dump(work, 'oblique-1')
    expect(find(turned, 'heading 40\u00b0'), 'right twice did not turn the heading by 10 degrees')
    expect(changed(first, turned, 0, 3, 60, 30) > 100, 'the sky did not change with the heading')
    slanted = dump(work, 'oblique-2')
    expect(find(slanted, 'slant 22\u00b0'), 'down then left did not lower the slant')
    expect(find(slanted, '\u276f slant') and not find(slanted, '\u276f heading'), 'down did not move the mark to slant:\n' + screen(slanted))
    hazed = dump(work, 'oblique-3')
    expect(find(hazed, '\u276f haze'), 'clicking haze did not move the mark to it')
    expect(find(hazed, '60%'), 'clicking haze and turning the wheel did not thin the haze to 60%:\n' + screen(hazed))
    looked = dump(work, 'oblique-4')
    expect(find(looked, 'look +'), 'dragging the sky did not turn the camera')
    held = dump(work, 'oblique-5')
    expect(find(held, 'held'), 'space did not hold the camera')
    hidden = dump(work, 'oblique-6')
    expect(not find(hidden, 'THE SKY'), 'h did not hide the panel')
    shown = dump(work, 'oblique-7')
    expect(find(shown, 'THE SKY'), 'a second h did not bring the panel back')


def foregrounds(grid):
    return {fg for (_, fg, _) in grid.values()} | {bg for (_, _, bg) in grid.values()}


def check_palettes(work, out):
    first = dump(work, 'palettes-0')
    expect(find(first, 'Velvet Circuitry') and find(first, ' 0c0d16') and find(first, 'V E L V E T'), 'the room did not open at velvet')
    expect(all(find(first, name) for name in ('tidal', 'copper', 'pearl', 'ember', 'moss', 'dusk', 'frost')), 'not every palette is listed')
    ember = dump(work, 'palettes-1')
    expect(find(ember, 'Ember Hearth') and find(ember, ' 140b0c') and find(ember, 'A SCREEN IN EMBER'), 'the key 5 did not show ember')
    expect(0xc8553d in foregrounds(ember), 'the ember screen is not drawn in ember\'s first accent')
    moss = dump(work, 'palettes-2')
    expect(find(moss, 'Moss Lantern'), 'down did not move to moss')
    dusk = dump(work, 'palettes-3')
    expect(find(dusk, 'Dusk Orchid'), 'a click on dusk did not choose it:\n' + screen(dusk))
    # The strip of every palette keeps each palette's own colours.
    expect({0x0c0d16, 0x140b0c, 0x0a0e14} <= foregrounds(dusk), 'the strip of every palette is missing a palette')


def check_ramps(work, out):
    # The room holds the palettes the SDK ships, all of them and nothing else.
    root = os.path.join(HERE, '..', '..', '..')
    with open(os.path.join(root, 'palettes', 'nocturne.json')) as f:
        shipped = json.load(f)
    with open(os.path.join(root, 'apps', 'exhibits', 'ramps', 'scene.json')) as f:
        held = next(step for step in json.load(f)['steps'] if step['op'] == 'palette-set')['json']
    expect([{k: v for k, v in p.items() if k != 'note'} for p in shipped] == held, 'the room holds other palettes than palettes/nocturne.json')
    grids = [dump(work, f'ramps-{i}') for i in range(5)]

    def shows(grid, index, why):
        p = shipped[index]
        expect(find(grid, f'{p["id"]}  ') and find(grid, f'{index + 1} of {len(shipped)} in the SDK') and find(grid, p['name'].upper()),
               f'{why}: {p["id"]} is not shown:\n' + screen(grid))
        papers = {bg for _, _, bg in grid.values()}
        missing = [c for c in p['colors'] if int(c[1:], 16) not in papers]
        expect(not missing, f'{why}: {p["id"]} is shown without {missing}')

    shows(grids[0], 0, 'the room opens')
    shows(grids[1], 1, 'the room moves on by itself')
    shows(grids[2], 2, 'down chooses the next')
    shows(grids[3], 2, 'a chosen palette stays')
    chosen = next((i for i, p in enumerate(shipped) if find(grids[4], f'{p["id"]}  \u00b7')), None)
    expect(chosen not in (None, 2), 'a click in the list chose nothing:\n' + screen(grids[4]))
    shows(grids[4], chosen, 'a click chooses')
    # Every palette is beside its name, in its own colours.
    everything = {c for _, fg, bg in grids[0].values() for c in (fg, bg)}
    for p in shipped:
        expect(find(grids[0], p['id']), f'{p["id"]} is not in the list of every palette')
        if len(p['colors']) <= 9:
            expect({int(c[1:], 16) for c in p['colors']} <= everything, f'{p["id"]} does not show all its colours')


def check_palette_hall(work, out):
    hall = dump(work, 'palette-hall-0')
    expect(find(hall, 'Ember Hearth'), 'the hall did not take the ember palette')
    inside = dump(work, 'palette-hall-1')
    expect(find(inside, 'kept across palettes'), 'the text typed before the palette changed was lost:\n' + screen(inside))
    colours = foregrounds(inside)
    expect(0x140b0c in colours and 0x0c0d16 not in colours, 'Prompt Materials was not redrawn in ember')
    own = dump(work, 'palette-hall-2')
    colours = foregrounds(own)
    expect(0x0c0d16 in colours and 0x140b0c not in colours, '0 did not give the exhibit its own colours back')
    expect(find(own, 'kept across palettes'), 'the text was lost going back to the own colours')


def braille(grid, x0, y0, x1, y1):
    return sum(1 for (x, y), (scalar, _, _) in grid.items() if x0 <= x < x1 and y0 <= y < y1 and 0x2801 <= scalar <= 0x28ff)


def check_radio(work, out):
    first = dump(work, 'radio-0')
    expect(find(first, 'H A R B O U R') and find(first, '01 / 08'), 'the radio did not open on the first piece')
    expect(braille(first, 0, 14, 90, 31) > 40, 'the spectrum is empty')
    later = dump(work, 'radio-1')
    expect(find(later, 'S L O W') and find(later, '02 / 08'), 'the right key did not move to the next piece')
    paused = dump(work, 'radio-2')
    expect(find(paused, 'paused') and find(paused, 'play'), 'space did not pause')
    clicked = dump(work, 'radio-3')
    expect(find(clicked, 'F E R R Y') and find(clicked, '04 / 08') and find(clicked, 'playing'),
           'a click on Night Ferry did not play it:\n' + screen(clicked))
    quieter = dump(work, 'radio-4')
    expect(braille(quieter, 0, 14, 90, 31) < braille(clicked, 0, 14, 90, 31), 'turning the volume down did not lower the spectrum')
    moved = dump(work, 'radio-5')
    expect(find(moved, '05 / 08'), 'the next button did not move on:\n' + screen(moved))


def check_writing(work, out):
    first = dump(work, 'writing-0')
    expect(find(first, 'W R I T I N G') and find(first, 'The harbour lights came on one by one.'), 'the room did not open with its draft')
    expect(find(first, '14 words'), 'the draft is not counted')
    typed = dump(work, 'writing-1')
    expect(find(typed, 'The tide came in.') and find(typed, '18 words'), 'typing did not reach the draft or the count')
    set1 = dump(work, 'writing-2')
    expect(find(set1, 'SET IN TYPE') and find(set1, 'ink-tide') and find(set1, 'set 1 time'), 'F5 did not set the draft in type')
    reader = screen(set1)
    expect(reader.count('The tide came in.') >= 2, 'the reader does not hold the draft:\n' + screen(set1))
    turned = dump(work, 'writing-3')
    expect(find(turned, 'velvet-dissolve') and find(turned, 'set 2 times'), 'F6 did not set it again by the next transition')
    saved = dump(work, 'writing-4')
    expect(find(saved, 'set 3 times') and screen(saved).count('Then it went out.') >= 2, 'ctrl+s did not set the new text')
    clicked = dump(work, 'writing-5')
    expect(find(clicked, 'set 4 times'), 'the button did not set it:\n' + screen(clicked))


def check_tidewatch(work, out):
    first = dump(work, 'tidewatch-0')
    expect(find(first, 'T I D E W A T C H') and find(first, 'CPU') and find(first, 'MEMORY') and find(first, 'NETWORK'),
           'the console did not open with its panels:\n' + screen(first))
    back = dump(work, 'tidewatch-1')
    # Readings come twice a second of wall time, and a headless run is faster than that,
    # so how far back the mark can go depends on the machine: check that it went back.
    expect(find(back, ' s ago') and find(back, 'cpu '), 'the left key did not inspect a past reading:\n' + screen(back))
    wheeled = dump(work, 'tidewatch-2')
    expect(find(wheeled, ' s ago'), 'the wheel did not keep the inspection')
    live = dump(work, 'tidewatch-3')
    expect(not find(live, 's ago'), 'moving right past the newest reading did not return to live')
    held, still = dump(work, 'tidewatch-4'), dump(work, 'tidewatch-5')
    expect(find(held, 'held'), 'space did not hold the charts')
    expect(changed(held, still, 2, 4, 70, 26) < 40, 'the held CPU chart kept moving')
    again = dump(work, 'tidewatch-6')
    expect(not find(again, 'held'), 'r did not return to live')


def check_palette_swatches(work, out):
    shown = dump(work, 'palette-swatches-0')
    expect(find(shown, 'Velvet Circuitry') and find(shown, 'ink      0c0d16'),
           'with the hall in ember, the velvet swatches no longer show velvet:\n' + screen(shown))
    colours = foregrounds(shown)
    expect(0x0c0d16 in colours and 0x140b0c in colours, 'the velvet swatch or the ember furniture is missing')


def check_hang(work, out):
    pass


CHECKS = {name[6:]: f for name, f in globals().items() if name.startswith('check_')}


def order(source):
    with open(os.path.join(source, '..', '..', 'exhibits', 'ORDER')) as f:
        return [line.strip() for line in f if line.strip() and not line.startswith('#')]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--gallery', required=True)
    parser.add_argument('--source', default=HERE)
    parser.add_argument('--test', required=True)
    parser.add_argument('--work')
    parser.add_argument('--keep', action='store_true')
    a = parser.parse_args()
    gallery = os.path.abspath(a.gallery)
    source = os.path.abspath(a.source)
    work = a.work or tempfile.mkdtemp(prefix=f'gallery-{a.test}-')
    os.makedirs(work, exist_ok=True)
    env = dict(os.environ, NK_TRACE='1', NK_ANONYMOUS='1', HOME=work)
    runs = []
    if a.test == 'hang':
        for ident in order(source):
            for size_arg in ('72x22', '120x36', '240x70'):
                runs.append([gallery, '--exhibit', ident, '--inside', '--size', size_arg, '--seconds', '2',
                             '--dump', os.path.join(work, f'{ident}-{size_arg}.cells')])
    else:
        script = os.path.join(source, a.test + '.script')
        size_arg, ident, inside = '120x36', None, ['--inside']
        with open(script) as f:
            for line in f:
                if line.startswith('# size '):
                    size_arg = line.split()[2]
                elif line.startswith('# exhibit '):
                    ident = line.split()[2]
                elif line.strip() == '# hall':
                    inside = []
        runs.append([gallery, '--exhibit', ident or a.test, *inside, '--size', size_arg, '--script', script])
    try:
        out = ''
        for command in runs:
            run = subprocess.run(command, cwd=work, env=env, capture_output=True, text=True, timeout=patient(600))
            out += run.stdout + run.stderr
            expect(run.returncode == 0, f'the Gallery exited with {run.returncode}:\n{out}')
            refused = [line for line in (run.stdout + run.stderr).splitlines() if line.startswith('exhibit ')]
            expect(not refused, f'{" ".join(command[1:4])}: the scene refused a command:\n' + '\n'.join(refused[:6]))
        CHECKS[a.test](work, out)
    except Failure as failure:
        print(f'{a.test}: FAILED: {failure}\n(work directory {work})')
        return 1
    print(f'{a.test}: ok')
    if not a.keep and not a.work:
        shutil.rmtree(work, ignore_errors=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
