"""Render the 18 old widget kinds in both atlas states with nocturne-tui-sdk,
using the exact requests from docs/current/components.json.

usage: old_widgets.py OUTDIR    (writes <kind>-<state>.json cell dumps)
"""
import json, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK
sys.path.insert(0, str(OLD_SDK / 'native/bindings/python'))
from nocturne_native import NativeScene
lib = next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))
out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
atlas = json.load(open(OLD_SDK / 'docs/current/components.json'))
for component in atlas['components']:
    if not component['id'].startswith('widget-'):
        continue
    for state in component['states']:
        with NativeScene(library=lib) as s:
            for command in state['commands']:
                s.command(command)
            s.advance_to(state['timeUs'])
            f = s.render()
            json.dump({'width': f.width, 'height': f.height, 'cells': [list(c) for c in f.words()]},
                      open(out / f"{component['id'][7:]}-{state['id']}.json", 'w'))
print('ok')
