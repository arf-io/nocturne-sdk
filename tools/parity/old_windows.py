"""Old-engine renders for the window stream (nocturne-tui-sdk native library).

Transitions use one raw-texture window (`window-texture`) so the texture is
known exactly; examples/window-catalog builds the same texture from the same
formula. Visibility runs over DURATION_US with the old smoothstep, entering
from a hidden window or exiting a shown one.
"""
import json, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
LIB = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))

SCREEN = (80, 30)
TEXTURE = (24, 10)
DURATION_US = 1000000
TIMES_US = [100000, 250000, 400000, 550000, 700000, 850000]

def effects():
    """The 43 window-transition identities in catalogue order."""
    names = []
    for line in open(OLD_SDK / 'docs/current/Catalogue-Windows.md'):
        if line.startswith('### window-transition/'):
            names.append(line[4:].strip())
    return names

def texture_cells():
    """Must match texture() in examples/window-catalog/main.c."""
    W, H = TEXTURE
    corners = {(0, 0): 0x250c, (W - 1, 0): 0x2510, (0, H - 1): 0x2514, (W - 1, H - 1): 0x2518}
    cells = []
    for y in range(H):
        for x in range(W):
            if (x, y) in corners: g = corners[(x, y)]
            elif y in (0, H - 1): g = 0x2500
            elif x in (0, W - 1): g = 0x2502
            elif (x + 2 * y) % 7 == 0: g = 32
            else: g = 65 + (x * 7 + y * 3) % 26
            fg = ((200 + x * 5 % 56) << 16) | ((180 + y * 9 % 76) << 8) | (150 + (x * y) % 100)
            bg = ((32 + x * 4) << 16) | ((48 + y * 6) << 8) | (64 + (x + y) * 3)
            cells.append([g, fg, bg])
    return cells

def frame_words(s):
    f = s.render()
    return f.width, f.height, [tuple(w[:3]) for w in f.words()]

# Scenes for the transitions: on the camera axis; posed in 3D under a
# pitched camera; and posed with a second, static window overlapping it
# from farther away (shared depth, far-to-near order).
SCENES = {
    'axis': {'camera': [0, 0, 40], 'pitch': 0, 'window': [0, 0, 0], 'angles': (0, 0, 0), 'second': None},
    'posed': {'camera': [0, 12, 48], 'pitch': -9, 'window': [6, 2, -4], 'angles': (25, -10, 5), 'second': None},
    'pair': {'camera': [0, 12, 48], 'pitch': -9, 'window': [6, 2, -4], 'angles': (25, -10, 5),
             'second': {'position': [-6, 6, -14], 'angles': (-30, 8, -4)}},
}

def transition(effect, geometry, direction, time_us, scene='axis'):
    W, H = TEXTURE
    sc = SCENES[scene]
    yaw, pitch, roll = sc['angles']
    with NativeScene(library=LIB) as s:
        for c in [{'op': 'resize', 'width': SCREEN[0], 'height': SCREEN[1]},
                  {'op': 'environment', 'presentation': 'canvas', 'style': 'solid', 'background': 0x101319, 'stars': 0},
                  {'op': 'floor', 'enabled': False, 'visible': False},
                  {'op': 'prompt', 'active': False},
                  {'op': 'camera', 'position': sc['camera'], 'yaw': 0, 'pitch': sc['pitch'], 'roll': 0, 'fov': 60,
                   'near': .1, 'far': 1000, 'orthographic': False},
                  {'op': 'window', 'id': 1, 'title': '', 'text': '', 'position': sc['window'], 'width': 30,
                   'height': 14, 'durationMs': 0, 'seed': 2030, 'sourceGeometry': geometry == 'source',
                   'yaw': yaw, 'pitch': pitch, 'roll': roll},
                  {'op': 'window-texture', 'id': 1, 'width': W, 'height': H, 'cells': texture_cells()}]:
            s.command(c)
        if sc['second']:
            y2, p2, r2 = sc['second']['angles']
            s.command({'op': 'window', 'id': 2, 'title': '', 'text': '', 'position': sc['second']['position'],
                       'width': 30, 'height': 14, 'durationMs': 0, 'seed': 2030,
                       'sourceGeometry': geometry == 'source', 'yaw': y2, 'pitch': p2, 'roll': r2})
            s.command({'op': 'window-texture', 'id': 2, 'width': W, 'height': H, 'cells': texture_cells()})
        if direction == 'enter':
            s.command({'op': 'window-action', 'id': 1, 'action': 'minimize', 'durationMs': 0})
            s.command({'op': 'window-action', 'id': 1, 'action': 'restore', 'effect': effect,
                       'durationMs': DURATION_US // 1000})
        else:
            s.command({'op': 'window-action', 'id': 1, 'action': 'minimize', 'effect': effect,
                       'durationMs': DURATION_US // 1000})
        s.advance_to(time_us)
        return frame_words(s)

if __name__ == '__main__':
    w, h, cells = transition(sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]))
    json.dump({'width': w, 'height': h, 'cells': [list(c) for c in cells]}, sys.stdout)

BACKGROUND_SCREEN = (100, 40)
BACKGROUND_STYLES = ['linear', 'double-axis', 'wave', 'plasma', 'caustics', 'vortex', 'contours', 'aurora',
                     'woven', 'moire', 'tunnel', 'diamond', 'bilinear', 'checker', 'warp']
BACKGROUND_TIMES_US = [0, 400000, 1200000, 2500000, 5000000, 9000000]

def background(style, time_us, sampling='half', presentation=None):
    """The Window Theatre backdrop: window-application with one hidden palette window."""
    W, H = BACKGROUND_SCREEN
    with NativeScene(library=LIB) as s:
        for c in [{'op': 'resize', 'width': W, 'height': H},
                  {'op': 'environment', 'presentation': 'canvas', 'style': 'solid', 'background': 0x101319, 'stars': 0},
                  {'op': 'floor', 'enabled': False, 'visible': False},
                  {'op': 'prompt', 'active': False},
                  {'op': 'window', 'id': 1, 'title': 'PEARL / signal', 'text': 'hidden', 'position': [0, 0, 0],
                   'width': 30, 'height': 14, 'durationMs': 0},
                  {'op': 'window-action', 'id': 1, 'action': 'minimize', 'durationMs': 0},
                  *([{'op': 'window', 'id': 1, 'sourcePresentation': True, **presentation}] if presentation else []),
                  {'op': 'window-content', 'id': 1, 'label': 'pearl'},
                  {'op': 'window-application', 'paletteWindowId': 1, 'scene': 'windows',
                   'backgroundStyle': style, 'sampling': sampling}]:
            s.command(c)
        s.advance_to(time_us)
        return frame_words(s)

def modal_case(case_id='source-modal-center'):
    sys.path.insert(0, str(OLD_SDK / 'native/examples'))
    from source_modal_studies import build_source_modal_studies
    return next(c for c in build_source_modal_studies() if c['id'] == case_id)

def modal(time_us, case_id='source-modal-center'):
    """The atlas modal entry: replay the gallery recipe with its actions."""
    case = modal_case(case_id)
    with NativeScene(library=LIB) as s:
        for c in case['commands']:
            s.command(c)
        for a in case.get('actions', []):
            if a['timeUs'] <= time_us:
                s.advance_to(a['timeUs']); s.command(a['command'])
        s.advance_to(time_us)
        f = s.render()
        import hashlib
        return f.width, f.height, [tuple(w[:3]) for w in f.words()], hashlib.sha256(f.bytes).hexdigest()

CHROME_STATES = [
    {'chrome': 'mac'}, {'chrome': 'windows'}, {'chrome': 'gnome'}, {'chrome': 'custom'},
    {'chrome': 'custom', 'customSide': 'left', 'customOrder': 'close,background,maximize,minimize',
     'customGlyphs': '\u2715,\u25c6,\u2191,\u2193'},
    {'chrome': 'mac', 'controlWidth': 15, 'controlHeight': 6},
    {'chrome': 'windows', 'controlWidth': 12, 'controlHeight': 4},
    {'chrome': 'gnome', 'controlWidth': 5, 'controlHeight': 3},
]

def chrome(state):
    """The Window Theatre toolbar for the selected window's source presentation."""
    return background('double-axis', 0, 'half', state)

def atlas_windows(time_us):
    """The atlas `window` entry: the gallery recipe `windows` replayed as captured."""
    import hashlib
    recipe = next(r for r in json.load(open(OLD_SDK / 'native/recipes.json')) if r['id'] == 'windows')
    with NativeScene(library=LIB) as s:
        s.command({'op': 'resize', 'width': 160, 'height': 52})
        for c in recipe['commands']:
            s.command(c)
        if time_us:
            s.command({'op': 'pause', 'paused': False})
        s.advance_to(time_us)
        f = s.render()
        return f.width, f.height, [tuple(w[:3]) for w in f.words()], hashlib.sha256(f.bytes).hexdigest()

CONTENT_SCREEN = (120, 40)
CONTENT_TITLE = 'PEARL / signal laboratory'
CONTENT_TEXT = 'SIGNAL IS A MATERIAL\n\n128 samples / live source\nLayers retain their data\nwhile their surfaces move.'
# Scripts of window actions after the window is shown: (time_us, action).
CONTENT_SCRIPTS = {
    'minimize-restore': [(1000000, 'minimize'), (3000000, 'restore')],
    'maximize': [(1000000, 'maximize'), (3000000, 'maximize')],
    'roll': [(1000000, 'roll-up'), (3000000, 'roll-down')],
    'read': [(1000000, 'read')],
}
CONTENT_TIMES_US = {
    'minimize-restore': [1000000, 1150000, 1300000, 1450000, 1600000, 1750000, 3150000, 3300000, 3450000, 3600000, 3750000, 3900000],
    'maximize': [1150000, 1300000, 1450000, 1600000, 1750000, 2000000, 3150000, 3300000, 3450000, 3600000, 3750000, 4000000],
    'roll': [1100000, 1250000, 1400000, 1550000, 1700000, 2000000, 3100000, 3250000, 3400000, 3550000, 3700000, 4000000],
    'read': [900000, 1000000, 1200000, 1500000, 2000000, 3000000],
}

def content_waveform(name):
    """Scope data: 'flat' is the default zeros; 'sine' sweeps the scope."""
    import math
    return [0.0] * 128 if name == 'flat' else [math.sin(i * 0.2) * 0.9 for i in range(128)]

def content(effect, script, time_us, shape='rectangle', waveform='flat'):
    """One window with generated content (`window-content`), source geometry,
    entering under the RC2 camera, then driven by a script of actions."""
    W, H = CONTENT_SCREEN
    with NativeScene(library=LIB) as s:
        for c in [{'op': 'resize', 'width': W, 'height': H},
                  {'op': 'environment', 'presentation': 'canvas', 'style': 'solid', 'background': 0x101319, 'stars': 0},
                  {'op': 'floor', 'enabled': False, 'visible': False},
                  {'op': 'prompt', 'active': False},
                  {'op': 'camera', 'position': [0, 0, 62], 'yaw': 0, 'pitch': 0, 'roll': 0, 'near': .1, 'far': 100000,
                   'fov': 67, 'orthographic': False},
                  {'op': 'window', 'id': 1, 'title': CONTENT_TITLE, 'text': CONTENT_TEXT, 'shape': shape,
                   'position': [-4, 0, 0], 'width': 34, 'height': 18, 'durationMs': 0, 'sourceGeometry': True, 'seed': 2030},
                  {'op': 'window-content', 'id': 1, 'label': 'pearl', 'waveform': content_waveform(waveform)},
                  {'op': 'window', 'id': 1, 'effect': effect, 'durationMs': 850}]:
            s.command(c)
        for at, action in CONTENT_SCRIPTS[script]:
            if at <= time_us:
                s.advance_to(at)
                s.command({'op': 'window-action', 'id': 1, 'action': action})
        s.advance_to(time_us)
        return frame_words(s)

ATELIER_SCRIPTS = {
    'minimize-restore': [(1000000, 'minimize'), (3000000, 'restore')],
    'maximize': [(1000000, 'maximize'), (3000000, 'maximize')],
    'roll': [(1000000, 'roll-up'), (3000000, 'roll-down')],
    'fade': [(1000000, 'fade'), (3000000, 'fade')],
    'close-restore': [(1000000, 'close'), (3000000, 'restore')],
}
ATELIER_POLYGON = [[.05, .2], [.35, 0], [.9, .12], [1, .8], [.65, 1], [0, .85]]
ATELIER_TIMES_US = [1150000, 1300000, 1450000, 1600000, 1750000, 2000000, 3150000, 3300000, 3450000, 3600000, 3750000, 4000000]

def atelier(effect, script, time_us, chrome='mac', shape='rectangle', custom=None):
    """Two windows with the Atelier profile of generated content, side by
    side under the RC2 camera; window 1 is driven by a script of actions."""
    W, H = CONTENT_SCREEN
    with NativeScene(library=LIB) as s:
        for c in [{'op': 'resize', 'width': W, 'height': H},
                  {'op': 'environment', 'presentation': 'canvas', 'style': 'solid', 'background': 0x101319, 'stars': 0},
                  {'op': 'floor', 'enabled': False, 'visible': False},
                  {'op': 'prompt', 'active': False},
                  {'op': 'camera', 'position': [0, 0, 62], 'yaw': 0, 'pitch': 0, 'roll': 0, 'near': .1, 'far': 100000,
                   'fov': 67, 'orthographic': False}]:
            s.command(c)
        for wid, pos, yaw, title in [(1, [-22, 4, 0], 12, 'PEARL / signal'), (2, [24, -6, -10], -15, 'ATLAS / flight')]:
            s.command({'op': 'window', 'id': wid, 'title': title, 'text': 'Atelier', 'shape': shape, 'position': pos,
                       'yaw': yaw, 'width': 44, 'height': 22, 'durationMs': 0, 'seed': 2030,
                       **({'polygon': ATELIER_POLYGON} if shape == 'polygon' else {})})
            s.command({'op': 'window-content', 'id': wid, 'label': title.split()[0].lower(), 'sourceIndex': wid - 1,
                       'profile': 'atelier', 'chrome': chrome, **(custom or {})})
            s.command({'op': 'window', 'id': wid, 'effect': effect, 'durationMs': 850})
        for at, action in ATELIER_SCRIPTS[script]:
            if at <= time_us:
                s.advance_to(at)
                s.command({'op': 'window-action', 'id': 1, 'action': action})
        s.advance_to(time_us)
        return frame_words(s)
