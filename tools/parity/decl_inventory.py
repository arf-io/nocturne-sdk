"""Map every field of the original command inventory (157 ops) onto the
scene field model (<nocturne/scene.h> NtSceneType and flags), to show the
registry can declare the old vocabulary. A field maps declaratively when one
field type expresses it; otherwise it is JSON validated by the op's check
hook, and the reason is recorded. Writes build-parity/decl-inventory.json."""
import json, re, sys
from collections import Counter
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK, OUT

inv = json.load(open(OLD_SDK / 'docs/current/command-inventory.json'))

def classify(t):
    t = t.replace(' | undefined', '').strip()
    if t.endswith(' | null') and t != 'number | null':
        k, why = classify(t[:-7])
        return (k + ' NULLABLE', why)
    if t == 'number | null': return 'number NULLABLE', None
    if t == 'string | number': return 'color (COLOR accepts "#rrggbb" and 0xRRGGBB)', None
    if re.fullmatch(r'("[^"]*" \| )*Easing( \| "[^"]*")*', t): return 'choice', None
    if t.startswith('string | number | boolean | Numeric'): return 'expression (EXPRESSION, or JSON compiled by the op)', None
    if t in ('number', 'NumericUnit') or re.fullmatch(r'(\d+ \| )*\d+', t): return 'number/integer (BOUNDED)', None
    if t in ('boolean', 'true', 'false'): return 'boolean', None
    if t == 'string': return 'string', None
    if re.fullmatch(r'("[^"]*"( \| )?)+', t): return 'choice', None
    if t in ('Vector3', '[number, number, number]', 'readonly [number, number, number]', '[number, number]',
             'readonly [number, number] ', 'readonly [number, number]', 'readonly [number, number, number, number]',
             '[number, number, number, number]') or t.startswith('readonly number[]') or t == 'number[]':
        return 'number LIST (min/max items)', None
    if 'Expression' in t or 'path: string; pointer' in t or t in ('NumericOperands', 'DataOperands', 'NumericIntentField'):
        return 'expression (EXPRESSION, or JSON compiled by the op)', None
    if 'ValueCondition' in t or 'Condition' in t or t.startswith('{ all:') or t.startswith('readonly ({ all'):
        return 'condition', None
    if 'SceneEdit' in t: return 'command (COMMAND / COMMAND LIST)', None
    if t.startswith('Record<') or t.startswith('Readonly<Record<') or '[key: string]' in t or '[x: string]' in t:
        return 'map (MAP)', None
    if t.startswith('{') or t.startswith('Pick<') or t.startswith('(Pick<') or re.fullmatch(r'[A-Z][A-Za-z]*(<[^>]*>)?', t):
        return 'object (OBJECT) or named record', None
    if t.startswith('readonly {') or t.endswith('[]') or t.startswith('readonly ('):
        # Fixed-length rows are a LIST of TUPLE (one item table per position).
        if re.search(r'readonly \(readonly \[|\[number, number, number\]\[\]|Vector3\[\]', t):
            return 'tuple LIST (TUPLE)', None
        if re.search(r'\(readonly number\[\]\)\[\]', t):
            return 'json + check', 'list of variable-length number lists'
        return 'object LIST', None
    if '${number}' in t: return 'json + check', 'string pattern with an index'
    if ' | ' in t: return 'json + check', 'union of JSON types'
    return 'json + check', 'unclassified'

rows, kinds, reasons = [], Counter(), Counter()
for f in inv['fields']:
    best = None
    for t in f['types']:
        k, why = classify(t)
        best = (k, why) if best is None or (best[1] and not why) else best
    kinds[best[0]] += 1
    if best[1]: reasons[best[1]] += 1
    rows.append({'op': f['op'], 'field': f['field'], 'types': f['types'], 'mapsTo': best[0], **({'reason': best[1]} if best[1] else {})})
summary = {'operations': len(inv['operations']), 'fields': len(rows), 'mapsTo': dict(kinds.most_common()),
           'checkHookReasons': dict(reasons.most_common()),
           'declarative': sum(v for k, v in kinds.items() if k != 'json + check')}
OUT.mkdir(parents=True, exist_ok=True)
json.dump({'summary': summary, 'fields': rows}, open(OUT / 'decl-inventory.json', 'w'), indent=1)
print(json.dumps(summary, indent=1))
for r in rows:
    if r.get('reason') in ('unclassified', 'union of JSON types'): print(r['op'], r['field'], r['types'][0][:90])
