"""Compare the old engine's `surface`, `flow` and `float` atlas entries, the
original waterfall assembly and three flow and foam studies with
examples/surface-flow-float: simulated state first, then every cell of the
whole frame.

Scenes (old side):
  float      native/examples/shared_ocean.py at 160 x 52 (atlas `float`).
  surface    native/recipes.json `surface-lab` at 160 x 52 (atlas `surface`).
  flow       the surface-water study of native/tests/test_surface_water.py;
             the atlas recipe of `flow` is not public (see SIM.md).
  waterfall  native/examples/waterfall_scene.py, default configuration.
  channel    flow-rate, flow-sink and flow-surface over a curved ribbon.
  thickness  flow-thickness and flow-thickness-settings with flow-rate.
  foam       surface-foam-transport on the ocean grid.
  float_100x40  shared_ocean.py at its native size.

State, at every time:
  particles  each live particle, slot by slot: id, emitter, phase, Q16
             position and velocity, birth step, life (exact tuples).
  deposits   individual deposits and tiles: ids, owners, triangles, counts,
             positions (the old engine reports these to 6 decimals).
  numbers    surface wetness and heat, the floor's wetness (to the 6 decimals
             the old info() prints), foam (density, ledgers, transfers),
             water cells, floating bodies, flow ports (volume and rate),
             flow thickness (rate and depth), sinks, and every flow-volume
             face bit for bit; largest absolute difference per quantity.
Cells: the whole frame, glyph scalar, fg and bg (fg ignored on spaces).

Writes build-parity/sim-parity.json and docs/gallery/parity/<scene>.png."""
import ctypes as C, hashlib, json, os, struct, subprocess, sys
from pathlib import Path
from PIL import Image
sys.path.insert(0, str(Path(__file__).parent))
import compare
from paths import OLD_SDK, OUT, GALLERY, REPO
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
sys.path.insert(0, str(OLD_SDK / 'native/examples'))
from nocturne_native import NativeScene
EXAMPLE = Path(os.environ.get('SURFACE_FLOW_FLOAT', REPO / 'build-sff' / 'surface_flow_float'))
LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
TIMES = [0, 250000, 500000, 750000, 1000000, 1200000, 2000000, 3000000, 4000000]
SHEET_TIMES = (0, 500000, 1200000, 2000000, 4000000)
SURFACE_SLOT, SURFACE_STRIDE = 4498768, 168     # Surface wetness, heat in the old snapshot.
OUT.mkdir(parents=True, exist_ok=True)

class Recorder:
    def __init__(self): self.commands = []
    def command(self, c): self.commands.append(c)

def ocean(width, height):
    import shared_ocean
    r = Recorder(); shared_ocean.build_scene(r)
    return r.commands + ([{'op': 'resize', 'width': width, 'height': height}] if (width, height) != (100, 40) else [])

def float_scene(): return ocean(160, 52), []
def float_native(): return ocean(100, 40), []

def surface_scene():
    recipe = next(r for r in json.load(open(OLD_SDK / 'native/recipes.json')) if r['id'] == 'surface-lab')
    return recipe['commands'] + [{'op': 'resize', 'width': 160, 'height': 52}], []

def flow_scene():
    """Rain from a flow's spray stage collecting on the left cell,
    evaporating with a 0.5 s time constant."""
    return [{'op': 'resize', 'width': 160, 'height': 52},
            {'op': 'environment', 'background': 0x0b1424, 'stars': 0, 'sampling': 'braille'},
            {'op': 'camera', 'position': [0, 9, 9], 'pitch': -50, 'span': 18, 'orthographic': True},
            {'op': 'prompt', 'active': False, 'alpha': 0},
            {'op': 'surface', 'id': 1},
            {'op': 'floor', 'enabled': False, 'visible': True},
            {'op': 'mesh', 'triangles': [{'a': [-5, 0, -2], 'b': [-1, 0, -2], 'c': [-3, 0, 2], 'surfaceId': 1, 'color': 0x76b5bb},
                                         {'a': [1, 0, -2], 'b': [5, 0, -2], 'c': [3, 0, 2], 'surfaceId': 1, 'color': 0x76b5bb}]},
            {'op': 'surface-water', 'surfaceId': 1, 'capacity': 1, 'evaporationUs': 500000},
            {'op': 'emitter', 'id': 1, 'effect': 'weather/rain-threads', 'count': 0, 'position': [-3, 1, -.5],
             'extent': [0, 0, 0], 'spread': [0, 0, 0], 'velocity': [0, -240, 0], 'gravity': [0, 0, 0], 'wind': [0, 0, 0],
             'drag': 0, 'collision': True, 'colliders': {'surfaces': [1]}, 'lifetimeMinMs': 10000, 'lifetimeMaxMs': 10000},
            {'op': 'flow', 'id': 1, 'flux': .4, 'stages': [{'name': 'spray'}]},
            {'op': 'flow-spray', 'flowId': 1, 'emitterId': 1, 'fraction': .5, 'particleVolume': .02}], []

def base(background, camera):
    return [{'op': 'resize', 'width': 160, 'height': 52}, {'op': 'environment', 'background': background, 'stars': 0},
            dict({'op': 'camera'}, **camera)]

def waterfall_scene():
    """The module installed into a caller's scene: the caller chooses the
    camera and an environment without stars."""
    import waterfall_scene
    return [{'op': 'resize', 'width': 160, 'height': 52}, {'op': 'environment', 'stars': 0},
            {'op': 'camera', 'position': [10, 7, 12], 'yaw': -35, 'pitch': -18, 'fov': 60}] + \
        waterfall_scene.build_waterfall_commands(), []

def channel_scene():
    c = base(0x0c1622, {'position': [0, 14, 16], 'pitch': -40, 'fov': 60})
    c += [{'op': 'surface', 'id': 1, 'wetnessDarkening': .25}, {'op': 'surface', 'id': 2, 'wetnessDarkening': .6},
          {'op': 'ribbon', 'append': True, 'points': [[-9, 1, -4], [-4, 1.5, -1], [0, 1, 2], [5, .5, 0], [9, .3, -3]],
           'width': 1.6, 'interpolation': 'catmull-rom', 'subdivisions': 6, 'surfaceId': 1, 'color': 0x65bad6, 'alpha': .85},
          {'op': 'mesh', 'append': True, 'triangles': [
              {'a': [5, 0, -6], 'b': [5, 0, 0], 'c': [12, 0, -6], 'surfaceId': 2, 'color': 0x466675},
              {'a': [12, 0, -6], 'b': [5, 0, 0], 'c': [12, 0, 0], 'surfaceId': 2, 'color': 0x466675}]},
          {'op': 'flow', 'id': 1, 'flux': 1.5, 'stages': [{'name': 'channel', 'delayUs': 300000, 'tailUs': 400000},
                                                          {'name': 'outfall', 'delayUs': 100000, 'tailUs': 250000}]},
          {'op': 'flow-surface', 'surfaceId': 1, 'flowId': 1, 'stage': 'channel', 'referenceFlux': 2},
          {'op': 'flow-sink', 'surfaceId': 2, 'flowId': 1, 'fraction': .8, 'capacity': 3, 'evaporationUs': 1500000}]
    return c, [(1000000, {'op': 'flow-rate', 'id': 1, 'flux': 3.5}), (2500000, {'op': 'flow-rate', 'id': 1, 'flux': .2})]

def thickness_scene():
    c = base(0x101820, {'position': [8, 9, 14], 'yaw': -25, 'pitch': -28, 'fov': 60})
    c += [{'op': 'surface', 'id': 1, 'wetnessDarkening': .25},
          {'op': 'mesh', 'append': True, 'triangles': [{'a': [-10, 0, -6], 'b': [-10, 0, 6], 'c': [10, 0, -6], 'color': 0x2a3430},
                                                       {'a': [10, 0, -6], 'b': [-10, 0, 6], 'c': [10, 0, 6], 'color': 0x2a3430}]},
          {'op': 'ribbon', 'append': True, 'points': [[-8, 2, -3], [-2, 1.5, -1], [4, 1, 1]], 'width': 3, 'surfaceId': 1,
           'color': 0x5fb0cf, 'alpha': .8},
          {'op': 'flow', 'id': 1, 'flux': 1, 'stages': [{'name': 'reach', 'delayUs': 200000, 'tailUs': 500000}]},
          {'op': 'flow-surface', 'surfaceId': 1, 'flowId': 1, 'stage': 'reach', 'referenceFlux': 2},
          {'op': 'flow-thickness', 'surfaceId': 1, 'width': 3, 'speed': 1.5, 'maxDepth': 1.2, 'direction': [0, 1, 0]}]
    return c, [(1200000, {'op': 'flow-rate', 'id': 1, 'flux': 3}),
               (2000000, {'op': 'flow-thickness-settings', 'surfaceId': 1, 'width': 2.4}),
               (3000000, {'op': 'flow-thickness-settings', 'surfaceId': 1, 'width': 3, 'speed': 2.5})]

def foam_scene():
    keep = [c for c in ocean(100, 40) if c['op'] in ('environment', 'camera', 'surface', 'mesh', 'surface-waves', 'surface-foam')]
    return [{'op': 'resize', 'width': 160, 'height': 52}] + keep + [
        {'op': 'floor', 'enabled': False, 'visible': False},
        {'op': 'surface-foam-transport', 'surfaceId': 1, 'velocity': [1.5, .6]}], []


# ---- Studies of what no atlas scene exercises: the old floor and emitters ----

def study(background, camera):
    return [{'op': 'resize', 'width': 160, 'height': 52},
            {'op': 'environment', 'background': background, 'stars': 0, 'sampling': 'braille'},
            dict({'op': 'camera', 'fov': 60}, **camera), {'op': 'prompt', 'active': False, 'alpha': 0}]

CALM = {'spread': [0, 0, 0], 'wind': [0, 0, 0], 'windVariation': [0, 0, 0], 'drag': 0, 'lift': 0, 'flutterAmount': 0}
FLOOR = {'colliders': {'floor': True}}

def emitter(id, effect, **fields):
    return dict({'op': 'emitter', 'id': id, 'effect': effect}, **fields)

def retention_scene(retention=True):
    """Leaves kept 1.5 s on a collector, fading over the last 0.8 s (6 deposits,
    then 4 tiles); snow kept 2 s on the floor, fading over 1 s (30, then 10)."""
    keep = lambda ms, fade: {'retentionMs': ms, 'fadeMs': fade} if retention else {}
    c = study(0x101820, {'position': [0, 14, 22], 'pitch': -32})
    c += [dict({'op': 'floor', 'enabled': True, 'visible': True, 'maxIndividual': 30, 'maxTiles': 10}, **keep(2000, 1000)),
          dict({'op': 'surface', 'id': 1, 'reentrainWindSpeed': 0, 'maxIndividual': 6, 'maxTiles': 4,
                'overflow': 'merge-to-field'}, **keep(1500, 800)),
          {'op': 'mesh', 'triangles': [{'a': [-12, 0, -5], 'b': [-1, 2, -5], 'c': [-1, 2, 5], 'surfaceId': 1, 'color': 0x526f78, 'alpha': .85},
                                       {'a': [-12, 0, -5], 'b': [-1, 2, 5], 'c': [-12, 0, 5], 'surfaceId': 1, 'color': 0x526f78, 'alpha': .85}]},
          emitter(1, 'weather/autumn-drift', count=40, runningTimeMs=3000, position=[-6, 10, 0], extent=[8, 0, 8],
                  velocity=[0, -8, 0], gravity=[0, -2, 0], lifetimeMinMs=10000, lifetimeMaxMs=10000,
                  colliders={'surfaces': [1]}, **CALM),
          emitter(2, 'weather/snow-dust', count=60, runningTimeMs=3000, position=[6, 8, 0], extent=[8, 0, 8],
                  velocity=[0, -6, 0], gravity=[0, -3, 0], lifetimeMinMs=10000, lifetimeMaxMs=10000, **FLOOR, **CALM)]
    return c, []

def relift_scene(speed=1.5):
    """Leaves settling on the floor and lifted again by a 2.7 unit/s wind above 1.5."""
    c = study(0x0e1612, {'position': [0, 12, 20], 'pitch': -30})
    c += [{'op': 'floor', 'enabled': True, 'visible': True, 'reentrainWindSpeed': speed, 'maxIndividual': 40},
          emitter(1, 'weather/autumn-drift', count=30, runningTimeMs=1500, position=[-3, 6, 0], extent=[10, 0, 6],
                  velocity=[0, -6, 0], gravity=[0, -4, 0], wind=[2.5, 0, 1], windVariation=[.5, 0, .5], drag=.8,
                  lifetimeMinMs=8000, lifetimeMaxMs=8000, **FLOOR)]
    return c, []

def floor_scene(enabled=True):
    """Rain splashing on the floor, cinders bouncing off it, snow settling into
    floor tiles past 12 deposits."""
    c = study(0x11151f, {'position': [0, 10, 18], 'pitch': -28})
    still = {'wind': [0, 0, 0], 'windVariation': [0, 0, 0]}
    c += [{'op': 'floor', 'enabled': enabled, 'visible': True, 'restitution': .5, 'friction': .3, 'reentrainWindSpeed': 0,
           'maxIndividual': 12, 'maxTiles': 20, 'overflow': 'merge-to-field'},
          emitter(1, 'weather/rain-threads', count=120, runningTimeMs=3000, position=[-6, 8, 0], extent=[6, 0, 6],
                  lifetimeMinMs=3000, lifetimeMaxMs=3000, **FLOOR, **still),
          emitter(2, 'weather/copper-cinders', count=40, runningTimeMs=2000, position=[4, 1, 0], deposit=False, **FLOOR, **still),
          emitter(3, 'weather/snow-dust', count=80, runningTimeMs=3000, position=[2, 3, -4], extent=[8, 0, 4], velocity=[0, -3, 0],
                  drag=.5, lifetimeMinMs=10000, lifetimeMaxMs=10000, **FLOOR, **still)]
    return c, []

def rate_scene(rate=40):
    """Births by rate (40/s for 2.5 s; 15/s for the default running time) and
    three seeded-jitter cycles of 12 births 0.4 s apart."""
    c = study(0x0c1622, {'position': [0, 10, 20], 'pitch': -25})
    still = {'wind': [0, 0, 0], 'windVariation': [0, 0, 0], 'collision': False, 'deposit': False}
    c += [{'op': 'floor', 'enabled': False, 'visible': True},
          emitter(1, 'weather/rain-threads', rate=rate, runningTimeMs=2500, position=[-6, 9, 0], extent=[6, 0, 4],
                  lifetimeMinMs=1500, lifetimeMaxMs=1500, **still),
          emitter(2, 'weather/snow-dust', rate=15, position=[5, 8, 0], extent=[6, 0, 4], lifetimeMinMs=4000, lifetimeMaxMs=4000,
                  collision=False, deposit=False),
          emitter(3, 'weather/rain-threads', count=12, cycles=3, gapMs=400, runningTimeMs=600, schedule='seeded-jitter',
                  position=[0, 6, -4], extent=[4, 0, 2], lifetimeMinMs=1000, lifetimeMaxMs=1000, **still)]
    return c, []

def endings_scene(styles=('settle', 'dissolve', 'gust', 'quench', 'disperse'), stop='dissolve'):
    """Each ending after a one-second emission with a 1.5 s tail; a rain stopped
    at 1.5 s with dissolve over 1 s."""
    c = study(0x100f18, {'position': [0, 8, 26], 'pitch': -12})
    c += [{'op': 'floor', 'enabled': False, 'visible': True}]
    effects = ['weather/snow-dust', 'weather/rain-threads', 'weather/autumn-drift', 'weather/copper-cinders', 'weather/copper-cinders']
    for i, (effect, style, x) in enumerate(zip(effects, styles, (-12, -7, -2, 3, 8))):
        extra = ({'position': [x, 9, 0], 'extent': [3, 0, 3], 'lifetimeMinMs': 5000, 'lifetimeMaxMs': 5000} if 'cinders' not in effect
                 else {'position': [x, .3, 0], 'extent': [2, .4, 2]})
        c.append(emitter(i + 1, effect, count=30, runningTimeMs=1000, tailMs=1500, endStyle=style, collision=False, deposit=False, **extra))
    c.append(emitter(6, 'weather/rain-threads', count=200, runningTimeMs=4000, position=[13, 9, 0], extent=[3, 0, 3],
                     collision=False, lifetimeMinMs=2000, lifetimeMaxMs=2000, endStyle='dissolve', tailMs=1000))
    return c, [(1500000, {'op': 'stop', 'id': 6, 'style': stop, 'tailMs': 1000})]

def ellipsoid_scene(distribution='uniform'):
    """The uniform ellipsoid (sphere, distribution uniform) beside the legacy
    sphere, a disc and a line, in the same extent."""
    c = study(0x0b1424, {'position': [0, 6, 22], 'pitch': -8})
    c += [{'op': 'floor', 'enabled': False, 'visible': True}]
    for i, (shape, x) in enumerate((('sphere', -9), ('sphere', -3), ('disc', 3), ('line', 9))):
        fields = dict(CALM, shape=shape, count=120, runningTimeMs=1000, position=[x, 5, 0], extent=[5, 4, 4], velocity=[0, 0, 0],
                      gravity=[0, -.2, 0], lifetimeMinMs=6000, lifetimeMaxMs=6000, collision=False, deposit=False)
        if i == 0: fields['distribution'] = distribution
        c.append(emitter(i + 1, 'weather/snow-dust', **fields))
    return c, []

def late_scene(sink_at=1000000, spray_at=1500000):
    """A flow whose sink is made at 1 s and whose spray begins at 1.5 s."""
    c = [{'op': 'resize', 'width': 160, 'height': 52},
         {'op': 'environment', 'background': 0x0b1424, 'stars': 0, 'sampling': 'braille'},
         {'op': 'camera', 'position': [0, 9, 9], 'pitch': -50, 'span': 18, 'orthographic': True},
         {'op': 'prompt', 'active': False, 'alpha': 0}, {'op': 'surface', 'id': 1},
         {'op': 'floor', 'enabled': False, 'visible': True},
         {'op': 'mesh', 'triangles': [{'a': [-5, 0, -2], 'b': [-1, 0, -2], 'c': [-3, 0, 2], 'surfaceId': 1, 'color': 0x76b5bb},
                                      {'a': [1, 0, -2], 'b': [5, 0, -2], 'c': [3, 0, 2], 'surfaceId': 1, 'color': 0x76b5bb}]},
         {'op': 'surface-water', 'surfaceId': 1, 'capacity': 1, 'evaporationUs': 500000},
         {'op': 'emitter', 'id': 1, 'effect': 'weather/rain-threads', 'count': 0, 'position': [-3, 1, -.5],
          'extent': [0, 0, 0], 'spread': [0, 0, 0], 'velocity': [0, -240, 0], 'gravity': [0, 0, 0], 'wind': [0, 0, 0],
          'drag': 0, 'collision': True, 'colliders': {'surfaces': [1]}, 'lifetimeMinMs': 10000, 'lifetimeMaxMs': 10000},
         {'op': 'flow', 'id': 1, 'flux': 1, 'stages': [{'name': 'run', 'delayUs': 200000, 'tailUs': 300000}]}]
    sink = {'op': 'flow-sink', 'surfaceId': 1, 'flowId': 1, 'fraction': .5, 'capacity': 2, 'evaporationUs': 800000}
    spray = {'op': 'flow-spray', 'flowId': 1, 'emitterId': 1, 'fraction': .3, 'particleVolume': .02}
    events = sorted([(sink_at, sink), (spray_at, spray)], key=lambda e: e[0])
    now = [e for t, e in events if t == 0]
    return c + now, [(t, e) for t, e in events if t > 0]

def full_scene(flood=2200):
    """A flood of 2200 drops over 0.5 s fills the 2048-particle pool (its last
    births are dropped); the spray's droplets wait for free slots until the
    flood expires at 2 s."""
    c = study(0x0b1424, {'position': [0, 10, 22], 'pitch': -25})
    still = {'wind': [0, 0, 0], 'windVariation': [0, 0, 0], 'collision': False, 'deposit': False}
    c += [{'op': 'floor', 'enabled': False, 'visible': True},
          emitter(1, 'weather/rain-threads', count=flood, runningTimeMs=500, position=[-5, 9, 0], extent=[8, 0, 4],
                  lifetimeMinMs=2000, lifetimeMaxMs=2000, **still),
          emitter(2, 'weather/rain-threads', count=0, position=[6, 7, 0], extent=[0, 0, 0], spread=[.4, 0, .4], velocity=[0, -3, 0],
                  gravity=[0, -2, 0], drag=0, lifetimeMinMs=1500, lifetimeMaxMs=1500, **still),
          {'op': 'flow', 'id': 1, 'flux': 1, 'stages': [{'name': 'run'}]},
          {'op': 'flow-spray', 'flowId': 1, 'emitterId': 2, 'fraction': 1, 'particleVolume': .05}]
    return c, []

# Each study with the feature removed, for the ablation table.
ABLATIONS = {
    'retention': ('retention 0', lambda: retention_scene(False)),
    'relift': ('reentrainWindSpeed 0', lambda: relift_scene(0)),
    'floor': ('floor disabled', lambda: floor_scene(False)),
    'rate': ('rate 20 instead of 40', lambda: rate_scene(20)),
    'endings': ('every ending drain', lambda: endings_scene(('drain',) * 5, 'drain')),
    'ellipsoid': ('distribution legacy', lambda: ellipsoid_scene('legacy')),
    'late': ('sink and spray made at 0', lambda: late_scene(0, 0)),
    'full': ('a flood of 1000 (the pool never fills)', lambda: full_scene(1000)),
}

# name: (commands, example scene, example size, atlas component)
SCENES = {
    'float': (float_scene, 'float', None, 'float'),
    'surface': (surface_scene, 'surface', None, 'surface'),
    'flow': (flow_scene, 'flow', None, 'flow'),
    'waterfall': (waterfall_scene, 'waterfall', None, None),
    'channel': (channel_scene, 'channel', None, None),
    'thickness': (thickness_scene, 'thickness', None, None),
    'foam': (foam_scene, 'foam', None, None),
    'float_100x40': (float_native, 'float', '100x40', None),
    'retention': (retention_scene, 'retention', None, None),
    'relift': (relift_scene, 'relift', None, None),
    'floor': (floor_scene, 'floor', None, None),
    'rate': (rate_scene, 'rate', None, None),
    'endings': (endings_scene, 'endings', None, None),
    'ellipsoid': (ellipsoid_scene, 'ellipsoid', None, None),
    'late': (late_scene, 'late', None, None),
    'full': (full_scene, 'full', None, None),
}

# ---- Old state --------------------------------------------------------------

def state_pointer(s):
    ctx = s._context if isinstance(s._context, int) else s._context.value
    return C.c_void_p(ctx + 8)                       # NrContext: two uint32 words, then State.

def old_flow(s):
    fn = s._lib.nrFlowVolumes; fn.argtypes = [C.c_void_p, C.c_int, C.POINTER(C.c_double)]; fn.restype = C.c_int
    out = (C.c_double * 18)(); fn(state_pointer(s), 0, out); return list(out)

def old_sink(s, surface):
    fn = s._lib.nrFlowSinkVolumes; fn.argtypes = [C.c_void_p, C.c_int, C.POINTER(C.c_double)]; fn.restype = None
    out = (C.c_double * 4)(); fn(state_pointer(s), surface - 1, out); return list(out)

def surface_state(snapshot, sid):
    return struct.unpack_from('<dd', snapshot, SURFACE_SLOT + SURFACE_STRIDE * (sid - 1))

def old_state(s, new):
    """Old values keyed like the SDK state dump, for every quantity it has."""
    import re
    out = {}
    snap = s.snapshot()
    for key in new:
        kind, ident = re.match(r'([a-z]+)(\d+)$', key).groups()
        ident = int(ident)
        if kind == 'surface': out[key] = list(surface_state(snap, ident))
        elif kind == 'body': out[key] = s.float_body(ident)[:11]
        elif kind == 'foam':
            r = {int(r[0]): r for r in s.surface_foam_transport(1)}[ident]; out[key] = r[1:7]
        elif kind == 'water':
            w = s.water_sample(ident); out[key] = [w[1] + w[4], w[2], w[3]]
        elif kind == 'port':
            v = old_flow(s); out[key] = [v[ident], v[9 + ident]]
        elif kind == 'thickness':
            t = s.flow_thickness(ident); out[key] = [t[0], t[1], t[3], t[4]]
            for r in s.surface_triangles(ident): out[f'triangle{int(r[0])}'] = [x.hex() for x in r[1:10]]
        elif kind == 'sink':
            v = old_sink(s, ident); out[key] = [v[0], v[1], v[3]]
        elif kind == 'floor':
            out[key] = [s.info()['floor']['wetness']]
    return out

def new_state(path):
    out = {}
    for line in open(path):
        f = line.split()
        kind, ident, values = f[1], f[2], f[3:]
        if kind == 'triangle': out[f'triangle{ident}'] = [float.fromhex(x).hex() for x in values]
        else: out[f'{kind}{ident}'] = [float(x) for x in values]
    return out

def drift(old, new):
    worst = {}
    extra = [k for k in new if k not in old]
    if extra: worst['sdk_only'] = extra
    for k, a in old.items():
        b = new.get(k)
        if k.startswith('triangle'):
            worst['triangle_mismatches'] = worst.get('triangle_mismatches', 0) + (a != b)
            continue
        kind = k.rstrip('0123456789')
        # The old engine prints the floor's wetness to 6 decimals (info()).
        near = (lambda y: round(y, 6)) if kind == 'floor' else (lambda y: y)
        d = max((abs(x - near(y)) for x, y in zip(a, b)), default=0.0) if b is not None and len(a) == len(b) else float('inf')
        worst[kind] = max(worst.get(kind, 0.0), d)
    return worst

def old_particles(s):
    return [(p[0], p[1], p[2]) + tuple(p[3:9]) + (p[9], p[11]) for p in s.particles()]

def new_particles(path):
    parts, deposits, tiles, floor_tiles = [], [], [], []
    for line in open(path):
        f = line.split()
        if f[0] == 'particle': parts.append(tuple(int(x) for x in f[2:]))
        elif f[0] == 'deposit':
            deposits.append((int(f[2]), int(f[3]), int(f[4])) + tuple(round(float(x), 6) for x in f[5:11]))
        elif f[0] == 'tile':
            if int(f[3]): tiles.append((int(f[3]), int(f[2]), int(f[4]), int(f[5])) + tuple(round(float(x), 6) for x in f[6:15]))
            floor_tiles.append((int(f[1]), int(f[2]), int(f[5])))
    return parts, deposits, tiles, floor_tiles

def old_deposits(s):
    info = s.info()
    deposits = [(d['id'], d['emitterId'], d['surfaceId']) + tuple(round(x, 6) for x in d['position'] + d['normal'])
                for d in info.get('deposits', [])]
    tiles = [(t['surfaceId'], t['emitterId'], t['triangleIndex'], t['count']) +
             tuple(round(x, 6) for x in t['a'] + t['b'] + t['c']) for t in info.get('surfaceTiles', [])]
    every = [(t['tileIndex'], t['emitterId'], t['count']) for t in info.get('aggregateMaterials', [])]
    return deposits, tiles, every

def same_rounded(a, b):
    """Equal ids and counts; positions within the old report's 6 decimals."""
    if len(a) != len(b): return 0
    return sum(x[:4] == y[:4] and all(abs(p - q) <= 1.5e-6 for p, q in zip(x[4:], y[4:])) for x, y in zip(a, b))

# ---- Cells ------------------------------------------------------------------

def frame_cells(s):
    f = s.render(); W = f.width
    cells = {}
    for i, c in enumerate(f.words()):
        g, fg, bg = c[:3]
        if g == 0x2580 and fg == bg: g = 32
        cells[(i % W, i // W)] = compare.visible(g, fg, bg)
    return f, cells

def score(a, b):
    keys = list(a)
    return {'cells': len(keys), 'exact': sum(a[k] == b.get(k) for k in keys),
            'glyph': sum(b.get(k) is not None and a[k][0] == b[k][0] for k in keys)}

def impact_check():
    """One rain droplet of known size and speed onto a flat collector, and
    one lantern mote's heat: the old jumps against nt_surface_response_wet,
    _heat and nt_foam_impact."""
    size, speed, wet_gain, foam_gain = .5, 8, .05, .08
    commands = [{'op': 'floor', 'enabled': False},
                {'op': 'surface', 'id': 1, 'wetnessGain': wet_gain, 'evaporation': 0, 'thermalEvaporation': 0, 'cooling': 0},
                {'op': 'mesh', 'triangles': [{'a': [-20, 0, -20], 'b': [20, 0, -20], 'c': [0, 0, 20], 'surfaceId': 1}]},
                {'op': 'surface-foam', 'surfaceId': 1, 'sourceRate': 0, 'decay': 0, 'impactGain': foam_gain},
                {'op': 'emitter', 'id': 1, 'effect': 'weather/rain-threads', 'count': 1, 'runningTimeMs': 100,
                 'position': [0, 1, 0], 'extent': [0, 0, 0], 'spread': [0, 0, 0], 'velocity': [0, -speed, 0],
                 'gravity': [0, 0, 0], 'wind': [0, 0, 0], 'windVariation': [0, 0, 0], 'drag': 0, 'sizeMin': size,
                 'sizeMax': size, 'collision': True, 'colliders': {'surfaces': [1]}, 'lifetimeMinMs': 5000, 'lifetimeMaxMs': 5000}]
    with NativeScene(2030, library=LIB) as s:
        for c in commands: s.command(c)
        for k in range(1, 120):
            s.advance_to(k * 1000000 // 120)
            if s.info()['surfaces'][0]['impacts']: break
        old = (surface_state(s.snapshot(), 1)[0], s.surface_foam(1)[0][2])
    out = subprocess.run([EXAMPLE, 'probe', str(wet_gain), '0', str(foam_gain), str(size), str(-speed), '0'],
                         check=True, capture_output=True, text=True).stdout.split()
    new = (float(out[0]), float(out[2]))
    heat_gain, life_ms = .3, 5000
    heated = [commands[0], {'op': 'surface', 'id': 1, 'heatGain': heat_gain, 'wetnessGain': 0, 'evaporation': 0,
                            'thermalEvaporation': 0, 'cooling': 0}, commands[2],
              dict(commands[4], effect='weather/lantern-motes', lifetimeMinMs=life_ms, lifetimeMaxMs=life_ms)]
    with NativeScene(2030, library=LIB) as s:
        for c in heated: s.command(c)
        for k in range(1, 120):
            s.advance_to(k * 1000000 // 120)
            if s.info()['surfaces'][0]['impacts']: break
        old_heat = surface_state(s.snapshot(), 1)[1]
    particle_heat = max(0.0, min(1.0, 1 - ((k - 1) / 120) / (life_ms * 120 // 1000 / 120.0)))
    out = subprocess.run([EXAMPLE, 'probe', '0', str(heat_gain), '0', str(size), '0', repr(particle_heat)],
                         check=True, capture_output=True, text=True).stdout.split()
    row = {'old_wetness': old[0], 'sdk_wetness': new[0], 'old_foam': old[1], 'sdk_foam': new[1],
           'old_heat': old_heat, 'sdk_heat': float(out[1]), 'equal': old == new and old_heat == float(out[1])}
    print('impact', json.dumps(row)); return row

def run(name, spec, captures):
    builder, example, size, atlas = spec
    commands, events = builder()
    rows, tiles = [], []
    with NativeScene(2030, library=LIB) as s:
        for c in commands: s.command(c)
        pending = list(events)
        for t in TIMES:
            while pending and pending[0][0] <= t:
                at, c = pending.pop(0); s.advance_to(at); s.command(c)
            s.advance_to(t)
            frame, old = frame_cells(s)
            tsv, st, pt = OUT / f'sim-new-{name}-{t}.tsv', OUT / f'sim-new-{name}-{t}.state', OUT / f'sim-new-{name}-{t}.particles'
            args = [EXAMPLE, example, '--time', str(t), '--dump', tsv, '--state', st, '--particles', pt]
            if size: args += ['--size', size]
            subprocess.run(args, check=True)
            _, _, new = compare.load_new(tsv)
            new = {k: (32, v[2], v[2]) if v[0] == 0x2580 and v[1] == v[2] else v for k, v in new.items()}
            nstate = new_state(st)
            ostate = old_state(s, nstate)
            parts, deposits, tile_list, every = new_particles(pt)
            oparts = old_particles(s)
            odeposits, otiles, oevery = old_deposits(s)
            row = {'timeUs': t, 'cellSha256': hashlib.sha256(frame.bytes).hexdigest(),
                   'particles': {'old': len(oparts), 'sdk': len(parts), 'equal': sum(a == b for a, b in zip(oparts, parts))},
                   'deposits': {'old': len(odeposits), 'sdk': len(deposits), 'equal': same_rounded(odeposits, deposits)},
                   'tiles': {'old': len(otiles), 'sdk': len(tile_list), 'equal': same_rounded(otiles, tile_list)},
                   'all_tiles': {'old': len(oevery), 'sdk': len(every), 'equal': sum(a == b for a, b in zip(oevery, every))},
                   'state_max_abs_difference': drift(ostate, nstate),
                   'state_values_compared': sum(len(v) for v in ostate.values()),
                   'frame': score(old, new)}
            rows.append(row); print(name, json.dumps(row))
            if t in SHEET_TIMES:
                w, h = frame.width, frame.height
                a = compare.draw(old, w, h, f'old engine  /  {name}  /  {t / 1e6:g} s')
                b = compare.draw(new, w, h, f'SDK surface-flow-float  /  {t / 1e6:g} s')
                strip = Image.new('RGB', (a.width * 2 + 12, a.height), '#1b2433')
                strip.paste(a, (0, 0)); strip.paste(b, (a.width + 12, 0))
                tiles.append(strip.resize((strip.width // 2, strip.height // 2), Image.LANCZOS))
    atlas_hash = {}
    for c in captures:
        if atlas and c['component'] == atlas:
            match = next((r for r in rows if r['timeUs'] == c['timeUs']), None)
            atlas_hash[c['state']] = {'timeUs': c['timeUs'], 'atlas': c['cellSha256'],
                                      'old_recipe': match and match['cellSha256'],
                                      'equal': bool(match and match['cellSha256'] == c['cellSha256'])}
    sheet = Image.new('RGB', (tiles[0].width, sum(t.height for t in tiles) + 8 * (len(tiles) - 1)), '#0b0f16')
    y = 0
    for t in tiles:
        sheet.paste(t, (0, y)); y += t.height + 8
    GALLERY.mkdir(parents=True, exist_ok=True)
    sheet.save(GALLERY / f'{name}.png', optimize=True); print(GALLERY / f'{name}.png', sheet.size)
    return {'atlas_hash': atlas_hash, 'times': rows}

def old_frames(commands, events):
    out = []
    with NativeScene(2030, library=LIB) as s:
        for c in commands: s.command(c)
        pending = list(events)
        for t in TIMES:
            while pending and pending[0][0] <= t:
                at, c = pending.pop(0); s.advance_to(at); s.command(c)
            s.advance_to(t)
            out.append(frame_cells(s)[1])
    return out

def ablate():
    """Each study's cells that change in the old engine with its feature removed."""
    rows = {}
    for name, (what, builder) in ABLATIONS.items():
        full = old_frames(*SCENES[name][0]())
        without = old_frames(*builder())
        rows[name] = {'removed': what, 'changed': [sum(a[k] != b.get(k) for k in a) for a, b in zip(full, without)]}
        print(name, json.dumps(rows[name]))
    json.dump(rows, open(OUT / 'sim-ablations.json', 'w'), indent=1)

def main():
    if sys.argv[1:] == ['--ablate']: return ablate()
    selected = sys.argv[1:] or list(SCENES)
    path = OUT / 'sim-parity.json'
    results = json.load(open(path)) if path.exists() and sys.argv[1:] else {}
    results['impact_check'] = impact_check()
    captures = json.load(open(OLD_SDK / 'docs/current/images/CAPTURES.json'))['captures']
    for name, spec in SCENES.items():
        if name in selected: results[name] = run(name, spec, captures)
    json.dump(results, open(path, 'w'), indent=1)

if __name__ == '__main__':
    main()
