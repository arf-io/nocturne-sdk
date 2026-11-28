"""Build the SDK install and every example, then run every parity tool.

usage: run_all.py [--skip-build] [--jobs N] [tool ...]

Each tool compares this SDK with nocturne-tui-sdk (NOCTURNE_TUI_SDK, or a
sibling checkout) and writes its scores under build-parity/. This runner
puts each example in the build directory its tools expect, runs the tools
(several at once), keeps each tool's output in build-parity/logs/ and prints
one line per tool: its exit status and the last line it printed. It exits
nonzero if any tool does.
"""
import os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import REPO, OUT

EXAMPLES = {
    'widget-sheet': ('build-widgets', 'widget_sheet', 'WIDGET_SHEET'),
    'mixed-materials': ('build-mixed', 'mixed_materials', 'MIXED_MATERIALS'),
    'scenic-art': ('build-scenic', 'scenic_art', 'SCENIC_ART'),
    'model-view': ('build-model', 'model_view', 'MODEL_VIEW'),
    'text-transitions': ('build-text', 'text_transitions', 'TEXT_TRANSITIONS'),
    'prompt-catalog': ('build-prompt', 'prompt_catalog', 'PROMPT_CATALOG'),
    'window-catalog': ('build-window', 'window_catalog', 'WINDOW_CATALOG'),
    'weather-catalog': ('build-weather', 'weather_catalog', 'WEATHER_CATALOG'),
    'camera-sky': ('build-sky', 'camera_sky', 'CAMERA_SKY'),
    'surface-flow-float': ('build-float', 'surface_flow_float', 'SURFACE_FLOW_FLOAT'),
    'asset-lab': ('build-asset', 'asset_lab', 'ASSET_LAB'),
    'graph-3d': ('build-graph3d', 'graph_3d', 'GRAPH_3D'),
    'stage-sheet': ('build-stage', 'stage_sheet', 'STAGE_SHEET'),
    'scene-json': ('build-scene', 'scene_json', 'SCENE_JSON'),
}
# Tools in an order that respects what they read from each other.
FIRST = [['old_widgets.py', str(OUT / 'widgets')], ['scene_documents.py']]
TOOLS = ['widget_parity.py', 'atlas_parity.py', 'scenic_parity.py', 'scenic_stars_parity.py', 'model_parity.py',
         'text_parity.py', 'prompt_parity.py', 'window_parity.py', 'weather_parity.py', 'camera_parity.py',
         'sim_parity.py', 'assets_parity.py', 'graph_parity.py', 'stage_parity.py', 'plot_parity.py',
         'material_frame_parity.py', 'decl_parity.py']
LAST = ['scene_parity.py']          # reads other tools' dumps and builds on model_parity's mesh

def run(command, log):
    with open(log, 'w') as out:
        return subprocess.run(command, cwd=REPO, env=ENV, stdout=out, stderr=subprocess.STDOUT).returncode

def build():
    steps = [['cmake', '-S', '.', '-B', 'build'], ['cmake', '--build', 'build', '-j8'],
             ['cmake', '--install', 'build', '--prefix', str(REPO / 'install')]]
    for name, (directory, _, _) in EXAMPLES.items():
        steps += [['cmake', '-S', f'examples/{name}', '-B', directory, f'-DCMAKE_PREFIX_PATH={REPO / "install"}'],
                  ['cmake', '--build', directory, '-j8']]
    for step in steps:
        if subprocess.run(step, cwd=REPO, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE).returncode:
            sys.exit('build step failed: ' + ' '.join(step))

def tool(name):
    arguments = name if isinstance(name, list) else [name]
    log = LOGS / (Path(arguments[0]).stem + '.log')
    status = run([sys.executable, str(Path(__file__).parent / arguments[0])] + arguments[1:], log)
    lines = [line for line in log.read_text(errors='replace').splitlines() if line.strip()]
    return arguments[0], status, (lines[-1] if lines else '')[:150]

ENV = dict(os.environ)
ENV.setdefault('NOCTURNE_TUI_SDK', str(REPO.parent / 'nocturne-tui-sdk'))
if not (Path(ENV['NOCTURNE_TUI_SDK']) / 'native' / 'dist').is_dir():
    sys.exit('set NOCTURNE_TUI_SDK to a nocturne-tui-sdk checkout with its native library built '
             '(sh build-native.sh --native-only); looked in ' + ENV['NOCTURNE_TUI_SDK'])
for directory, binary, variable in EXAMPLES.values():
    ENV[variable] = str(REPO / directory / binary)
LOGS = OUT / 'logs'
LOGS.mkdir(parents=True, exist_ok=True)
arguments = sys.argv[1:]
jobs = 4
if '--jobs' in arguments:
    at = arguments.index('--jobs'); jobs = int(arguments[at + 1]); del arguments[at:at + 2]
if '--skip-build' in arguments: arguments.remove('--skip-build')
else: build()
chosen = [t for t in TOOLS + LAST if not arguments or t in arguments or Path(t).stem in arguments]
results = [tool(t) for t in FIRST]
with ThreadPoolExecutor(jobs) as pool:
    results += list(pool.map(tool, [t for t in chosen if t not in LAST]))
results += [tool(t) for t in chosen if t in LAST]
for name, status, last in results:
    print(f'{"ok  " if status == 0 else "FAIL"} {name:28} {last}')
sys.exit(any(status for _, status, _ in results))
