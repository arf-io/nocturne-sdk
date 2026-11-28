"""Camera rig, action, flight and path scenarios, defined once.

Each scenario is a list of abstract steps. `old_commands` turns a step into
nocturne-tui-sdk JSON commands; `script_line` turns it into a line of the
camera-sky example's pose script. ('time', us) advances both clocks and
('print',) records the composed and carrier pose on both sides."""

RIG_OLD = {'chase': 'follow'}
STEP_OLD = {'orbit': 'orbit', 'escape': 'escape', 'falling': 'falling'}


def vec(v): return [float(x) for x in v]


def old_commands(step):
    op = step[0]
    if op == 'camera':
        x, y, z, yaw, pitch, roll = step[1:7]
        extra = step[7] if len(step) > 7 else {}
        return [dict(op='camera', profile='original', position=[x, y, z], yaw=yaw, pitch=pitch, roll=roll, **extra)]
    if op == 'plain-camera':
        x, y, z, yaw, pitch, roll = step[1:7]
        return [dict(op='camera', position=[x, y, z], yaw=yaw, pitch=pitch, roll=roll)]
    if op == 'target': return [dict(op='camera', profile='original', target=vec(step[1]))]
    if op == 'navigation': return [dict(op='camera', profile='original', navigation=step[1])]
    if op == 'rig': return [{'op': 'camera-controls', 'enabled': True, 'rig': RIG_OLD.get(step[1], step[1])}]
    if op == 'axis':
        i, action, invert, sens = step[1:5]
        return [{'op': 'camera-controls', 'inputAxes': {'xyz'[i]: dict(action=action, invert=bool(invert), sensitivity=sens)}}]
    if op == 'anchor': return [{'op': 'camera-controls', 'anchor': None if step[1] is None else vec(step[1])}]
    if op == 'crane': return [{'op': 'camera-controls', 'crane': dict(pivot=vec(step[1]), boom=vec(step[2]))}]
    if op == 'head': return [{'op': 'camera-controls', 'head': dict(position=vec(step[1]), rotation=vec(step[2]))}]
    if op == 'chase': return [{'op': 'camera-controls', 'follow': dict(target=dict(kind='point', point=vec(step[1])))}]
    if op == 'chase-node': return [{'op': 'camera-controls', 'follow': dict(target=dict(kind='node', id=step[1]))}]
    if op == 'input': return [{'op': 'camera-input', 'delta': vec(step[1:4]), 'pan': bool(step[4]) if len(step) > 4 else False}]
    if op == 'turn': return [{'op': 'camera-action', 'action': 'rotate', 'yaw': step[1], 'pitch': step[2]}]
    if op == 'move': return [{'op': 'camera-action', 'action': 'move', 'local': vec(step[1:4])}]
    if op == 'dolly': return [{'op': 'camera-action', 'action': 'dolly', 'units': step[1]}]
    if op == 'fit':
        w, h, pad, points = step[1:5]
        return [{'op': 'camera-action', 'action': 'fit', 'width': w, 'height': h, 'padding': pad, 'points': [vec(p) for p in points]}]
    if op == 'steps':
        profile, steps = step[1], step[2]
        out = []
        for s in steps:
            d = {k: v for k, v in s.items()}
            if 'target' in d: d['target'] = vec(d['target'])
            out.append(d)
        command = {'op': 'flight', 'steps': out}
        if profile == 'constant': command['profile'] = 'original'
        return [command]
    if op == 'cruise':
        cruise = {'speed': step[1]}
        if len(step) > 2: cruise['heading'] = {'yaw': step[2], 'pitch': step[3]}
        return [{'op': 'flight', 'profile': 'original', 'cruise': cruise}]
    if op == 'orbit':
        mode, target, period, rate, bank = step[1:6]
        return [{'op': 'flight', 'profile': 'original', 'orbit': dict(mode=mode, target=vec(target), periodSeconds=period, radialRate=rate, bank=bank)}]
    if op == 'look': return [{'op': 'look', 'yaw': step[1], 'pitch': step[2], 'roll': step[3]}]
    if op == 'screen':
        return [dict(op='resize', width=step[1], height=step[2]), dict(op='environment', stars=0),
                dict(op='floor', enabled=False, visible=False)]
    if op == 'mesh':
        return [dict(op='mesh', triangles=[dict(a=vec(t[0]), b=vec(t[1]), c=vec(t[2]), color=0x8899aa) for t in step[1]])]
    if op in ('press', 'drag-to', 'lift'):
        phase = {'press': 'down', 'drag-to': 'move', 'lift': 'up'}[op]
        return [dict(op='pointer', phase=phase, x=step[1], y=step[2], button=step[5] if len(step) > 5 else 0)]
    if op == 'node': return [{'op': 'node', 'id': step[1], 'label': 'N', 'position': vec(step[2])}]
    if op == 'path':
        ident, target, speed, mode, closed, points = step[1:7]
        family, tid = target
        return [{'op': 'path-travel', 'id': ident, 'target': {'family': family, 'id': tid}, 'points': [vec(p) for p in points],
                 'speed': speed, 'mode': mode, 'closed': closed}]
    return []


def num(v): return repr(float(v))


def script_lines(step):
    op = step[0]
    if op in ('camera', 'plain-camera'): return ['camera ' + ' '.join(num(v) for v in step[1:7])]
    if op == 'target': return ['target ' + ' '.join(num(v) for v in step[1])]
    if op == 'rig': return ['rig ' + step[1]]
    if op == 'axis': return ['axis %d %s %d %s' % (step[1], step[2], int(step[3]), num(step[4]))]
    if op == 'anchor': return ['anchor none' if step[1] is None else 'anchor ' + ' '.join(num(v) for v in step[1])]
    if op == 'crane': return ['crane ' + ' '.join(num(v) for v in list(step[1]) + list(step[2]))]
    if op == 'head': return ['head ' + ' '.join(num(v) for v in list(step[1]) + list(step[2]))]
    if op == 'chase': return ['chase ' + ' '.join(num(v) for v in step[1])]
    if op == 'chase-node': return ['chase-path']
    if op == 'input': return ['input ' + ' '.join(num(v) for v in step[1:4]) + (' pan' if len(step) > 4 and step[4] else '')]
    if op == 'turn': return ['turn %s %s' % (num(step[1]), num(step[2]))]
    if op == 'move': return ['move ' + ' '.join(num(v) for v in step[1:4])]
    if op == 'dolly': return ['dolly ' + num(step[1])]
    if op == 'fit': return ['fit %s %s %s ' % (num(step[1]), num(step[2]), num(step[3])) + ' '.join(num(v) for p in step[4] for v in p)]
    if op == 'steps':
        lines = ['steps ' + step[1]]
        for s in step[2]:
            kind = s['kind']
            if kind in ('orbit', 'escape', 'falling'):
                t = s.get('target', [0, 0, 0])
                lines.append('step %s %s %s %s %s %d %s %s %s %s %s' % (kind, num(s.get('durationMs', 1000)), num(s.get('speed', 0)),
                             num(s.get('yaw', 0)), num(s.get('bank', 0)), int(s.get('coordinated', True)), num(t[0]), num(t[1]), num(t[2]),
                             num(s.get('radius', 40)), num(s.get('pitch', 0))))
                continue
            degrees = s.get('yaw', 0) if kind == 'turn' else s.get('roll', 0) if kind == 'roll' else s.get('pitch', 0)
            bank = s.get('bank', 28 if step[1] == 'constant' else 0)
            lines.append('step %s %s %s %s %s %d' % (kind, num(s.get('durationMs', 1000)), num(s.get('speed', 0)), num(degrees),
                                                     num(bank), int(s.get('coordinated', True))))
        return lines + ['fly']
    if op == 'cruise': return ['cruise ' + ' '.join(num(v) for v in step[1:])]
    if op == 'orbit': return ['orbit %s %s %s %s %s' % (step[1], ' '.join(num(v) for v in step[2]), num(step[3]), num(step[4]), num(step[5]))]
    if op == 'look': return ['look ' + ' '.join(num(v) for v in step[1:4])]
    if op == 'path':
        ident, target, speed, mode, closed, points = step[1:7]
        return ['path %s %s %s %d ' % (target[0], num(speed), mode, int(closed)) + ' '.join(num(v) for p in points for v in p)]
    if op == 'screen': return ['screen %d %d %d %d' % (step[1], step[2], step[1], step[2] - 4)]
    if op == 'mesh': return ['mesh ' + ' '.join(num(v) for p in t for v in p) for t in step[1]]
    if op == 'press': return ['grab %s %s' % (num(step[1]), num(step[2]))]
    if op == 'drag-to': return ['drag %s %s' % (num(step[3]), num(step[4])) + (' pan' if len(step) > 5 and step[5] == 2 else '')]
    if op == 'lift': return ['release']
    if op == 'time': return ['time %d' % step[1]]
    if op == 'print': return ['print']
    if op == 'print-path': return ['print-path']
    return []


def timeline(times):
    out = []
    for t in times: out += [('time', t), ('print',)]
    return out


ORIGIN = ('camera', 0, 10, 40, 0, -14, 0)
SQUARE = [[-6, 2, -6], [6, 2, -6], [6, 2, 6], [-6, 2, 6]]


def inputs(seq, start=0):
    """Interleave input events with prints at successive 100 ms ticks."""
    out, t = [], start
    for delta in seq:
        t += 100000
        out += [('time', t), ('input',) + tuple(delta), ('print',)]
    return out


def gesture(start, moves, t0, button=0):
    """Press at start, move through absolute positions, release; print after each move."""
    out, t, (x, y) = [('time', t0), ('render',), ('press', start[0], start[1], 0, 0, button)], t0, start
    for nx, ny in moves:
        t += 50000
        out += [('time', t), ('drag-to', nx, ny, nx - x, ny - y, button), ('print',)]
        x, y = nx, ny
    return out + [('lift', x, y, 0, 0, button)]


WALL = [[[-12, -6, -4], [12, -6, -4], [12, 10, -4]], [[-12, -6, -4], [12, 10, -4], [-12, 10, -4]],
        [[-20, -6, 6], [20, -6, 6], [0, -6, -30]]]

SCENARIOS = {
    'rig-orbit': [ORIGIN, ('rig', 'orbit')] + inputs([(10, 0, 0), (0, 6, 0), (-25, -3, 0), (0, 0, 4), (40, 12, 0), (5, 5, 5, 1)]),
    'rig-orbit-anchor': [ORIGIN, ('rig', 'orbit'), ('anchor', [5, 0, -5])] + inputs([(15, 0, 0), (0, 10, 0), (-30, -8, 0), (0, 0, -3), (60, 0, 0), (0, -20, 0)]),
    'rig-head': [ORIGIN, ('rig', 'head')] + inputs([(10, 0, 0), (0, 6, 0), (-25, -3, 0), (0, 0, 4), (3, 3, 3, 1), (40, 12, 9)]),
    'rig-dolly': [ORIGIN, ('rig', 'dolly')] + inputs([(10, 0, 0), (0, 6, 0), (-25, -3, 0), (0, 0, 4), (3, 3, 3, 1), (40, 12, 9)]),
    'rig-crane': [ORIGIN, ('rig', 'crane'), ('crane', [0, 0, 0], [0, 12, 36])] + inputs([(10, 0, 0), (0, 6, 0), (-25, -3, 0), (0, 0, 4), (3, 3, 3, 1), (40, 12, 9)]),
    'rig-chase': [ORIGIN, ('chase', [4, 0, -4]), ('rig', 'chase')] + inputs([(10, 0, 0), (0, 6, 0), (-25, -3, 0), (0, 0, 4), (3, 3, 3, 1), (40, 12, 9)]),
    'rig-spacecraft': [('camera', 0, 0, 0, 45, 0, 0), ('rig', 'spacecraft'), ('head', [1, 2, 3], [0, 10, 0])] +
                      inputs([(-30, 0, 0), (0, 12, 0), (0, 0, 20), (8, -4, 2), (3, 3, 3, 1), (-50, 20, -10)]),
    'rig-remap': [ORIGIN, ('rig', 'orbit'), ('axis', 0, 'look-z', 0, 1.5), ('axis', 1, 'pan-y', 1, .25), ('axis', 2, 'orbit-z', 0, 2)] +
                 inputs([(10, 0, 0), (0, 6, 0), (-25, -3, 0), (0, 0, 4), (40, 12, 9), (-7, -7, -7)]),
    'actions': [ORIGIN, ('navigation', 'orbit'), ('target', [0, 0, 0]),
                ('time', 100000), ('turn', 30, 10), ('print',), ('time', 200000), ('turn', -75, -40), ('print',),
                ('time', 300000), ('dolly', 12), ('print',), ('time', 400000), ('move', 3, -2, 5), ('print',),
                ('time', 500000), ('dolly', 80), ('print',),
                ('time', 600000), ('fit', 120, 40, 1.24, [[-10, -3, 0], [12, 4, -6], [0, 8, 3]]), ('print',)],
    'flight-banked': [('camera', 0, 0, 0, -18, 8, 12),
                      ('steps', 'constant', [dict(kind='turn', durationMs=18000, yaw=-90, speed=9, coordinated=True, bank=32)])] +
                     timeline([0, 1200000, 4500000, 9000000, 13500000, 18000000, 25000000]),
    'flight-flat': [('camera', 0, 0, 0, -18, 8, 12),
                    ('steps', 'constant', [dict(kind='turn', durationMs=18000, yaw=90, speed=9, coordinated=False, bank=32)])] +
                   timeline([0, 1200000, 4500000, 9000000, 13500000, 18000000, 25000000]),
    'flight-climb-roll-dive': [('camera', 0, 0, 0, -18, 8, 12),
                               ('steps', 'constant', [dict(kind='climb', durationMs=9000, pitch=22, speed=9),
                                                      dict(kind='roll', durationMs=6000, roll=60, speed=9),
                                                      dict(kind='dive', durationMs=12000, pitch=35, speed=9)])] +
                              timeline([0, 1200000, 9000000, 12000000, 15000000, 21000000, 27000000, 40000000]),
    'flight-cruise': [('camera', 0, 0, 0, -18, 8, 12), ('cruise', 14, 28, 12)] +
                     timeline([0, 1200000, 3000000, 6000000, 10000000, 20000000]),
    'flight-cruise-look': [('camera', 0, 0, 0, -18, 8, 12), ('cruise', 14, 28, 12), ('time', 1000000), ('look', 20, 30, 5)] +
                          timeline([1200000, 3000000]) + [('rig', 'orbit')] + inputs([(10, 4, 0), (0, 0, 2)], 3000000) +
                          timeline([6000000, 10000000]),
    'flight-orbit-stable': [('camera', 0, 4, 30, 0, 0, 0), ('orbit', 'stable', [0, 0, 0], 24, 1.2, 18)] +
                           timeline([0, 500000, 1200000, 6000000, 12000000, 30000000]),
    'flight-orbit-escape': [('camera', 0, 4, 30, 0, 0, 0), ('orbit', 'escape', [2, 1, -3], 12, 2.5, -20)] +
                           timeline([0, 500000, 1200000, 6000000, 12000000, 30000000]),
    'flight-orbit-falling': [('camera', 0, 4, 30, 0, 0, 0), ('orbit', 'falling', [0, 0, 0], 8, 9, 30)] +
                            timeline([0, 500000, 1200000, 6000000, 12000000, 30000000]),
    'flight-eased': [('plain-camera', 0, 10, 46, -24, 4, 0),
                     ('steps', 'eased', [dict(kind='cruise', durationMs=7000, speed=12),
                                         dict(kind='turn', durationMs=14000, speed=12, yaw=90, bank=26, coordinated=True),
                                         dict(kind='climb', durationMs=12000, speed=8, pitch=25),
                                         dict(kind='turn', durationMs=15000, speed=10, yaw=-110, bank=0, coordinated=False)])] +
                    timeline([0, 1200000, 7000000, 14000000, 21000000, 33000000, 48000000, 60000000]),
    'flight-eased-orbits': [('plain-camera', 0, 10, 46, -24, 4, 0),
                            ('steps', 'eased', [dict(kind='orbit', durationMs=8000, target=[0, 0, 0], radius=20, yaw=180, pitch=10, bank=15),
                                                dict(kind='escape', durationMs=6000, target=[0, 0, 0], radius=25, pitch=-5, bank=-10),
                                                dict(kind='falling', durationMs=6000, target=[3, 0, 3], radius=30, yaw=-90)])] +
                           timeline([0, 1200000, 4000000, 8000000, 11000000, 14000000, 17000000, 20000000, 26000000]),
    'rig-chase-path': [ORIGIN, ('node', 1, SQUARE[0]), ('path', 1, ('node', 1), 3, 'loop', True, SQUARE), ('chase-node', 1),
                       ('rig', 'chase')] + timeline([0, 1200000, 4000000, 9000000]) + inputs([(10, 4, 0)], 9000000) + timeline([17000000, 30000000]),
    # Pointer grabs: the picked point becomes the orbit pivot for the drag.
    'grab-empty': [('screen', 80, 24), ORIGIN, ('target', [3, 2, -5]), ('rig', 'orbit')] +
                  gesture((52, 9), [(55, 9), (60, 11), (58, 15), (50, 14), (47, 10), (44, 8)], 100000) +
                  inputs([(4, -2, 0)], 1000000) + [('time', 1100000), ('print',)],
    'grab-mesh': [('screen', 80, 24), ORIGIN, ('rig', 'orbit'), ('mesh', WALL)] +
                 gesture((40, 8), [(43, 8), (47, 10), (46, 13), (40, 12), (36, 9), (34, 7)], 100000) +
                 gesture((36, 11), [(38, 11), (42, 12), (40, 9)], 600000) + [('time', 900000), ('print',)],
    'grab-anchor': [('screen', 80, 24), ORIGIN, ('rig', 'orbit'), ('anchor', [-2, 1, 3]), ('mesh', WALL)] +
                   gesture((40, 10), [(44, 10), (48, 13), (43, 16), (38, 14), (35, 11), (33, 9)], 100000),
    'grab-crane-pan': [('screen', 80, 24), ORIGIN, ('rig', 'crane'), ('crane', [0, 0, 0], [0, 12, 36]), ('mesh', WALL)] +
                      gesture((40, 8), [(43, 8), (47, 10), (46, 13)], 100000) +
                      gesture((44, 9), [(40, 9), (38, 12), (39, 15)], 400000, 2),
    'path-camera': [('camera', 0, 0, 0, 10, -5, 0), ('path', 7, ('camera', 0), 3, 'loop', True, SQUARE)] +
                   [x for t in [0, 1200000, 4000000, 9000000, 17000000, 30000000] for x in [('time', t), ('print-path',)]],
}
