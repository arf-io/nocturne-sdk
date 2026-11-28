"""Compare the SDK's bundled math (<nocturne/numeric.h>) with the original
engine and with a 60-digit reference.

  numeric_parity.py NUMERIC_TEST [--count N] [--seed S] [--emit-table PATH]

NUMERIC_TEST is the built tests/consumer/numeric.c (build/nocturne_numeric). It
prints its own results for seeded inputs. sin, cos, tan, atan, atan2 and
exp must equal the original engine's bundled fdlibm (called through the
old native library) bit for bit. expm1, log, log1p, pow, cbrt and hypot,
which the original engine did not have, must be within one unit in the
last place of a decimal reference. The platform C library is compared too,
to show how often it disagrees. --emit-table writes tests/consumer/numeric_table.inc
from fixed edge cases plus the first seeded rows. Writes
build-parity/numeric-parity.json.
"""
import argparse, ctypes, decimal, json, math, struct, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK, OUT

OLD = {'sin': 'nrOriginalSin', 'cos': 'nrOriginalCos', 'tan': 'nrOriginalTan', 'atan': 'nrOriginalAtan',
       'atan2': 'nrOriginalAtan2', 'exp': 'nrOriginalExp'}
TWO = {'atan2', 'pow', 'hypot'}
D = decimal.Decimal
CTX = decimal.Context(prec=60, Emax=10**6, Emin=-10**6, traps=[])

def f64(bits): return struct.unpack('<d', struct.pack('<Q', bits))[0]
def bits(value): return struct.unpack('<Q', struct.pack('<d', value))[0]

def reference(name, x, y):
    """A 60-digit value, or None where the reference does not apply."""
    if not (math.isfinite(x) and math.isfinite(y)): return None
    X, Y = D(x), D(y)
    with decimal.localcontext(CTX):
        if name == 'exp': return X.exp() if x < 1000 else None
        # Below 1e-12 the series to the fourth power is exact to 60 digits;
        # exp(x) - 1 would cancel to zero.
        if name == 'expm1':
            if abs(x) < 1e-12: return X + X ** 2 / 2 + X ** 3 / 6 + X ** 4 / 24
            return X.exp() - 1 if x < 1000 else None
        if name == 'log': return X.ln() if x > 0 else None
        if name == 'log1p':
            if abs(x) < 1e-12: return X - X ** 2 / 2 + X ** 3 / 3 - X ** 4 / 4
            return (1 + X).ln() if x > -1 else None
        if name == 'cbrt':
            if x == 0: return D(0)
            magnitude = (abs(X).ln() / 3).exp()
            return magnitude if x > 0 else -magnitude
        if name == 'hypot': return (X * X + Y * Y).sqrt()
        if name == 'pow':
            if x > 0: return (Y * X.ln()).exp() if abs(y * math.log(x)) < 2000 else None
            if x < 0 and y == int(y):
                magnitude = (Y * (-X).ln()).exp() if abs(y * math.log(-x)) < 2000 else None
                if magnitude is None: return None
                return magnitude if int(y) % 2 == 0 else -magnitude
            return None
    return None

def ulp_error(result, exact):
    if exact is None: return None
    if not math.isfinite(result):
        return 0.0 if abs(exact) > D(1.7976931348623157e308) else float('inf')
    if exact == 0: return 0.0 if result == 0 else float('inf')
    unit = math.ulp(result) if result != 0 else 5e-324
    with decimal.localcontext(CTX):
        return float(abs(D(result) - exact) / D(unit))

def libm(name, x, y):
    try:
        if name == 'expm1': return math.expm1(x)
        if name == 'log1p': return math.log1p(x)
        if name == 'cbrt': return math.cbrt(x)
        if name in TWO: return getattr(math, name)(x, y)
        return getattr(math, name)(x)
    except (OverflowError, ValueError):
        return None

EDGE = [0.0, -0.0, 5e-324, -5e-324, 2.2250738585072014e-308, 1e-300, 2 ** -28, 2 ** -54, 0.25, 0.4375, 0.5,
        0.6875, 0.75, 0.7853981633974483, f64(0x3fe921fb00000000), f64(0x3fe921fc00000000), 1.0, 1.1875, 1.5,
        1.5707963267948966, 2.0, 2.4375, 3.141592653589793, 4.71238898038469, 10.0, 100.0, 709.782712893384,
        709.79, -708.39, -745.1332191019411, -745.14, 1e5, f64(0x413921fb54442d18), f64(0x413921fc00000000),
        1e9, 1e22, 2 ** 66, 1e300, 1.7976931348623157e308, -1.0, -0.5, -2.5, -1e22, -1e300,
        float('inf'), float('-inf'), float('nan'), 1 + 2 ** -52, 1 - 2 ** -53, 0.7071067811865476]
PAIRS = [(0.0, 0.0), (-0.0, -0.0), (0.0, -0.0), (-0.0, 1.0), (1.0, 0.0), (1.0, -1.0), (-1.0, -1.0),
         (float('inf'), float('inf')), (float('inf'), float('-inf')), (1.0, float('inf')), (1.0, float('-inf')),
         (1e300, 1e-300), (1e-300, 1e300), (float('nan'), 1.0), (2.0, 0.5), (2.0, -0.5), (-8.0, 1 / 3),
         (-2.0, 3.0), (-2.0, -3.0), (10.0, 15.0), (2.0, 1023.0), (2.0, 1024.0), (2.0, -1074.0), (2.0, -1075.0),
         (0.5, 1e10), (1 + 2 ** -52, 2 ** 53), (3.0, 4.0), (5e-324, 5e-324), (1.7976931348623157e308, 1.0),
         (1e308, 1e308), (0.0, -1.0), (-0.0, -3.0), (float('-inf'), 3.0), (float('-inf'), -2.0), (7.0, 1e-320)]
NAMES = ['sin', 'cos', 'tan', 'atan', 'atan2', 'exp', 'expm1', 'log', 'log1p', 'pow', 'cbrt', 'hypot']

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('numeric'); parser.add_argument('--count', type=int, default=20000)
    parser.add_argument('--seed', type=int, default=2030); parser.add_argument('--emit-table')
    args = parser.parse_args()
    old_lib = ctypes.CDLL(str(next((OLD_SDK / 'native/dist').glob('libnocturne_native.*'))))
    old = {}
    for name, symbol in OLD.items():
        fn = getattr(old_lib, symbol); fn.restype = ctypes.c_double
        fn.argtypes = [ctypes.c_double] * (2 if name in TWO else 1); old[name] = fn
    def sdk_rows(extra):
        out = subprocess.run([args.numeric, '--dump', str(args.count), str(args.seed)], check=True,
                             capture_output=True, text=True).stdout.split('\n')
        return [(n, int(x, 16), int(y, 16), int(r, 16)) for n, x, y, r in (l.split() for l in out if l)]
    rows = sdk_rows(None)
    report = {name: {'inputs': 0, 'old_equal': None, 'max_ulp': 0.0, 'over_one_ulp': 0, 'libm_differs': 0}
              for name in NAMES}
    worst = {}
    for name, xb, yb, rb in rows:
        x, y, r = f64(xb), f64(yb), f64(rb); entry = report[name]; entry['inputs'] += 1
        if name in old:
            o = old[name](x, y) if name in TWO else old[name](x)
            same = bits(o) == rb or (math.isnan(o) and math.isnan(r))
            entry['old_equal'] = (entry['old_equal'] or 0) + same
            if not same: worst.setdefault(name, []).append((x, y, r, o))
        else:
            err = ulp_error(r, reference(name, x, y))
            if err is not None:
                entry['max_ulp'] = max(entry['max_ulp'], err)
                if err >= 1: entry['over_one_ulp'] += 1; worst.setdefault(name, []).append((x, y, r, err))
        lm = libm(name, x, y)
        if lm is not None and bits(lm) != rb and not (math.isnan(lm) and math.isnan(r)): entry['libm_differs'] += 1
    for name in NAMES:
        entry = report[name]; print(name, json.dumps(entry))
        for item in worst.get(name, [])[:5]: print('   mismatch', item)
    OUT.mkdir(parents=True, exist_ok=True)
    json.dump({'seed': args.seed, 'countPerFunction': args.count, 'functions': report},
              open(OUT / 'numeric-parity.json', 'w'), indent=1)
    failed = any(report[n]['old_equal'] != report[n]['inputs'] for n in OLD) or \
             any(report[n]['over_one_ulp'] for n in NAMES if n not in OLD)
    if args.emit_table:
        emit(args, old, rows)
    sys.exit(1 if failed else 0)

def emit(args, old, rows):
    """Edge cases and the first 24 seeded rows per function. Old-engine rows
    use its result; the others use the SDK result checked above."""
    lines = []
    seen = set()
    def add(name, x, y, expected):
        key = (name, bits(x), bits(y))
        if key in seen: return
        seen.add(key)
        lines.append('{"%s", 0x%016xu, 0x%016xu, 0x%016xu},' % (name, bits(x), bits(y), bits(expected)))
    by_name = {}
    for name, xb, yb, rb in rows: by_name.setdefault(name, []).append((f64(xb), f64(yb), f64(rb)))
    edge_results = edge_values(args.numeric)
    for name in NAMES:
        for (x, y), r in edge_results[name]:
            expected = (old[name](x, y) if name in TWO else old[name](x)) if name in old else r
            add(name, x, y, expected)
        for x, y, r in by_name[name][:24]:
            expected = (old[name](x, y) if name in TWO else old[name](x)) if name in old else r
            add(name, x, y, expected)
    Path(args.emit_table).write_text('/* Generated by tools/parity/numeric_parity.py --emit-table. */\n' +
                                     '\n'.join(lines) + '\n')
    print('wrote', len(lines), 'rows to', args.emit_table)

def edge_values(numeric):
    """Evaluate the edge inputs through the SDK test binary's --eval mode."""
    requests = []
    for name in NAMES:
        inputs = PAIRS if name in TWO else [(x, 0.0) for x in EDGE]
        if name in TWO: inputs = inputs + [(x, 1.0) for x in EDGE[:12]]
        requests += [(name, x, y) for x, y in inputs]
    text = '\n'.join('%s %016x %016x' % (n, bits(x), bits(y)) for n, x, y in requests) + '\n'
    out = subprocess.run([numeric, '--eval'], input=text, check=True, capture_output=True, text=True).stdout.split()
    results = {}
    for (name, x, y), r in zip(requests, out):
        results.setdefault(name, []).append(((x, y), f64(int(r, 16))))
    return results

if __name__ == '__main__':
    main()
