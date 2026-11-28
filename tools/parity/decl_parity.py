"""Conformance of the declarative layer: the same define/set/bind/trigger/
schedule/batch/emit-intent command sequences go to the original engine and
to the SDK's NtScene (through examples/scene-json), and the outcomes are
compared: which steps are accepted, and the resulting values, value types,
value descriptors, trigger state, events and pending schedules.

The cases are generated from the original language tables: every numeric
and data operator (valid, wrong arity, out of range), every unit pair kind,
every comparison with hysteresis, all/any/not, every edge, debounce,
cooldown, events with intentValue/intentField/intentPath, typed targets,
schedule ordering and validation, batch deferral and rollback.

usage: decl_parity.py [--chunk]   (writes build-parity/decl-parity.json)
"""
import json, os, subprocess, sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK, OUT, REPO
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
RUNNER = Path(os.environ.get('SCENE_JSON', REPO / 'build-scene' / 'scene_json'))
# --chunk 240 runs the SDK with the original engine's advance (commits every 240 value steps);
# without it the SDK advances whole, its own default.
CHUNK = ['--chunk', '240'] if '--chunk' in sys.argv else []

def dumps(v): return json.dumps(v, ensure_ascii=False, allow_nan=False, separators=(',', ':'))

def run_old(steps):
    ok = []
    with NativeScene(library=LIB) as s:
        for step in steps:
            try:
                if 'advance' in step: s.advance_to(step['advance'])
                elif isinstance(step, list): s.command({'op': 'batch', 'commands': step})
                else: s.command(step)
                ok.append(True)
            except Exception:
                ok.append(False)
        return ok, s.info()

def run_new(steps, tmp, chunk=False):
    path = Path(tmp) / 'case.json'; info = Path(tmp) / 'info.json'; log = Path(tmp) / 'log.json'
    path.write_text(dumps([{'op': 'batch', 'commands': s} if isinstance(s, list) else s for s in steps]))
    subprocess.run([RUNNER, path, '--info', info, '--log', log] + (CHUNK or (['--chunk', '240'] if chunk else [])), check=True)
    return [r['ok'] for r in json.loads(log.read_text())], json.loads(info.read_text())

TRIGGER_KEYS = ['id', 'conditionNodes', 'truth', 'pending', 'fireCount', 'lastFireUs', 'event', 'lastIntent',
                'pendingIntent', 'valueSource', 'expressionNodes', 'guardExpressionNodes']

def view(info):
    return {
        'values': info.get('values', {}),
        'valueTypes': info.get('valueTypes', {}),
        'valueDescriptors': {k: {'type': v['type'], 'readonly': v['readonly']} for k, v in info.get('valueDescriptors', {}).items()},
        'triggers': [{k: t.get(k) for k in TRIGGER_KEYS} for t in info.get('triggers', [])],
        'intents': [{k: q.get(k) for k in ('id', 'event', 'atUs', 'payload')} | {'value': round(q['value'], 6)}
                    for q in info.get('intents', [])],
        'pending': sorted([{k: p[k] for k in ('id', 'atUs', 'sequence', 'command')} for p in info.get('pending', [])],
                          key=lambda p: p['id']),
    }

# ---- case generation ----
cases = []
def case(group, name, steps): cases.append((group, name, steps))
D = lambda path, value=None, **k: {'op': 'define', 'path': path, **({} if value is None else {'value': value}), **k}
S = lambda path, value: {'op': 'set', 'path': path, 'value': value}
E = lambda path, expression, **k: {'op': 'set', 'path': path, 'expression': expression, **k}
base = [D('/a', 2), D('/b', -3), D('/z', 0), D('/r'), D('/s', 'Lu', type='string'), D('/f', True), D('/j', {'list': [10, 20, {'k~/': 5}], 's': 'x'})]

numeric = {
    'add': [[1, 2, 3.5], [1], [1e12, 1], [{'path': '/a'}, {'path': '/b'}]],
    'subtract': [[5, 2], [1, 2, 3], [-1e12, 1]],
    'multiply': [[2, 3, 4], [1e6, 1e6, 2], [{'path': '/b'}, {'path': '/a'}]],
    'divide': [[1, 4], [1, 0], [1, 2, 3], [0, 5]],
    'min': [[4, -2, 9], [3]], 'max': [[4, -2, 9], [2, 2]],
}
for op, argsets in numeric.items():
    for i, args in enumerate(argsets):
        case('numeric', f'{op}-{i}', base + [E('/r', {op: args})])
for op, vals in {'negate': [4, 0, 1e12, {'path': '/b'}], 'abs': [-7, {'negate': 0}, 0], 'floor': [-0.5, 2.5, -3, 0.99999],
                 'ceil': [-0.5, 2.1, -2], 'round': [-2.5, 2.5, -0.49, 0.5, -1.5]}.items():
    for i, v in enumerate(vals):
        case('numeric', f'{op}-{i}', base + [E('/r', {op: v})])
for i, v in enumerate([{'value': 5, 'min': 0, 'max': 2}, {'value': -5, 'min': 0, 'max': 2}, {'value': 5, 'min': 3, 'max': 2},
                       {'value': 1, 'min': 0}]):
    case('numeric', f'clamp-{i}', base + [E('/r', {'clamp': v})])
for i, v in enumerate([{'from': 2, 'to': 4, 'amount': 0.25}, {'from': -1e12, 'to': 1e12, 'amount': 0.5}, {'from': 0, 'to': 1}]):
    case('numeric', f'lerp-{i}', base + [E('/r', {'lerp': v})])
for i, v in enumerate([{'value': 5, 'inMin': 0, 'inMax': 10, 'outMin': 100, 'outMax': 200},
                       {'value': 5, 'inMin': 1, 'inMax': 1, 'outMin': 0, 'outMax': 1},
                       {'value': 1e12, 'inMin': 0, 'inMax': 1e-6, 'outMin': 0, 'outMax': 1}]):
    case('numeric', f'remap-{i}', base + [E('/r', {'remap': v})])
UNITS = ['seconds', 'milliseconds', 'microseconds', 'nanoseconds', 'minutes', 'hours', 'meters', 'centimeters',
         'millimeters', 'kilometers', 'degrees', 'radians', 'celsius', 'fahrenheit', 'kelvin']
for a in UNITS:
    for b in UNITS:
        case('units', f'{a}-{b}', base + [E('/r', {'convert': {'value': 212, 'from': a, 'to': b}})])
case('units', 'unknown', base + [E('/r', {'convert': {'value': 1, 'from': 'feet', 'to': 'meters'}})])
for i, x in enumerate([3, 1e12, 1e13, -1e12, 'text', True, None, [1], {'path': '/s'}, {'path': '/missing'},
                       {'add': [1, 2], 'x': 1}, {'literal': 4}, {'path': '/j', 'pointer': '/list/0'},
                       {'path': '/j', 'pointer': '/list/2/k~0~1'}, {'path': '/j', 'pointer': '/list/01'},
                       {'path': '/a', 'pointer': ''}, {'intentField': 'value'}, {'intentPath': '/x'}]):
    case('leaves', f'leaf-{i}', base + [E('/r', x)])
data_cases = [
    ('concat', {'concat': [{'path': '/s'}, '-', 'é']}, '/s'), ('concat-bad', {'concat': ['a', 1]}, '/s'),
    ('concat-one', {'concat': ['a']}, '/s'), ('concat-long', {'concat': ['x' * 2000, 'y' * 2100]}, '/s'),
    ('and', {'and': [True, False, True]}, '/f'), ('or', {'or': [False, True]}, '/f'),
    ('and-noshort', {'and': [False, 1]}, '/f'), ('not', {'not': False}, '/f'), ('not-bad', {'not': 1}, '/f'),
    ('equal-deep', {'equal': [{'literal': {'x': [1, 'A'], 'y': None}}, {'object': {'y': None, 'x': {'array': [1.0, 'A']}}}]}, '/f'),
    ('equal-type', {'equal': [1, '1']}, '/f'), ('equal-arity', {'equal': [1, 1, 1]}, '/f'),
    ('if-lazy', {'if': {'condition': True, 'then': 'yes', 'else': {'divide': [1, 0]}}}, '/s'),
    ('if-bad', {'if': {'condition': 1, 'then': 'a', 'else': 'b'}}, '/s'),
    ('array', {'array': [{'add': [0.1, 0.2]}, True, None, {'path': '/s'}]}, '/j'), ('array-empty', {'array': []}, '/j'),
    ('object', {'object': {'k': {'path': '/f'}, 'n': {'path': '/a'}}}, '/j'),
    ('lessThan', {'lessThan': [1, 2]}, '/f'), ('lessOrEqual', {'lessOrEqual': [2, 2]}, '/f'),
    ('greaterThan', {'greaterThan': [1, 2]}, '/f'), ('greaterOrEqual', {'greaterOrEqual': [2, 3]}, '/f'),
    ('compare-type', {'lessThan': [1, '2']}, '/f'), ('pointer-add', {'add': [{'path': '/j', 'pointer': '/list/1'}, 1]}, '/r'),
    ('typed-add', {'add': [{'path': '/s'}, 1]}, '/r'), ('kind-mismatch', 'text', '/f'), ('json-number', 5, '/j'),
    ('literal-big', 1e50, '/j'), ('big-add', {'add': [1e50, 1]}, '/r'), ('data-if-number', {'if': {'condition': {'path': '/f'}, 'then': 1, 'else': 2}}, '/r'),
    ('deep', {'array': [{'array': [{'array': [{'array': [1]}]}]}]}, '/j'),
]
for name, x, target in data_cases:
    case('data', name, base + [E(target, x)])
# Conditions: scalar triggers and trees, with hysteresis across a value sequence.
seq = [0, 4.5, 6, 4.5, 4, 4.5, 5.5, 6, 3, 3.5, 10, 6.5]
for cmp in ['above', 'below', 'equal']:
    for h in [0, 1]:
        steps = base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'comparison': cmp, 'threshold': 5, 'hysteresis': h,
                         'target': '/z', 'action': 'increment', 'expression': {'path': '/a'}, 'edge': 'change'}]
        case('conditions', f'scalar-{cmp}-{h}', steps + [S('/a', v) for v in seq])
for cmp in ['above', 'below', 'equal', 'not-equal', 'at-least', 'at-most', 'between']:
    for h in [0, 1]:
        leaf = {'path': '/a', 'comparison': cmp, 'hysteresis': h, **({'min': 4, 'max': 6} if cmp == 'between' else {'value': 5})}
        steps = base + [{'op': 'trigger', 'id': 1, 'when': leaf, 'target': '/z', 'action': 'increment', 'expression': {'path': '/a'}, 'edge': 'change'}]
        case('conditions', f'tree-{cmp}-{h}', steps + [S('/a', v) for v in seq])
for name, tree in [('all', {'all': [{'path': '/a', 'comparison': 'above', 'value': 1}, {'path': '/b', 'comparison': 'below', 'value': 0}]}),
                   ('any', {'any': [{'path': '/a', 'comparison': 'above', 'value': 5}, {'path': '/b', 'comparison': 'above', 'value': 0}]}),
                   ('not', {'not': {'path': '/a', 'comparison': 'at-least', 'value': 5, 'hysteresis': 2}}),
                   ('nested', {'all': [{'any': [{'path': '/a', 'comparison': 'above', 'value': 5, 'hysteresis': 1}]}, {'not': {'path': '/b', 'comparison': 'equal', 'value': 7}}]}),
                   ('two-keys', {'all': [], 'any': []}), ('empty', {'all': []}), ('big', {'path': '/a', 'comparison': 'above', 'value': 2e6}),
                   ('typed', {'path': '/s', 'comparison': 'above', 'value': 0}), ('equal-h', {'path': '/a', 'comparison': 'equal', 'value': 1, 'hysteresis': 1}),
                   ('between-bad', {'path': '/a', 'comparison': 'between', 'min': 3, 'max': 1})]:
    steps = base + [{'op': 'trigger', 'id': 1, 'when': tree, 'target': '/z', 'action': 'increment', 'expression': {'path': '/a'}, 'edge': 'change'}]
    case('conditions', f'tree-{name}', steps + [S('/a', v) for v in seq] + [S('/b', 7), S('/b', 1)])
# Edges, debounce, cooldown over time.
for edge in ['rising', 'falling', 'change', 'level']:
    for debounce, cooldown in [(0, 0), (50, 0), (0, 100)]:
        steps = base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'comparison': 'above', 'threshold': 5, 'target': '/z',
                         'action': 'increment', 'value': 1, 'edge': edge, 'debounceMs': debounce, 'cooldownMs': cooldown}]
        steps += [S('/a', 6), {'advance': 30000}, S('/a', 1), {'advance': 90000}, S('/a', 7), {'advance': 250000},
                  S('/a', 2), {'advance': 400000}, S('/a', 9), {'advance': 500000}]
        case('edges', f'{edge}-{debounce}-{cooldown}', steps)
case('edges', 'bad-duration', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 1, 'target': '/z', 'debounceMs': 0.0001}])
case('edges', 'event-falling', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 1, 'target': '/z', 'event': '/go', 'edge': 'falling'}])
# Trigger expressions, typed targets, chains (one level per tick).
case('triggers', 'formula', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 0, 'target': '/z',
                                     'expression': {'multiply': [{'path': '/a'}, 10]}}, S('/a', 3), S('/a', -1), S('/a', 4)])
case('triggers', 'data-formula', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 0, 'target': '/z',
                                          'expression': {'if': {'condition': {'path': '/f'}, 'then': 7, 'else': 8}}}, S('/a', 3)])
case('triggers', 'typed-string', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 0, 'target': '/s',
                                          'expression': {'concat': [{'path': '/s'}, '!']}}, S('/a', 3), S('/a', -1), S('/a', 3)])
case('triggers', 'typed-needs-expr', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 0, 'target': '/s', 'value': 1}])
case('triggers', 'typed-kind-fail', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 0, 'target': '/f', 'expression': 'x'}, S('/a', 3)])
case('triggers', 'guard', base + [{'op': 'trigger', 'id': 1, 'whenExpression': {'greaterThan': [{'path': '/a'}, 3]}, 'target': '/z',
                                   'action': 'increment', 'value': 2, 'edge': 'change'}, S('/a', 5), S('/a', 1), S('/a', 9)])
case('triggers', 'guard-not-bool', base + [{'op': 'trigger', 'id': 1, 'whenExpression': {'add': [1, 2]}, 'target': '/z'}, S('/a', 5)])
case('triggers', 'guard-and-source', base + [{'op': 'trigger', 'id': 1, 'whenExpression': True, 'source': '/a', 'target': '/z'}])
case('triggers', 'chain', base + [D('/c1'), D('/c2'),
                                  {'op': 'trigger', 'id': 2, 'source': '/c1', 'comparison': 'above', 'threshold': 0, 'target': '/c2', 'value': 5},
                                  {'op': 'trigger', 'id': 1, 'source': '/a', 'comparison': 'above', 'threshold': 5, 'target': '/c1', 'value': 1},
                                  S('/a', 9), {'advance': 8333}, {'advance': 16666}])
case('triggers', 'readonly-target', base + [D('/ro', 1, readonly=True), {'op': 'trigger', 'id': 1, 'source': '/a', 'target': '/ro'}])
case('triggers', 'target-range', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 0, 'target': '/z',
                                          'expression': {'multiply': [{'path': '/a'}, 1e6]}}, S('/a', 2e6)])
case('triggers', 'reauthor', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 0, 'target': '/z', 'value': 1}, S('/a', 3),
                                     {'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 1, 'target': '/z', 'value': 2}, S('/a', 4),
                                     {'op': 'remove-trigger', 'id': 1}, {'op': 'remove-trigger', 'id': 9}])
case('triggers', 'exclusive', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'target': '/z', 'value': 1, 'expression': 2}])
case('triggers', 'valuefrom-no-event', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'target': '/z', 'valueFrom': 'intentValue'}])
case('triggers', 'unknown-field', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'target': '/z', 'bogus': 1}])
case('triggers', 'capacity', base + [{'op': 'trigger', 'id': i, 'source': '/a', 'target': '/z'} for i in range(1, 35)])
# Events.
ev = lambda event, value=0, payload=None: {'op': 'emit-intent', 'event': event, 'value': value, **({} if payload is None else {'payload': payload})}
case('events', 'intent-value', base + [{'op': 'trigger', 'id': 1, 'when': {'intentValue': {'comparison': 'at-least', 'value': 3}},
                                        'event': '/go', 'target': '/z', 'valueFrom': 'intentValue'},
                                       ev('/go', 2), ev('/go', 4), ev('/other', 9), ev('/go', 5), {'advance': 10000}])
case('events', 'intent-fields', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': -100, 'event': '/go', 'target': '/z',
                                         'expression': {'add': [{'intentField': 'value'}, {'intentField': 'id'}, {'intentField': 'atUs'},
                                                                {'intentField': 'messageId'}, {'intentField': 'actionId'}, {'intentField': 'messageSequence'}]}},
                                        {'advance': 20000}, ev('/go', 1.5)])
case('events', 'intent-path', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': -100, 'event': '/go', 'target': '/s',
                                       'expression': {'concat': [{'intentPath': '/tag'}, {'path': '/s'}]}},
                                      ev('/go', 0, {'tag': 'hi-', 'x': 4}), ev('/go', 0, {'x': 4})])
case('events', 'intent-guard', base + [{'op': 'trigger', 'id': 1, 'whenExpression': {'greaterThan': [{'intentPath': '/x'}, 3]},
                                        'event': '/go', 'target': '/z', 'expression': {'intentPath': '/x'}},
                                       ev('/go', 0, {'x': 2}), ev('/go', 0, {'x': 5}), ev('/go', 0, {'x': 9})])
case('events', 'intent-needs-event', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'target': '/z', 'expression': {'intentField': 'value'}}])
case('events', 'ack', base + [ev('/go', 1), ev('/go', 2), {'op': 'ack-intent', 'id': 1}, {'op': 'ack-intent', 'id': 0.5},
                              E('/r', {'intentField': 'value'}, intentId=2), E('/r', {'intentField': 'value'}, intentId=1)])
case('events', 'bad-path', base + [ev('go'), ev('/a//b'), ev('/a/../b'), ev('/ok', 2e6)])
case('events', 'payload-bounds', base + [ev('/p', 0, {'a': [[[[[[[[1]]]]]]]]}), ev('/p', 0, {'a': [[[[[[1]]]]]]})])
case('events', 'capacity', base + [ev('/x') for _ in range(66)])
# Schedules.
sc = lambda i, at, command: {'op': 'schedule', 'id': i, 'atUs': at, 'command': command}
case('schedules', 'order', base + [sc(1, 50000, S('/r', 1)), sc(2, 50000, E('/r', {'add': [{'path': '/r'}, 10]})),
                                   sc(3, 20000, S('/r', 5)), {'advance': 30000}, {'advance': 60000}])
case('schedules', 'validation', base + [sc(1, 50000, S('/missing', 1)), sc(2, 50000, {'op': 'schedule', 'id': 3, 'atUs': 1, 'command': S('/a', 1)}),
                                        sc(4, 50000, S('/a', 1)), sc(4, 60000, S('/a', 2)), {'op': 'cancel-schedule', 'id': 4},
                                        {'op': 'cancel-schedule', 'id': 4}, sc(0, 1, S('/a', 1))])
case('schedules', 'past', base + [{'advance': 100000}, sc(1, 50000, S('/a', 1)), sc(2, 100000, S('/a', 3)), {'advance': 100001},
                                  {'advance': 120000}])
case('schedules', 'batch', base + [sc(1, 40000, {'op': 'batch', 'commands': [S('/a', 9), S('/b', 9)]}),
                                   {'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 5, 'target': '/z', 'value': 3}, {'advance': 50000}])
case('schedules', 'fails-later', base + [sc(1, 40000, S('/a', 1)), {'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 0, 'target': '/z',
                                         'expression': {'divide': [1, {'subtract': [{'path': '/a'}, 1]}]}}, {'advance': 50000}])
# A long advance that fails after its first 240 steps (2 s): the original engine keeps the first chunk
# (/z set at 1 s), so the SDK runs this case with its chunked advance (advance_chunk_steps 240).
case('chunks', 'partial-commit', base + [D('/d', 1), sc(1, 1000000, S('/z', 7)),
                                         sc(2, 2500000, E('/r', {'divide': [1, {'path': '/d'}]})), S('/d', 0),
                                         {'advance': 3000000}, {'advance': 1000}])
case('schedules', 'in-use', base + [sc(1, 40000, S('/b', 1)), {'op': 'remove-value', 'path': '/b'}, {'op': 'remove-value', 'path': '/a'},
                                    {'op': 'remove-value', 'path': '/nothing'}])
# Batch and transactions.
case('batch', 'deferred', base + [{'op': 'trigger', 'id': 1, 'source': '/a', 'threshold': 5, 'target': '/z', 'value': 1, 'action': 'increment'},
                                  [S('/a', 9), S('/a', 1)], [S('/a', 9), S('/b', 1)]])
case('batch', 'rollback', base + [[S('/a', 9), S('/missing', 1)], [S('/a', 8), D('/new', 1)]])
case('batch', 'nested', base + [[{'op': 'batch', 'commands': [S('/a', 1)]}], [sc(1, 5, S('/a', 1))], [5]])
case('batch', 'size', base + [[S('/a', i) for i in range(65)], [S('/a', i) for i in range(64)]])
# Define, set, remove.
case('values', 'define', [D('/n'), D('/n2', 3.5), D('/t', 'x'), D('/u', [1, 2]), D('/v', None, type='boolean'), D('/w', 1, type='string'),
                          D('/x', 'x', type='json'), D('/y', 1e12), D('/yy', 2e12), D('bad'), D('/n'), D('/q', {'a': 1}, type='number'),
                          D('/k', None, type='json'), D('/' + 'p' * 127), D('/' + 'p' * 128)])
case('values', 'set', base + [S('/a', 4), S('/a', 1e13), S('/s', 'y'), S('/s', 1), S('/f', False), S('/j', [1]), S('/j', 'z'),
                              {'op': 'set', 'path': '/a'}, {'op': 'set', 'path': '/a', 'value': 1, 'expression': 2},
                              {'op': 'set', 'path': '/a', 'value': 1, 'intentId': 1}, S('/missing', 1)])
case('values', 'readonly', [D('/ro', 1, readonly=True), S('/ro', 2), {'op': 'remove-value', 'path': '/ro'}, D('/ro', 4)])
case('values', 'capacity', [D(f'/v{i}', i) for i in range(66)])
case('values', 'slots', [D('/p', 1), D('/q', 2), {'op': 'remove-value', 'path': '/p'}, D('/r', 3), D('/p', 4)])

def main():
    results, passed = [], 0
    with tempfile.TemporaryDirectory() as tmp:
        for group, name, steps in cases:
            ok_old, info_old = run_old(steps)
            ok_new, info_new = run_new(steps, tmp, group == 'chunks')
            a, b = view(info_old), view(info_new)
            diffs = [k for k in a if a[k] != b[k]]
            if ok_old != ok_new: diffs.insert(0, 'accepted')
            same = not diffs
            passed += same
            row = {'group': group, 'case': name, 'steps': len(steps), 'match': same}
            if not same:
                row['differences'] = {k: {'old': a[k], 'sdk': b[k]} for k in diffs if k != 'accepted'}
                if 'accepted' in diffs: row['accepted'] = {'old': ok_old, 'sdk': ok_new}
            results.append(row)
    groups = {}
    for r in results:
        g = groups.setdefault(r['group'], [0, 0]); g[0] += r['match']; g[1] += 1
    summary = {'cases': len(results), 'matching': passed, 'groups': {k: f'{v[0]}/{v[1]}' for k, v in groups.items()},
               'steps': sum(r['steps'] for r in results)}
    OUT.mkdir(parents=True, exist_ok=True)
    json.dump({'summary': summary, 'cases': results}, open(OUT / 'decl-parity.json', 'w'), indent=1)
    print(json.dumps(summary))
    for r in results:
        if not r['match']: print('MISMATCH', r['group'], r['case'], json.dumps({k: r[k] for k in r if k in ('accepted', 'differences')})[:600])

if __name__ == '__main__':
    main()
