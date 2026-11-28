"""Render one original landscape with the nocturne-tui-sdk native library.

usage: old_scene.py <scene> <columns> <rows> <time_us> <out.json> [stars]

With `stars` the old default environment's starfield stays on.
"""
import sys, json
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
lib = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
scene_name, w, h, t_us = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
with NativeScene(library=lib) as s:
    s.command({"op": "resize", "width": w, "height": h})
    # The old default environment adds a starfield layer over the scene; turn it
    # off so the comparison covers the landscape alone.
    if 'stars' not in sys.argv[6:]:
        s.command({"op": "environment", "stars": 0})
    s.command({"op": "scene-art", "scene": scene_name})
    s.advance_to(t_us)
    f = s.render()
    info = s.info()
    print(json.dumps({"sceneArt": info.get("sceneArt"), "camera": info.get("camera")}, indent=1)[:3000], file=sys.stderr)
    words = f.words()
    print(f.width, f.height, len(words), words[:2], file=sys.stderr)
    json.dump({"width": f.width, "height": f.height, "cells": [list(x) for x in words]}, open(sys.argv[5], 'w'))
