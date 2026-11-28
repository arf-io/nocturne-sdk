"""Compare graph node positions from nocturne-tui-sdk with nt_graph_spatial_layout.

Each case builds the same graph in a fresh old scene and in the graph-3d
example's `layout` command. The old engine reports positions through its
info API with six decimals; the new values are printed with 17 digits.
A case is `printed_equal` when every coordinate rounds to the same six
decimals the way the old info writer rounds, and `bit_equal` when every
new position's 24 bytes occur in the old scene's snapshot (the engine
stores the target position as three IEEE doubles).

usage: graph_layouts.py [--json OUT]
"""
import json, struct, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK, REPO, OUT
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
import os
EXAMPLE = Path(os.environ.get('GRAPH_3D', REPO / 'build-graph3d' / 'graph_3d'))
LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))

WORK = {'nodes': [1, 2, 3, 4, 5, 6, 7, 8],
        'edges': [(1, 2), (2, 3), (3, 4), (3, 5), (4, 6), (4, 7), (5, 7), (5, 8)]}
# Cycles, a self loop, disconnected components and ids whose decimal order differs from numeric order.
TANGLE = {'nodes': [3, 1, 2, 10, 11, 12, 20, 25, 100, 9],
          'edges': [(1, 2), (2, 3), (3, 1), (10, 10), (11, 12), (12, 11), (25, 100), (2, 10), (9, 100), (1, 3)]}

def cases():
    out = []
    for graph_name, graph in [('work', WORK), ('tangle', TANGLE)]:
        for mode in ['layered', 'force', 'radial']:
            for dims in [2, 3]:
                for orient in ['TB', 'LR']:
                    out.append({'name': f'packed-{graph_name}-{mode}-{dims}d-{orient}', 'graph': graph,
                                'profile': 'source', 'mode': mode, 'dimensions': dims, 'orientation': orient})
    base = {'graph': TANGLE, 'profile': 'source', 'dimensions': 3}
    out += [
        dict(base, name='packed-defaults'),
        dict(base, name='packed-force-0-iterations', mode='force', iterations=0),
        dict(base, name='packed-force-800-iterations', mode='force', iterations=800, seed=7),
        dict(base, name='packed-force-controls', mode='force', seed=4294967295, nodeGap=3, layerGap=40,
             depthGap=0, repulsion=500, spring=1, linkLength=1, damping=0, timeStep=1, collision=0, sweeps=0),
        dict(base, name='packed-layered-sizes-weights', mode='layered', sweeps=24, nodeGap=.5,
             sizes={1: (12, 4), 10: (.1, 80), 100: (80, .1)}, weights={(1, 2): 100, (25, 100): .01}),
        dict(base, name='packed-force-sizes-weights', mode='force',
             sizes={1: (12, 4), 10: (.1, 80), 100: (80, .1)}, weights={(1, 2): 100, (25, 100): .01}),
        dict(base, name='packed-force-pins', mode='force', pins={2: (5, -7, 3), 25: (-20, 4, -9)}),
        dict(base, name='packed-force-odd-weights', mode='force',
             weights={(1, 2): 2, (2, 3): 3, (3, 1): .37, (11, 12): 55, (25, 100): 7.5}),
        dict(base, name='packed-layered-pins', mode='layered', pins={2: (5, -7, 3)}),
        dict(base, name='packed-radial-pins-2d', mode='radial', dimensions=2, pins={11: (1, 2, 3)}),
        dict(base, name='packed-coincident-pins', mode='force', pins={1: (4, 4, 4), 2: (4, 4, 4)}),
    ]
    for mode in ['layered', 'force', 'radial']:
        for dims in [2, 3]:
            for graph_name, graph in [('work', WORK), ('tangle', TANGLE)]:
                out.append({'name': f'grid-{graph_name}-{mode}-{dims}d', 'graph': graph, 'profile': 'measured',
                            'mode': mode, 'dimensions': dims, 'spacing': 30, 'iterations': 80})
    out += [
        {'name': 'grid-force-spacing-iterations', 'graph': TANGLE, 'profile': 'measured', 'mode': 'force',
         'dimensions': 3, 'spacing': 120, 'iterations': 512},
        {'name': 'grid-layered-pins', 'graph': WORK, 'profile': 'measured', 'mode': 'layered',
         'dimensions': 3, 'spacing': 5, 'iterations': 1, 'pins': {3: (9, 9, 9)}},
    ]
    return out

PACKED_KEYS = {'seed': 'seed', 'iterations': 'iterations', 'sweeps': 'sweeps', 'nodeGap': 'node_gap',
               'layerGap': 'layer_gap', 'depthGap': 'depth_gap', 'repulsion': 'repulsion', 'spring': 'spring',
               'linkLength': 'link_length', 'damping': 'damping', 'timeStep': 'time_step', 'collision': 'collision'}
PACKED_DEFAULTS = {'seed': 2030, 'iterations': 180, 'sweeps': 8, 'nodeGap': 14, 'layerGap': 17, 'depthGap': 4,
                   'repulsion': 65, 'spring': .04, 'linkLength': 13, 'damping': .76, 'timeStep': .3, 'collision': 1}

def creation_position(slot):
    """Where the old engine places a new node (by slot) before any layout."""
    return ((slot % 3 - 1) * 38, 18 - (slot // 3) * 20, 0)

def run_old(case):
    graph = case['graph']; pins = case.get('pins', {})
    with NativeScene(library=LIB, seed=2030) as s:
        s.command({'op': 'resize', 'width': 160, 'height': 52})
        s.command({'op': 'camera', 'position': [0, 8, 162], 'yaw': 0, 'pitch': 0, 'fov': 64})
        for node in graph['nodes']:
            command = {'op': 'node', 'id': node, 'label': f'Node {node}', 'kind': 'Kind'}
            if node in pins:
                command.update(position=list(pins[node]), pinned=True)
            s.command(command)
        for a, b in graph['edges']:
            s.command({'op': 'edge', 'from': a, 'to': b, 'kind': 'contains'})
        if case['profile'] == 'source':
            command = {'op': 'layout', 'profile': 'source', 'dimensions': case['dimensions'],
                       'mode': case.get('mode', 'layered')}
            if 'orientation' in case: command['orientation'] = case['orientation']
            for key in PACKED_KEYS:
                if key in case: command[key] = case[key]
            if 'sizes' in case:
                command['nodeSizes'] = [{'id': k, 'width': w, 'height': h} for k, (w, h) in case['sizes'].items()]
            if 'weights' in case:
                command['edgeWeights'] = [{'from': a, 'to': b, 'kind': 'contains', 'weight': w}
                                          for (a, b), w in case['weights'].items()]
        else:
            command = {'op': 'layout', 'dimensions': case['dimensions'], 'mode': case['mode'],
                       'spacing': case['spacing'], 'iterations': case['iterations']}
        s.command(command)
        info = s.info()
        snapshot = s.snapshot()
        nodes = {n['id']: n for n in info['nodes']}
        return info, nodes, snapshot

def spec_for(case, old_nodes):
    graph = case['graph']; pins = case.get('pins', {}); lines = []
    if case['profile'] == 'source':
        lines += ['kind packed', 'math old', f"mode {case.get('mode', 'layered')}",
                  f"axis {'down' if case.get('orientation', 'LR') == 'TB' else 'across'}",
                  f"flat {1 if case['dimensions'] == 2 else 0}", 'exact 1']
        for key, name in PACKED_KEYS.items():
            lines.append(f"{name} {case.get(key, PACKED_DEFAULTS[key])!r}")
        sizes = case.get('sizes', {})
        for node in graph['nodes']:
            x, y, z = pins.get(node, (0, 0, 0)); w, h = sizes.get(node, (5, 3))
            lines.append(f"node {node} {1 if node in pins else 0} {x!r} {y!r} {z!r} {w!r} {h!r}")
        weights = case.get('weights', {})
        for a, b in graph['edges']:
            lines.append(f"edge {a} {b} {weights.get((a, b), 1)!r}")
    else:
        lines += ['kind grid', 'math old', f"mode {case['mode']}", f"flat {1 if case['dimensions'] == 2 else 0}",
                  f"spacing {case['spacing']!r}", f"iterations {case['iterations']}", 'seed 2030',
                  'origin 0 12 0' if case['mode'] == 'layered' else 'origin 0 0 0',
                  'cards 48 64 162']
        for slot, node in enumerate(graph['nodes']):
            x, y, z = pins.get(node, creation_position(slot))
            w, h = old_nodes[node]['card']['width'], old_nodes[node]['card']['height']
            lines.append(f"node {node} {1 if node in pins else 0} {x!r} {y!r} {z!r} card {w} {h}")
        for a, b in graph['edges']:
            lines.append(f"edge {a} {b} 1")
    return '\n'.join(lines) + '\n'

def printed(v):
    n = int(v * 1000000 + (-.5 if v < 0 else .5))
    return n

def compare(case, kernels='old'):
    info, old_nodes, snapshot = run_old(case)
    spec = spec_for(case, old_nodes).replace('math old', f'math {kernels}')
    result = subprocess.run([EXAMPLE, 'layout'], input=spec, capture_output=True, text=True)
    if result.returncode:
        return {'case': case['name'], 'error': result.stdout + result.stderr}
    new = {}
    for line in result.stdout.splitlines():
        parts = line.split()
        if parts[0] == 'node':
            new[int(parts[1])] = tuple(float(v) for v in parts[2:5])
    printed_equal = bit_equal = 0; worst = 0.0; detail = []
    for node, pos in new.items():
        old = old_nodes[node]['targetPosition']
        same = all(printed(a) == round(b * 1e6) for a, b in zip(pos, old))
        printed_equal += same
        bit_equal += struct.pack('<3d', *pos) in snapshot
        worst = max(worst, max(abs(a - b) for a, b in zip(pos, old)))
        if not same: detail.append({'id': node, 'old': old, 'new': pos})
    return {'case': case['name'], 'nodes': len(new), 'printed_equal': printed_equal, 'bit_equal': bit_equal,
            'max_abs_difference': worst, 'mismatches': detail[:4]}

def main():
    rows = [compare(case) for case in cases()]
    if '--libm' in sys.argv:
        rows += [dict(compare(case, 'libm'), kernels='libm') for case in cases()]
    for row in rows: print(json.dumps(row))
    if '--json' in sys.argv:
        json.dump(rows, open(sys.argv[sys.argv.index('--json') + 1], 'w'), indent=1)
    return rows

if __name__ == '__main__':
    main()
