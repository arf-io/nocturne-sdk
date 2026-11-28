"""Animated PNG of a landscape from new-SDK frames (cells dumped from NtFrame)."""
import subprocess, sys, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent)); import compare
from paths import SCENIC_ART
scene, out = sys.argv[1], sys.argv[2]
frames = []
with tempfile.TemporaryDirectory() as tmp:
    for n in range(36):
        t = 1200 + n * 100
        p = Path(tmp) / f'{n}.tsv'
        subprocess.run([SCENIC_ART, scene, '--size', '120x34',
                        '--time', str(t), '--dump', p], check=True)
        w, h, cells = compare.load_new(p)
        frames.append(compare.draw(cells, w, h, f'nocturne-sdk + examples/scenic-art  /  {scene}  /  {t/1000:.1f} s').convert('P', palette=0, colors=128))
frames[0].save(out, save_all=True, append_images=frames[1:], duration=100, loop=0, optimize=True, format='PNG')
print(out)
