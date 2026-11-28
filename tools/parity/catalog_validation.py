"""Differential validation of the catalog vocabulary: each case (setup
commands, then one command) runs on a fresh old scene and a fresh catalog
scene (catalog_run --probe); accept or reject of the last command must agree.

A rejection the vocabulary gives because it does not draw the case yet
("not supported by the catalog vocabulary", "not drawn by the catalog
vocabulary") is counted apart as unsupported, not as agreement.

usage: catalog_validation.py [--only SUBSTRING]
Writes build-parity/catalog-validation.json.
"""
import json, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK, OUT, REPO
RUNNER = Path(os.environ.get('CATALOG_RUN', REPO / 'build-catalog' / 'catalog_run'))

R = {'op': 'resize', 'width': 80, 'height': 24}

def floor_cases():
    f = lambda **k: {'op': 'floor', **k}
    ok = [f(), f(visible=True), f(enabled=False, visible=False), f(height=-1000), f(height=1000), f(alpha=0), f(alpha=1),
          f(sampling='cell'), f(sampling='braille'), f(sampling='hybrid'), f(maxIndividual=512), f(maxTiles=256),
          f(overflow='reject-new', maxTiles=0), f(retentionMs=1000, fadeMs=1000), f(retentionMs=0, fadeMs=60000),
          f(retentionMs=0.001), f(cellSize=.1), f(cellSize=100), f(evaporation=10), f(settleSpeed=30),
          f(reentrainWindSpeed=256), f(restitution=1, friction=0)]
    bad = [f(height=1000.5), f(alpha=1.01), f(alpha=-0.1), f(sampling='quarter'), f(visible=1), f(enabled='yes'),
           f(maxIndividual=513), f(maxIndividual=1.5), f(maxTiles=257), f(maxTiles=0), f(overflow='drop'),
           f(retentionMs=0.0005), f(retentionMs=-1), f(fadeMs=60001), f(retentionMs=10, fadeMs=20), f(cellSize=.05),
           f(evaporation=11), f(settleSpeed=31), f(reentrainWindSpeed=257), f(restitution=1.5), f(friction=-1), f(colour=1)]
    cases = [('floor', [R], c) for c in ok + bad]
    # Merged rules: the old defaults and the earlier command's values count.
    cases += [('floor merged', [R, f(retentionMs=500)], f(fadeMs=600)),
              ('floor merged', [R, f(retentionMs=500)], f(fadeMs=400)),
              ('floor merged', [R, f(overflow='reject-new', maxTiles=0)], f(overflow='merge-to-field')),
              ('floor merged', [R, f(overflow='reject-new', maxTiles=0)], f(visible=True))]
    return cases

def arc_cases():
    pts = lambda *p: [{'position': list(q[:3]), 'parent': q[3]} for q in p]
    tree = pts((0, 14, 0, -1), (-5, 8, 2, 0), (5, 9, -1, 0), (-9, 3, 0, 1), (2, 2, 4, 1))
    a = lambda **k: {'op': 'electrical-arc', 'id': 1, 'points': tree, **k}
    ok = [a(), a(seed=0), a(seed=4294967295), a(material=2), a(speed=.001), a(speed=10000), a(jitter=16), a(alpha=0), a(flicker=1),
          a(delayMs=86400000 - 2000), a(holdMs=0, fadeMs=0), a(repeatMs=1300, speed=25, holdMs=200, fadeMs=300), a(delayMs=.001),
          a(points=pts((0, 0, 0, -1), (0, 1, 0, 0))), a(points=pts((16000, 0, 0, -1), (-16000, 0, 0, 0)))]
    bad = [a(id=0), a(id=65536), a(id=1.5), {'op': 'electrical-arc', 'points': tree}, a(seed=-1), a(seed=1.5), a(material=16),
           a(material=4), a(speed=0), a(jitter=17), a(alpha=2), a(flicker=-1), a(delayMs=.0001), a(holdMs=-1),
           a(repeatMs=900, speed=25, holdMs=200, fadeMs=300), a(points=pts((0, 0, 0, -1))), a(points=[]), a(points=5),
           a(points=pts((0, 0, 0, 0), (1, 0, 0, 0))), a(points=pts((0, 0, 0, -1), (0, 0, 0, 0))), a(points=pts((0, 0, 0, -1), (1, 0, 0, 1))),
           a(points=pts((0, 0, 0, -1), (16001, 0, 0, 0))), a(points=[{'position': [0, 0, 0], 'parent': -1}, {'position': [1, 0], 'parent': 0}]),
           a(points=[{'position': [0, 0, 0], 'parent': -1}, {'position': [1, 0, 0]}]),
           a(points=[{'position': [0, 0, 0], 'parent': -1}, {'position': [1, 0, 0], 'parent': 0, 'width': 2}]),
           a(points=[{'position': [0, 0, 0], 'parent': -1}, {'position': [1, 0, 0], 'parent': .5}]), a(colour=1)]
    cases = [('electrical-arc', [R], c) for c in ok + bad]
    cases += [('electrical-arc again', [R, a()], a()), ('electrical-arc again', [R, a(), {'op': 'remove-electrical-arc', 'id': 1}], a()),
              ('electrical-arc remove', [R], {'op': 'remove-electrical-arc', 'id': 3}),
              ('electrical-arc remove', [R], {'op': 'remove-electrical-arc', 'id': 0}),
              ('electrical-arc remove', [R], {'op': 'remove-electrical-arc', 'id': 1, 'speed': 2}),
              ('electrical-arc capacity', [R] + [a(id=i) for i in range(1, 17)], a(id=17)),
              ('electrical-arc capacity', [R] + [a(id=i) for i in range(1, 17)] + [{'op': 'remove-electrical-arc', 'id': 4}], a(id=17))]
    return cases

def camera_cases():
    c = lambda **k: {'op': 'camera', **k}
    ok = [c(), c(span=.1), c(span=2000), c(orthographic=True), c(orthographic=False), c(near=.001, far=.01), c(fov=10), c(fov=150),
          c(pitch=89.9), c(yaw=-36000, roll=36000), c(position=[16000, -16000, 0])]
    bad = [c(span=.05), c(span=2001), c(orthographic=1), c(near=5, far=5), c(near=0), c(far=1000001), c(fov=9), c(pitch=90),
           c(position=[0, 0]), c(position=[16001, 0, 0]), c(lens=2)]
    cases = [('camera', [R], x) for x in ok + bad]
    cases += [('camera merged', [R, c(far=10)], c(near=20)), ('camera merged', [R, c(far=10)], c(near=5)),
              ('camera merged', [R, c(near=50)], c(span=3))]
    return cases

def window_cases():
    w = lambda **k: {'op': 'window', 'id': 1, **k}
    wc = lambda **k: {'op': 'window-content', 'id': 1, **k}
    act = lambda **k: {'op': 'window-action', 'id': 1, **k}
    ok = [w(), w(title='T', text='a\nb'), w(effect='window-transition/lamp-genie'), w(shape='wave'), w(position=[16000, -16000, 0]),
          w(yaw=36000, pitch=-36000, roll=1), w(width=1, height=1), w(alpha=0), w(alpha=1), w(durationMs=0), w(durationMs=60000),
          w(durationMs=.001), w(anchorX=-2, anchorY=3), w(overshoot=1, scatter=100, bend=-40), w(folds=32), w(seed=4294967295),
          w(sourceGeometry=True), w(sourcePresentation=True), w(sourcePresentation=False), w(depthFade=.08), w(chrome='custom'),
          w(controlWidth=5, controlHeight=6), w(customSide='left'), w(customOrder='close,minimize,maximize,background'),
          w(customGlyphs='a,b,c,d'), w(alpha=.5, sourcePresentation=True)]
    bad = [{'op': 'window'}, w(id=0), w(id=65536), w(id=1.5), w(effect='window-transition/nope'), w(effect='text-transition/typewriter'),
           w(shape='square'), w(position=[0, 0]), w(position=[16001, 0, 0]), w(yaw=36001), w(width=0), w(alpha=1.5),
           w(durationMs=60001), w(durationMs=.0001), w(durationMs=-1), w(anchorX=3.5), w(overshoot=1.1), w(scatter=101), w(bend=41),
           w(folds=0), w(folds=1.5), w(seed=-1), w(sourceGeometry=1), w(depthFade=.09), w(chrome='beos'), w(controlWidth=4),
           w(controlHeight=7), w(controlWidth=5.5), w(customSide='up'), w(customOrder='close,close,maximize,background'),
           w(customOrder='close,minimize,maximize'), w(customGlyphs='ab,b,c,d'), w(customGlyphs='a,b,c'),
           w(sourcePresentation=False, chrome='mac'), w(title='x' * 161), w(text='a\u0001b'), w(colour=1)]
    cases = [('window', [R], c) for c in ok + bad]
    made = [R, w(title='T', text='Doc')]
    cok = [wc(), wc(label='a-b_c.9'), wc(sourceIndex=31), wc(text='x'), wc(colors=[0, 0xffffff]), wc(colors=[1] * 32),
           wc(stopWidths=[]), wc(stopWidths=[.05, 16]), wc(background=0xffffff, ink=0), wc(lightness=.05, chroma=.4, brightness=1),
           wc(hueOffset=-360, feather=0, textLightness=.95, textChroma=.3), wc(lockLightness=False), wc(waveform=[0.5] * 128)]
    cbad = [wc(id=2), {'op': 'window-content'}, wc(label=''), wc(label='a b'), wc(label='x' * 65), wc(sourceIndex=32),
            wc(colors=[]), wc(colors=[1] * 33), wc(colors=[0x1000000]), wc(colors=[1.5]), wc(stopWidths=[.04]), wc(stopWidths=[1] * 33),
            wc(background=-1), wc(ink=0x1000000), wc(lightness=.04), wc(chroma=.41), wc(brightness=1.1), wc(hueOffset=361),
            wc(feather=2), wc(textLightness=.3), wc(textChroma=.31), wc(lockLightness=1), wc(waveform=[0] * 127), wc(colour=1)]
    cases += [('window-content', made, c) for c in cok + cbad]
    cases += [('window-content order', [R], wc()), ('window-content shape', [R, w(shape='cloud')], wc()),
              ('window shape after content', made + [wc()], w(shape='cloud')),
              ('window shape after content', made + [wc()], w(shape='polygon'))]
    aok = [act(), act(action='minimize'), act(action='close', durationMs=100), act(action='maximize'), act(action='roll-up'),
           act(action='roll-down'), act(action='rotate', yaw=3600, pitch=-3600, roll=1), act(action='restore', effect='window-transition/venetian')]
    abad = [act(id=2), act(action='spin'), act(durationMs=60001), act(effect='window-transition/nope'), act(action='rotate', yaw=3601),
            act(colour=1)]
    cases += [('window-action', made, c) for c in aok + abad]
    cases += [('window-action selected', made, {'op': 'window-action', 'action': 'minimize'}),
              ('window-action selected', [R], {'op': 'window-action', 'action': 'minimize'}),
              ('window-action content', made + [wc()], act(action='maximize')),
              ('window-action content', made + [wc()], act(action='roll-up'))]
    # Polygons, the Atelier profile and its actions, removals and the application.
    poly = [[.05, .2], [.35, 0], [.9, .12], [1, .8], [.65, 1], [0, .85]]
    cases += [('window polygon', [R], w(polygon=poly)), ('window polygon', [R], w(shape='polygon', polygon=poly)),
              ('window polygon', [R], w(polygon=poly[:2])), ('window polygon', [R], w(polygon=[[0, 0], [1, 1], [.5, .5]])),
              ('window polygon', [R], w(polygon=[[0, 0], [1.5, 0], [0, 1]])), ('window polygon', [R], w(polygon=[[0, 0], [1, 0]] + [[0, 1]] * 31))]
    at = lambda **k: wc(profile='atelier', **k)
    atok = [at(), at(chrome='custom', customSide='left'), at(toolWidth=5, toolHeight=4), at(toolWidth=10, toolHeight=2), at(fadeFloor=0),
            at(customGlyphs=['a', '\u2500', '+', '-']), at(customOrder=['close', 'fade', 'maximize', 'minimize']),
            at(toolColors={'close': 0, 'fade': 0xffffff}), wc(chrome='custom'), wc(toolWidth=99)]
    atbad = [wc(profile='source'), at(chrome='beos'), at(customSide='up'), at(toolWidth=4), at(toolWidth=11), at(toolHeight=5),
             at(fadeFloor=1.5), at(customGlyphs=['a', 'b', 'c']), at(customGlyphs=['ab', 'b', 'c', 'd']), at(customGlyphs=['\u4e00', 'b', 'c', 'd']),
             at(customOrder=['close', 'close', 'maximize', 'minimize']), at(customOrder=['close', 'fade', 'maximize']),
             at(toolColors={'shut': 1}), at(toolColors={'close': -1}), at(toolColors={'close': 1.5})]
    wide = [R, w(title='T', text='Doc', width=44, height=22)]
    cases += [('window-content atelier', wide, c) for c in atok + atbad]
    cases += [('window-content atelier size', made, at()), ('window-content atelier size', [R, w(width=121, height=22)], at()),
              ('window-content atelier size', [R, w(width=44, height=15)], at()), ('window atelier size', wide + [at()], w(width=29)),
              ('window atelier size', wide + [at()], w(height=120))]
    cloud = [R, w(title='T', shape='cloud', width=44, height=22)]
    cases += [('window-content atelier shape', cloud, at()), ('window-content atelier shape', cloud, wc()),
              ('window-action atelier', wide + [at()], act(action='fade')), ('window-action atelier', made + [wc()], act(action='fade')),
              ('window-action atelier', wide + [at()], act(action='maximize')), ('window-action atelier', wide + [at()], act(action='roll-up')),
              ('remove-window-content', made + [wc()], {'op': 'remove-window-content', 'id': 1}),
              ('remove-window-content', made, {'op': 'remove-window-content', 'id': 2}),
              ('remove-window-content', made + [wc()], {'op': 'remove-window-content', 'id': 1, 'label': 'x'}),
              ('remove-window-content', made + [wc(), {'op': 'remove-window-content', 'id': 1}], wc(label='again'))]
    app = lambda **k: {'op': 'window-application', 'paletteWindowId': 1, 'scene': 'atelier-windows', 'novaRegularity': 0, **k}
    withc = made + [wc()]
    apok = [app(), app(backgroundStyle='warp'), app(sampling='braille'), app(fps=1), app(fps=120), app(starDensity=.3),
            app(gradientScreens=.05, gradientAngle=-360, gradientSpeed=2, gradientPhase=-8, pivotX=4, pivotY=-3, axisPitch=180,
                rotationSpeed=-90, secondAxisSpeed=90), app(starGlyphs='.*'), app(novaRegularity=60)]
    apbad = [app(backgroundStyle='fog'), app(sampling='quad'), app(fps=0), app(fps=121), app(starDensity=.31), app(gradientScreens=.04),
             app(pivotX=4.5), app(novaRegularity=61), app(paletteWindowId=0), app(paletteWindowId=2), app(starGlyphs=''), app(colour=1)]
    cases += [('window-application', withc, c) for c in apok + apbad]
    cases += [('window-application', made, app()), ('window-application', [R], app()),
              ('window-application', withc + [app()], {'op': 'remove-window-application'}),
              ('window-application', withc + [app()], {'op': 'remove-window-application', 'scene': 'windows'})]
    return cases

def field_cases():
    f = lambda effect='silk-tide', **k: {'op': 'field', 'effect': 'surface-field/' + effect, **k}
    ok = [f(), f('satin-rings'), {'op': 'field'}, f(x=-5, y=1e6), f(lifeMs=60000), f(lifeMs=0), f(speed=100), f(width=.05),
          f(strength=1), f(seed=4294967295), f(rings=16), f(optics='source', rings=3), f(optics='legacy', rings=2),
          f(continuous=True, falloff=8, frequency=1000, phase=-3600, interference=1), f(velocity=[-100, 100]),
          f(surface={'x': 1, 'y': 2, 'width': .05, 'height': 3}), f(paint='source'), f(paint='source', optics='source'),
          f(paint='field', optics='source'), f('satin-rings', paint='source', speed=30), f('opal-fronts', paint='source', speed=70, lifeMs=12000),
          f('interference-tide', paint='source', lifeMs=200), f(paint='source', width=32, rings=6), f(paint='source', lifeMs=100)]
    bad = [f('rain'), {'op': 'field', 'effect': 'weather/pinfire'}, f(x='a'), f(lifeMs=60001), f(lifeMs=.0001), f(speed=101), f(width=.04),
           f(strength=1.1), f(seed=-1), f(seed=.5), f(material=16), f(rings=0), f(rings=17), f('satin-rings', optics='source', rings=2),
           f(falloff=9), f(falloff=0), f(frequency=1001), f(phase=3601), f(interference=2), f(velocity=[1]), f(velocity=[101, 0]),
           f(surface={'x': 1, 'y': 2, 'width': 3}), f(surface={'x': 1, 'y': 2, 'width': 3, 'height': .01}),
           f(surface={'x': 1, 'y': 2, 'width': 3, 'height': 4, 'depth': 1}), f(continuous=1), f(paint='source', optics='legacy'),
           f(paint='source', continuous=True), f(paint='source', frequency=90), f(paint='source', phase=5), f(paint='source', interference=.2),
           f(paint='source', falloff=3), f(paint='source', rings=7), f(paint='source', lifeMs=50), f('satin-rings', paint='source', width=2),
           f('opal-fronts', paint='source', speed=71), f('opal-fronts', paint='source', width=.3), f('interference-tide', paint='source', lifeMs=11000),
           f(paint='glow'), f(optics='laser'), f(colour=1)]
    cases = [('field', [R], c) for c in ok + bad]
    cases += [('field remove', [R, f()], {'op': 'remove-field', 'id': 1}), ('field remove', [R, f()], {'op': 'remove-field', 'id': 2}),
              ('field remove', [R, f(), f()], {'op': 'remove-field', 'id': 2}), ('field remove', [R], {'op': 'remove-field', 'id': 0}),
              ('field remove', [R, f(), {'op': 'remove-field', 'id': 1}], {'op': 'remove-field', 'id': 1}),
              ('field remove', [R, f()], {'op': 'remove-field', 'id': 1, 'x': 2})]
    return cases

def flight_cases():
    o = lambda **k: {'op': 'camera', 'profile': 'original', **k}
    fl = lambda **k: {'op': 'flight', 'profile': 'original', **k}
    step = lambda **k: {'kind': 'turn', 'durationMs': 1000, **k}
    cam = [o(), o(profile='default'), o(navigation='fly', target=[1, 2, 3], moveSpeed=1000, turnSpeed=1, sensitivity=.01),
           o(position=[100000, 0, 0]), o(pitch=89), o(fov=15), o(fov=130), o(far=1, near=.5),
           o(pitch=89.5), o(fov=14), o(fov=131), o(far=.5), o(position=[100001, 0, 0]), o(navigation='walk'), o(target=[0, 0]),
           o(moveSpeed=.05), o(turnSpeed=400), o(sensitivity=6), o(profile='cinema'), {'op': 'camera', 'navigation': 'fly'}]
    cases = [('camera original', [R], x) for x in cam]
    cases += [('camera original', [R, o()], {'op': 'camera', 'fov': 140}), ('camera original', [R, o()], {'op': 'camera', 'navigation': 'pan'})]
    fls = [fl(cruise={'speed': 14}), fl(cruise={'speed': 14, 'heading': {'yaw': 28, 'pitch': 12}}), fl(steps=[step()]),
           fl(steps=[step(kind='climb', pitch=40), step(kind='climb', pitch=40)]), fl(steps=[step(kind='climb', pitch=40), step(kind='climb', pitch=60)]),
           fl(steps=[step(durationMs=600000)] * 6), fl(steps=[step(durationMs=600000)] * 7), fl(steps=[step(durationMs=5)]), fl(steps=[]),
           fl(steps=[step(kind='spin')]), fl(steps=[step(bank=71)]), fl(steps=[step(yaw=721)]), fl(steps=[step(extra=1)]), fl(steps=[{'durationMs': 100}]),
           fl(orbit={'mode': 'escape', 'target': [2, 1, -3], 'periodSeconds': 12, 'radialRate': 2.5, 'bank': -20}), fl(orbit={}),
           fl(orbit={'periodSeconds': 1}), fl(orbit={'mode': 'spiral'}), fl(orbit={'target': [0, 10, 48]}), fl(orbit={'bank': 71}),
           fl(cruise={'speed': 101}), fl(cruise={'speed': 1, 'heading': {'yaw': 1}}), fl(cruise={'speed': 1, 'heading': {'yaw': 1, 'pitch': 90}}),
           fl(cruise={'speed': 1, 'lift': 2}), fl(), fl(cruise={'speed': 1}, orbit={}), {'op': 'flight', 'profile': 'warp', 'cruise': {'speed': 1}}]
    cases += [('flight', [R, o()], x) for x in fls]
    e = lambda **k: {'op': 'environment', **k}
    sky = [e(starProfile='source'), e(starProfile='source', worldSeed=4294967295, skyDensity=18, skyRadius=80, skyExposure=30000, trailMs=250,
           textLightness=.95, textChroma=.3), e(skyDensity=1), e(starProfile='default'), e(starProfile='default', trailMs=4), e(skyDensity=19),
           e(skyDensity=1.5), e(skyRadius=79), e(skyExposure=99), e(trailMs=251), e(textLightness=.3), e(textChroma=.31), e(worldSeed=-1),
           e(starProfile='galaxy')]
    cases += [('environment sky', [R], x) for x in sky]
    return cases

# ---- simulation ops (catalog/vocabulary/glue/simulation.c) ----

def simulation_cases():
    S = [R, {'op': 'environment', 'stars': 0}]
    srf = lambda **k: {'op': 'surface', 'id': 1, **k}
    tri = lambda **k: {'a': [-4, 0, -4], 'b': [4, 0, -4], 'c': [0, 0, 4], **k}
    mesh = lambda *t, **k: {'op': 'mesh', 'triangles': list(t) or [tri(surfaceId=1)], **k}
    flow = lambda **k: {'op': 'flow', 'id': 1, 'flux': 1, 'stages': [{'name': 'a', 'delayUs': 100000, 'tailUs': 200000}, {'name': 'b'}], **k}
    rib = lambda **k: {'op': 'ribbon', 'points': [[-4, 1, 0], [0, 1, -2], [4, 1, 0]], 'width': 2, **k}
    model = lambda **k: {'op': 'model-import', 'schema': 'nocturne.model/v1', 'units': 'meters', 'coordinates': 'right-handed-y-up',
                         'vertices': [[0, 0, 0], [1, 0, 0], [0, 1, 0]], 'materials': [{'color': 0x808080}],
                         'triangles': [{'indices': [0, 1, 2], 'material': 0}], **k}
    em = lambda **k: {'op': 'emitter', 'id': 1, 'effect': 'weather/rain-threads', 'count': 0, 'velocity': [0, -4, 0], **k}
    lab = S + [srf()]
    cases = []
    add = lambda family, setup, commands: cases.extend((family, setup, c) for c in commands)
    add('surface', S, [srf(), srf(id=16), srf(id=17), srf(id=0), {'op': 'surface'}, srf(restitution=1.1), srf(friction=-.1), srf(settleSpeed=31),
                       srf(reentrainWindSpeed=257), srf(maxIndividual=513), srf(maxTiles=0), srf(overflow='reject-new', maxTiles=0),
                       srf(overflow='spill'), srf(retentionMs=1000, fadeMs=1500), srf(retentionMs=1000, fadeMs=500), srf(heatColor=0x1000000),
                       srf(wetnessGain=10.5), srf(wetnessDarkening=1.5), srf(heatTintStrength=.2), srf(collisionEnabled=1), srf(renderVisible=False),
                       srf(colour=1), srf(retentionMs=.0001)])
    add('mesh', lab, [mesh(), mesh(tri()), mesh(tri(surfaceId=2)), mesh(tri(a=[0, 0, 0], b=[1, 0, 0], c=[2, 0, 0])), mesh(tri(color=0x1000000)),
                      mesh(tri(alpha=2)), mesh(tri(normal=[0, 1, 0])), mesh(subdivisions=4), mesh(subdivisions=17), mesh(subdivisions=1.5),
                      mesh(*[tri()] * 257), mesh(*[tri()] * 16, subdivisions=4), mesh(*[tri()] * 17, subdivisions=4), mesh(append=1), mesh(append=True),
                      {'op': 'mesh', 'sampling': 'braille'}, {'op': 'mesh', 'sampling': 'quarter'}, {'op': 'mesh', 'subdivisions': 2},
                      {'op': 'mesh'}, mesh(scale=2)])
    add('ribbon', lab, [rib(), rib(surfaceId=1), rib(surfaceId=2), rib(points=[[0, 0, 0]]), rib(closed=True, points=[[0, 0, 0], [1, 0, 0]]),
                        rib(width=0), rib(widths=[1, 2, 3]), rib(widths=[1, 2]), {**rib(), 'widths': [1, 2, 3], 'width': 2},
                        rib(up=[0, 0, 0]), rib(up=[1, 0, 0]), rib(interpolation='catmull-rom', subdivisions=4), rib(subdivisions=4),
                        rib(interpolation='bezier'), rib(miterLimit=.5), rib(points=[[-4, 1, 0], [0, 1, 0], [-4, 1, .01]], miterLimit=1.2),
                        rib(alpha=1.5), rib(sampling='hybrid'), rib(append=True)])
    add('model-import', lab, [model(), model(units='feet'), model(coordinates='left-handed'), {**model(), 'schema': 'x'},
                              model(transform={'position': [1, 2, 3], 'orientation': [10, 20, 30], 'scale': [1, 2, 3]}),
                              model(transform={'scale': [0, 1, 1]}), model(materials=[]), model(materials=[{'alpha': .5}]),
                              model(triangles=[{'indices': [0, 1, 3], 'material': 0}]), model(triangles=[{'indices': [0, 1, 2], 'material': 1}]),
                              model(triangles=[{'indices': [0, 1, 2]}]), model(triangles=[{'indices': [0, 1, 2], 'material': 0, 'surfaceId': 1}]),
                              model(triangles=[{'indices': [0, 1, 2], 'material': 0, 'surfaceId': 3}]), model(vertices=[[0, 0, 0], [1, 0, 0]]),
                              model(triangles=[{'indices': [0, 0, 2], 'material': 0}]), model(units='centimeters', append=True)])
    wf_setup = lab + [srf(id=2), rib(surfaceId=1), flow()]
    wf = lambda **k: {'op': 'waterfall', 'channelSurfaceId': 1, 'sheetSurfaceId': 2, 'flowId': 1, 'channelStage': 'a', 'sheetStage': 'b',
                      'referenceFlux': 1, 'drop': 2, **k}
    add('waterfall', wf_setup, [wf(), wf(sheetSurfaceId=1), wf(sheetSurfaceId=3), wf(flowId=2), wf(channelStage='b', sheetStage='a'),
                                wf(drop=0), wf(referenceFlux=0), wf(alpha=2), wf(height=2)])
    add('mesh-style', lab + [mesh()], [{'op': 'mesh-style', 'alpha': .5}, {'op': 'mesh-style', 'triangleIndex': 0, 'color': 0x112233},
                                       {'op': 'mesh-style', 'triangleIndex': 1, 'color': 1}, {'op': 'mesh-style'},
                                       {'op': 'mesh-style', 'sampling': 'cell'}, {'op': 'mesh-style', 'alpha': 2}, {'op': 'mesh-style', 'color': 1.5}])
    w = lambda *ws, **k: {'op': 'surface-waves', 'surfaceId': 1, 'waves': list(ws), **k}
    add('surface-waves', lab, [w([.2, .5, .1, 1, 0]), w(), w([.2, .5, .1]), w([300, 1, 1, 1, 0]), w(*[[1, 0, 0, 0, 0]] * 33),
                               {**w([.2, .5, .1, 1, 0]), 'surfaceId': 2}, w([.2, .5, .1, 1, 0], speed=1)])
    fo = lambda **k: {'op': 'surface-foam', 'surfaceId': 1, **k}
    add('surface-foam', lab, [fo(), fo(sourceRate=1001), fo(curvatureThreshold=1e7), fo(decay=-1), fo(impactGain=2), fo(color=0x1000000),
                              fo(surfaceId=2), fo(enabled=True), fo(width=1)])
    add('surface-foam-transport', lab + [fo()], [{'op': 'surface-foam-transport', 'surfaceId': 1, 'velocity': [1, .5]},
                                                 {'op': 'surface-foam-transport', 'surfaceId': 1, 'velocity': [1]},
                                                 {'op': 'surface-foam-transport', 'surfaceId': 1, 'velocity': [1001, 0]},
                                                 {'op': 'surface-foam-transport', 'surfaceId': 2, 'velocity': [1, 0]}])
    add('surface-foam-transport', lab, [{'op': 'surface-foam-transport', 'surfaceId': 1, 'velocity': [1, .5]}])
    add('flow', S, [flow(), flow(id=0), flow(flux=-1), flow(flux=1000001), flow(stages=[]), flow(stages=[{'name': 'a'}] * 9),
                    flow(stages=[{'name': 'a'}, {'name': 'a'}]), flow(stages=[{'name': ''}]), flow(stages=[{'name': 'a', 'tailUs': 500}]),
                    flow(stages=[{'name': 'a', 'delayUs': 1.5}]), flow(stages=[{'name': 'a', 'speed': 1}]), {'op': 'flow', 'id': 1, 'flux': 1}])
    add('flow again', S + [flow()], [flow(), {'op': 'flow-rate', 'id': 1, 'flux': 2}, {'op': 'flow-rate', 'id': 2, 'flux': 2},
                                     {'op': 'flow-rate', 'id': 1, 'flux': -2}, {'op': 'flow-rate', 'id': 1, 'flux': 2, 'stages': []}])
    fs = lambda **k: {'op': 'flow-surface', 'surfaceId': 1, 'flowId': 1, 'stage': 'b', 'referenceFlux': 2, **k}
    add('flow-surface', lab + [flow()], [fs(), fs(stage='c'), fs(flowId=2), fs(referenceFlux=0), fs(surfaceId=2), fs(alpha=1),
                                         {'op': 'remove-flow-surface', 'surfaceId': 1}, {'op': 'remove-flow-surface', 'surfaceId': 17}])
    sk = lambda **k: {'op': 'flow-sink', 'surfaceId': 1, 'flowId': 1, 'fraction': .5, 'capacity': 2, **k}
    add('flow-sink', lab + [flow()], [sk(), sk(fraction=0), sk(fraction=1.5), sk(capacity=0), sk(flowId=2), sk(surfaceId=2),
                                      sk(evaporationUs=500), sk(evaporationUs=5000)])
    add('flow-sink again', lab + [flow(), sk()], [sk(), sk(surfaceId=2)])
    add('flow-sink full', lab + [srf(id=2), flow(), sk(fraction=.7)], [sk(surfaceId=2, fraction=.4), sk(surfaceId=2, fraction=.3)])
    sp = lambda **k: {'op': 'flow-spray', 'flowId': 1, 'emitterId': 1, 'fraction': .5, 'particleVolume': .02, **k}
    add('flow-spray', lab + [flow(), em(colliders={'surfaces': [1]})], [sp(), sp(emitterId=2), sp(flowId=2), sp(fraction=0), sp(particleVolume=0)])
    add('flow-spray count', lab + [flow(), em(count=5, colliders={'surfaces': [1]})], [sp()])
    th = lambda **k: {'op': 'flow-thickness', 'surfaceId': 1, 'width': 3, 'speed': 1, 'maxDepth': 1, **k}
    th_setup = lab + [rib(surfaceId=1), flow(), fs()]
    add('flow-thickness', th_setup, [th(), th(width=0), th(maxDepth=65), th(direction=[0, 0, 0]), th(direction=[2, 0, 0]),
                                     th(direction=[1, 0, 0]), th(direction=[0, 1]), th(speed=.1), th(surfaceId=2), th(colour=1)])
    add('flow-thickness unbound', lab + [rib(surfaceId=1), flow()], [th()])
    add('flow-thickness settings', th_setup + [th()],
        [{'op': 'flow-thickness-settings', 'surfaceId': 1, 'width': 2}, {'op': 'flow-thickness-settings', 'surfaceId': 1, 'width': .2},
         {'op': 'flow-thickness-settings', 'surfaceId': 1}, {'op': 'flow-thickness-settings', 'surfaceId': 2, 'width': 2},
         {'op': 'flow-rate', 'id': 1, 'flux': 2.9}, {'op': 'flow-rate', 'id': 1, 'flux': 3.1}, th(), mesh(),
         mesh(append=True), {'op': 'remove-flow-surface', 'surfaceId': 1}, {'op': 'remove-flow-thickness', 'surfaceId': 1},
         {'op': 'remove-flow-thickness', 'surfaceId': 2}, w([.2, .5, .1, 1, 0])])
    sw = lambda **k: {'op': 'surface-water', 'surfaceId': 1, 'capacity': 1, **k}
    add('surface-water', lab, [sw(), sw(capacity=0), sw(evaporationUs=500), sw(evaporationUs=2000), sw(surfaceId=2), sw(rate=1)])
    add('surface-water again', lab + [sw()], [sw()])
    fb = lambda **k: {'op': 'float-body', 'id': 1, 'surfaceId': 1, **k}
    add('float-body', lab, [fb(), fb(id=0), fb(surfaceId=2), {'op': 'float-body', 'id': 1}, fb(mass=0), fb(radius=65), fb(fluidDensity=-1),
                            fb(gravity=300), fb(drag=1001), fb(position=[0, 0, 16001]), fb(velocity=[1, 2]), fb(color=0x1000000),
                            fb(visible=0), fb(spin=1), {'op': 'remove-float-body', 'id': 3}, {'op': 'remove-float-body', 'id': 1, 'drag': 2}])
    add('float-body again', lab + [fb()], [{'op': 'float-body', 'id': 1, 'drag': 5}, {'op': 'remove-float-body', 'id': 1}])
    add('emitter', lab + [mesh()], [em(colliders={'surfaces': [1]}), em(colliders={'surfaces': [2]}), em(colliders={'surfaces': [1, 1]}),
                                    em(colliders={'surfaces': [0]}), em(colliders={'floor': 1}), em(colliders={'roof': True}),
                                    em(deposit=True, collision=False), em(deposit=True, colliders={'floor': False}), em(rate=5, count=5),
                                    em(rate=5, cycles=2), em(count=-1), em(shape='cone'), em(endStyle='melt'), em(sizeMin=2, sizeMax=1),
                                    em(lifetimeMinMs=2000, lifetimeMaxMs=1000), em(effect='weather/nothing'), em(surfaceAlpha=.5),
                                    em(effect='weather/autumn-drift', surfaceAlpha=.5), em(material=2), em(alpha=2), em(tumble=[0, 0, 800]),
                                    em(lifetimeMinMs=.5), em(sizeMax=.03), em(effect='weather/copper-cinders', sizeMax=.05),
                                    em(shapeWeights=[0, 0, 0]), em(endStyle='quench'), em(effect='weather/copper-cinders', endStyle='quench'),
                                    em(startTimeUs=86399000000, runningTimeMs=2000), em(effect='weather/chrysanthemum'),
                                    em(birthOrientation=[10, 0, 0]), em(nearDistance=1, farDistance=50), em(topology=2), em(material=16)])
    material = {'op': 'material', 'id': 7, 'channels': {'l': .81, 'c': .11, 'h': 55}}
    add('emitter material', lab + [mesh(), material], [em(material=7)])
    add('emitter material', lab + [mesh(), material, em(material=7)],
        [dict(material, channels={'h': 225}), dict(material, alpha=.5), dict(material, channels={'h': {'initial': 55, 'rate': 10}})])
    return cases

def all_cases():
    return floor_cases() + arc_cases() + camera_cases() + field_cases() + flight_cases() + window_cases() + simulation_cases()

def old_accepts(setup, command):
    sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
    from nocturne_native import NativeScene
    lib = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
    with NativeScene(seed=2030, library=lib) as s:
        for c in setup:
            s.command(c)
        try:
            s.command(command)
            return True, ''
        except Exception as e:
            return False, str(e)

def new_accepts(setup, command):
    lines = '\n'.join(json.dumps(c) for c in setup + [command]) + '\n'
    run = subprocess.run([RUNNER, '--probe'], input=lines, capture_output=True, text=True)
    out = run.stdout.strip().splitlines()
    if len(out) != len(setup) + 1 or any(o != 'ok' for o in out[:-1]):
        return None, 'setup rejected: ' + ' | '.join(out)
    return out[-1] == 'ok', out[-1].split('\t', 1)[-1] if out[-1] != 'ok' else ''

def run(case):
    family, setup, command = case
    o, oe = old_accepts(setup, command)
    n, ne = new_accepts(setup, command)
    # A case whose setup the vocabulary does not draw yet cannot be judged either.
    unsupported = n is not True and ('not supported by the catalog vocabulary' in ne or 'not drawn by the catalog vocabulary' in ne)
    verdict = 'agree' if n == o else 'unsupported' if unsupported and (o or n is None) else 'DISAGREE'
    return {'family': family, 'setup': setup, 'command': command, 'old': o, 'oldError': oe, 'new': n, 'newError': ne, 'verdict': verdict}

def main():
    args = sys.argv[1:]
    only = args[args.index('--only') + 1] if '--only' in args else None
    cases = [c for c in all_cases() if not only or only in c[0] or only in json.dumps(c[2])]
    if not cases:
        sys.exit('no validation cases matched')
    with ThreadPoolExecutor(max_workers=4) as pool:
        rows = list(pool.map(run, cases))
    for r in rows:
        if r['verdict'] != 'agree':
            print(r['verdict'], json.dumps(r['command']), '| old:', r['oldError'] or 'ok', '| new:', r['newError'] or 'ok')
    summary = {}
    for r in rows:
        s = summary.setdefault(r['family'].split()[0], {'cases': 0, 'agree': 0, 'unsupported': 0, 'disagree': 0, 'oldRejects': 0})
        s['cases'] += 1
        s['oldRejects'] += not r['old']
        s[{'agree': 'agree', 'unsupported': 'unsupported', 'DISAGREE': 'disagree'}[r['verdict']]] += 1
    OUT.mkdir(parents=True, exist_ok=True)
    json.dump({'summary': summary, 'rows': rows}, open(OUT / 'catalog-validation.json', 'w'), indent=1)
    print(json.dumps(summary))

    return int(any(r['verdict'] == 'DISAGREE' for r in rows))

if __name__ == '__main__':
    sys.exit(main())
