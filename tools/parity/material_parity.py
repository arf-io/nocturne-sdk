"""Compare the SDK's paint tracks with the original engine's nrTrack, and
the SDK's OKLCH conversion with the original nrLabColor.

  material_parity.py MATERIAL_TEST LCH_PROBE [--cases N] [--seed S]

MATERIAL_TEST is the built tests/consumer/material.c (build/nocturne_material,
--track mode). LCH_PROBE is examples/asset-lab's asset_lab binary, whose
oklch mode converts "L C h" rows through nt_color_to_rgba_with: chroma
reduced in 16 bisection steps, bytes nearest in linear light. Tracks must agree bit for bit for every boundary and every
easing but sine (the original eases sine with a 4096-entry table; the SDK
with the bundled cosine), which is reported separately. Writes
build-parity/material-parity.json.
"""
import argparse, ctypes, json, random, struct, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK, OUT

class Track(ctypes.Structure):
    _fields_ = [('initial', ctypes.c_double), ('rate', ctypes.c_double), ('min', ctypes.c_double),
                ('max', ctypes.c_double), ('step', ctypes.c_double), ('periodUs', ctypes.c_uint64),
                ('boundary', ctypes.c_int), ('easing', ctypes.c_int), ('seed', ctypes.c_uint32)]

# The original easing numbers and the SDK's NtEasing values for them.
EASING = {0: 0, 1: 1, 2: 2, 3: 4, 4: 5, 5: 6, 6: 8}

def bits(value): return struct.unpack('<Q', struct.pack('<d', value))[0]

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('material'); parser.add_argument('probe')
    parser.add_argument('--cases', type=int, default=40000); parser.add_argument('--seed', type=int, default=2030)
    args = parser.parse_args()
    lib = ctypes.CDLL(str(next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))))
    nr_track = lib.nrTrack; nr_track.restype = ctypes.c_double
    nr_track.argtypes = [ctypes.POINTER(Track), ctypes.c_uint64, ctypes.c_double]
    rng = random.Random(args.seed)
    rows = []
    for _ in range(args.cases):
        lo = rng.choice([0, 0, -1, 10, rng.uniform(-50, 50)]); hi = lo + rng.choice([1, 360, .5, 0, rng.uniform(0, 100)])
        t = Track(rng.uniform(lo, hi) if rng.random() < .8 else rng.uniform(-500, 500), rng.choice([0, 1, -1, 12, .25, rng.uniform(-50, 50)]),
                  lo, hi, rng.choice([0, 0, 1, 13, rng.uniform(-5, 5)]), rng.choice([1000000, 250000, 1, 3600000000, 777777]),
                  rng.randrange(5), rng.randrange(7), rng.randrange(2 ** 32))
        rows.append((t, rng.choice([0, 1, 400000, 1200000, 3000000, rng.randrange(10 ** 10)]), rng.choice([0, 0, 1, 7, rng.uniform(-20, 20)])))
    text = ''.join(f'{t.initial!r} {t.rate!r} {t.min!r} {t.max!r} {t.step!r} {t.periodUs} {t.boundary} '
                   f'{EASING[t.easing]} {t.seed} {us} {index!r} 1\n' for t, us, index in rows)
    out = subprocess.run([args.material, '--track'], input=text, capture_output=True, text=True, check=True).stdout.split()
    by_easing = {}
    mismatches = []
    for (t, us, index), line in zip(rows, out):
        old = nr_track(ctypes.byref(t), us, index)
        same = line != 'error' and int(line, 16) == bits(old)
        entry = by_easing.setdefault(t.easing, [0, 0]); entry[0] += 1; entry[1] += same
        if not same: mismatches.append((t.initial, t.rate, t.min, t.max, t.step, t.periodUs, t.boundary, t.easing, us, index, line, old))
    tracks = {f'easing{k}': {'cases': v[0], 'equal': v[1]} for k, v in sorted(by_easing.items())}
    print('tracks', json.dumps(tracks))
    for m in mismatches[:5]: print('  mismatch', m)

    lab = lib.nrLabColor; lab.restype = ctypes.c_uint32; lab.argtypes = [ctypes.c_double] * 3
    sin_table = lib.nrSin; sin_table.restype = ctypes.c_double; sin_table.argtypes = [ctypes.c_double]
    cos_table = lib.nrCos; cos_table.restype = ctypes.c_double; cos_table.argtypes = [ctypes.c_double]
    colors = [(rng.random(), rng.random() * .35, rng.random() * 360) for _ in range(20000)]
    colors += [(round(l, 2), round(c, 3), float(int(h))) for l, c, h in colors[:5000]]
    probe = subprocess.run([args.probe, 'oklch'], input=''.join(f'{l!r} {c!r} {h!r}\n' for l, c, h in colors),
                           capture_output=True, text=True, check=True).stdout.split()
    differ = []
    for (l, c, h), value in zip(colors, probe):
        old = lab(l, c * cos_table(h), c * sin_table(h)); new = int(value)
        if old != new:
            differ.append({'lch': [l, c, h], 'old': f'{old:06x}', 'sdk': f'{new:06x}',
                           'max_channel_delta': max(abs(((old >> s) & 255) - ((new >> s) & 255)) for s in (0, 8, 16))})
    oklch = {'cases': len(colors), 'equal': len(colors) - len(differ),
             'max_channel_delta': max((d['max_channel_delta'] for d in differ), default=0), 'examples': differ[:8]}
    print('oklch', json.dumps({k: oklch[k] for k in ('cases', 'equal', 'max_channel_delta')}))
    OUT.mkdir(parents=True, exist_ok=True)
    json.dump({'tracks': tracks, 'trackMismatches': len(mismatches), 'oklch': oklch},
              open(OUT / 'material-parity.json', 'w'), indent=1)
    sys.exit(1 if mismatches else 0)

if __name__ == '__main__':
    main()
