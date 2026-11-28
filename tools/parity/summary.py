"""Summarize every score file under build-parity/ in one table.

usage: summary.py [--json PATH]

The parity tools each write their own JSON shape. This walks every
build-parity/*-parity.json (and scene-streams.json) and totals what the shapes
have in common: cell counts against equal cells, frame counts against exact
frames, case counts against matching cases, and the lowest ratio reported.
A line whose totals are not all equal is marked, so a regression in any
tool shows up here. The model view and the SDK-raster landscape route are
expected to be below 100% (see docs/parity/SPATIAL.md), as are the SDK's
float pattern fields against the old integer patterns (docs/parity/ASSETS.md)
and frames counted with another stream's rows included; those records are
skipped, not counted as failures.
"""
import json, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OUT

PAIRS = [('cells', ('equal', 'exact', 'cells_equal', 'full_equal')), ('frames', ('frames_exact',)),
         ('cases', ('matching',)), ('weather_cells', ('weather_equal',)), ('pattern_frames', ('pattern_frames_exact',))]
RATIOS = ('ratio', 'exact_ratio', 'exact_fraction', 'min_exact_fraction', 'rect_cells_equal', 'exact_cell', 'region_equal',
          'text_layer_equal')
# Routes measured for information, expected below 100%.
INFORMATIVE = ('linear', 'sdk-raster', 'ui_', 'model-parity', 'all_cells', 'outside_chrome', 'coverage', 'pattern_fields')

def walk(node, path=()):
    if isinstance(node, dict):
        yield path, node
        for key, value in node.items():
            yield from walk(value, path + (str(key),))
    elif isinstance(node, list):
        for index, value in enumerate(node):
            yield from walk(value, path + (str(index),))

def fractions(node, path=()):
    """Scores spelled as "equal/total" strings and "identical" flags."""
    if isinstance(node, dict):
        for key, value in node.items():
            if key == 'identical' and isinstance(value, bool): yield path, int(value), 1
            else: yield from fractions(value, path + (str(key),))
    elif isinstance(node, list):
        for index, value in enumerate(node): yield from fractions(value, path + (str(index),))
    elif isinstance(node, str):
        left, slash, right = node.partition('/')
        if slash and left.strip().isdigit() and right.strip().isdigit(): yield path, int(left), int(right)

def summarize(path):
    data = json.loads(path.read_text())
    totals, lowest, informative = {}, None, 0
    for where, equal, total in fractions(data):
        if any(mark in part for part in where for mark in INFORMATIVE): informative += 1; continue
        have = totals.setdefault('scores/equal', [0, 0])
        have[0] += total; have[1] += equal
    for where, record in walk(data):
        aside = any(mark in part for part in where for mark in INFORMATIVE) or any(m in path.name for m in INFORMATIVE)
        for total, equals in PAIRS:
            if isinstance(record.get(total), int):
                for equal in equals:
                    if isinstance(record.get(equal), int) and not isinstance(record.get(equal), bool):
                        if aside: informative += 1; continue
                        have = totals.setdefault(f'{total}/{equal}', [0, 0])
                        have[0] += record[total]; have[1] += record[equal]
        for name in RATIOS:
            value = record.get(name)
            if isinstance(value, (int, float)) and not isinstance(value, bool):
                if aside: informative += 1; continue
                lowest = value if lowest is None else min(lowest, value)
    return totals, lowest, informative

rows, failed = {}, False
for path in sorted(list(OUT.glob('*-parity.json')) + list(OUT.glob('scene-streams.json'))):
    totals, lowest, informative = summarize(path)
    exact = all(total == equal for total, equal in totals.values()) and (lowest is None or lowest >= 1)
    note = '' if exact else '   <-- not all equal'
    failed |= not exact and not any(m in path.name for m in INFORMATIVE)
    parts = [f'{name.split("/")[0]} {equal:,}/{total:,}' for name, (total, equal) in totals.items()]
    if lowest is not None: parts.append(f'lowest ratio {lowest:g}')
    if informative: parts.append(f'({informative} informative records skipped)')
    rows[path.name] = {'totals': totals, 'lowest_ratio': lowest, 'all_equal': exact}
    print(f'{path.name:28} {"; ".join(parts) or "no totals found"}{note}')
if '--json' in sys.argv:
    Path(sys.argv[sys.argv.index('--json') + 1]).write_text(json.dumps(rows, indent=1))
sys.exit(1 if failed else 0)
