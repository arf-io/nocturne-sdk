"""Replay an original-landscape atlas state from nocturne-tui-sdk's Gallery
recipe (native/examples/original_scenic_routes.py) with the native library,
check its cell hash against docs/current/images/CAPTURES.json, and write the
cells plus the effective world/detail configuration the art sampler drew.

usage: old_atlas_scene.py <scene> <default|advanced> <out.json>
"""
import hashlib, json, math, runpy, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
scene, state, out = sys.argv[1:4]
lib = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
routes = runpy.run_path(str(OLD_SDK / 'native/examples/original_scenic_routes.py'))['build_original_scenic_routes']()
recipe = next(r for r in routes if r['id'] == 'original-' + scene)
atlas = json.load(open(OLD_SDK / 'docs/current/images/CAPTURES.json'))
capture = next(c for c in atlas['captures'] if c['component'] == scene and c['state'] == state)
time_us = capture['timeUs']

def q8(v): return math.floor(v * 256 + .5)
with NativeScene(seed=2030, library=lib) as s:
    for command in recipe['commands']:
        s.command(command)
    if time_us:
        s.command({'op': 'pause', 'paused': False})   # as the atlas capture does
    for action in (recipe.get('actions', []) if '--actions' in sys.argv else []):
        if action['timeUs'] <= time_us:
            s.advance_to(action['timeUs']); s.command(action['command'])
    s.advance_to(time_us)
    if '--continuous' in sys.argv and time_us:
        # The Gallery plays these recipes continuously: the art clock follows the
        # scene clock and travel follows the route's speed (100 mph in m/s).
        s.command({'op': 'scene-art', 'timeMs': time_us // 1000,
                   'controls': {'travel': time_us / 1e6 * 100 * .44704}})
    frame = s.render()
    info = s.info()
    art, cam = info['sceneArt'], info['camera']
    world = list(art['worldQ'])
    world[0], world[1] = frame.width, frame.height
    world[3:9] = [q8(cam['position'][0]), q8(cam['position'][1]), q8(-cam['position'][2]),
                  q8(cam['yaw']), q8(cam['pitch']), q8(cam['roll'])]
    world[9] = q8(cam['fov']); world[11] = q8(cam['span']); world[10] = 1 if cam['orthographic'] else 0
    digest = hashlib.sha256(frame.bytes).hexdigest()
    json.dump({'width': frame.width, 'height': frame.height, 'cells': [list(c) for c in frame.words()],
               'world': world, 'detail': art['detailQ'], 'timeMs': art['timeMs'],
               'atlasCellSha256': capture['cellSha256'], 'cellSha256': digest}, open(out, 'w'))
    print(json.dumps({'scene': scene, 'state': state, 'atlas_hash_match': digest == capture['cellSha256'],
                      'timeMs': art['timeMs'], 'world': world, 'detail': art['detailQ']}))
