"""Differential test of the SDK's ANSI art decoder against the original
importer, parseAnsi in nocturne-tui-sdk's integrations/tdfiglet_bridge.py.

  ansi_parity.py CELL_ART_TEST [--cases N] [--seed S]

CELL_ART_TEST is the built tests/consumer/cell_art.c (build/nocturne_cell_art),
which decodes stdin with --ansi. Each case is a generated ANSI string
(SGR in every form, malformed and huge parameters, OSC/DCS/PM/APC strings,
lone escapes, controls, wide and combining characters, CR/LF) with random
bounds. Both sides must agree on the cells, or on the error class (a
ValueError from Python is INVALID_ARGUMENT unless it is a bound, which is
OUT_OF_RANGE). Writes build-parity/ansi-parity.json.
"""
import argparse, json, random, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK, OUT
sys.path.insert(0, str(OLD_SDK / 'integrations'))
from tdfiglet_bridge import parseAnsi

RANGE_ERRORS = ('art too wide', 'art too tall', 'Art rectangle exceeds cell budget', 'ANSI payload too large')

def piece(rng):
    kind = rng.randrange(22)
    if kind < 6: return rng.choice('ABCxyz █▀▄░▒▓⣿⠁é漢🌙́ ')
    if kind == 6: return rng.choice(['\n', '\r\n', '\r', '\t', '\x07', '\x7f', '\x85', '\xa0', ' ', '\x1c'])
    if kind < 12:
        params = [rng.choice(['', '0', '1', '22', '3' + str(rng.randrange(10)), '9' + str(rng.randrange(8)),
                              '4' + str(rng.randrange(10)), '10' + str(rng.randrange(8)), '38', '48', '5', '2',
                              str(rng.randrange(300)), str(rng.randrange(10 ** 25)), '007'])
                  for _ in range(rng.randrange(1, 7))]
        tail = rng.choice(['', '', '', ' ', '  ', '!', ' +', ':1', '?'])
        return '\x1b[' + ';'.join(params) + tail + rng.choice('mmmmHKJAm')
    if kind == 12: return '\x1b[38;5;' + str(rng.choice([0, 15, 16, 100, 231, 232, 255, 256, 10 ** 22])) + 'm'
    if kind == 13:
        return '\x1b[' + rng.choice(['38', '48']) + ';2;' + ';'.join(
            str(rng.choice([0, 1, 128, 255, 256, 999])) for _ in range(rng.randrange(1, 4))) + 'm'
    if kind == 14: return '\x1b]' + rng.choice(['0;title', '8;;http://x', '', '\x1b[31m']) + rng.choice(['\x07', '\x1b\\', '', '\x1bX'])
    if kind == 15: return '\x1b' + rng.choice('P^_') + rng.choice(['q', 'data\n', '', '\x1b[1m']) + rng.choice(['\x1b\\', '', '\n'])
    if kind == 16: return '\x1b' + rng.choice(['(B', ')0', '7', '8', '=', '\n', 'c', '[', '[?25l', '[5;5H', '[2K'])
    if kind == 17: return '\x1b'
    if kind == 18: return rng.choice(['   ', '\n\n', ' \n ', '　'])
    return rng.choice(['ab', 'NOCTURNE', '\x1b[1;31mX\x1b[0m', '\x1b[7m \x1b[27m'])

def case(rng):
    text = ''.join(piece(rng) for _ in range(rng.randrange(0, 40)))
    bounds = (0, 0, 0) if rng.random() < .6 else \
        (rng.choice([0, 1, 2, 3, 5, 12, 40]), rng.choice([0, 1, 2, 3, 6]), rng.choice([0, 1, 4, 9, 30, 500]))
    return text, bounds

def old(text, bounds):
    width, height, cells = bounds
    try:
        art = parseAnsi(text, maxWidth=width or None, maxHeight=height or None, maxCells=cells or 8 * 1024 * 1024)
    except ValueError as error:
        return {'error': 'range' if str(error) in RANGE_ERRORS else 'invalid'}
    return {'width': art['width'], 'height': art['height'], 'cells': art['cells']}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cell_art'); parser.add_argument('--cases', type=int, default=3000)
    parser.add_argument('--seed', type=int, default=2030)
    args = parser.parse_args()
    rng = random.Random(args.seed)
    agree, failures, kinds = 0, [], {'cells': 0, 'invalid': 0, 'range': 0}
    for index in range(args.cases):
        text, bounds = case(rng)
        expected = old(text, bounds)
        run = subprocess.run([args.cell_art, '--ansi', *map(str, bounds)], input=text.encode('utf-8'),
                             capture_output=True, check=True)
        actual = json.loads(run.stdout)
        if actual == expected:
            agree += 1; kinds[expected.get('error', 'cells')] += 1
        else:
            failures.append({'case': index, 'text': text, 'bounds': bounds, 'old': expected, 'sdk': actual})
    report = {'seed': args.seed, 'cases': args.cases, 'agree': agree, 'outcomes': kinds,
              'failures': failures[:20]}
    OUT.mkdir(parents=True, exist_ok=True)
    json.dump(report, open(OUT / 'ansi-parity.json', 'w'), indent=1)
    print(json.dumps({k: report[k] for k in ('cases', 'agree', 'outcomes')}))
    for failure in failures[:5]: print(json.dumps(failure)[:600])
    sys.exit(0 if agree == args.cases else 1)

if __name__ == '__main__':
    main()
