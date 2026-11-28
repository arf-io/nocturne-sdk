"""Coverage of the old engine's command contract by the catalog vocabulary.

Walks docs/current/command-inventory.json of the old tree (157 ops, every
field, nested ones included) and reports, per op and field, whether the
vocabulary accepts it and what it drives. Support is read from the running
vocabulary, never from a list kept here: `catalog_run --coverage` reports
each old op's route (catalog: translated by the vocabulary; scene: the
scene's own value-layer op, which already takes the old JSON; unsupported)
and the field paths its implementation accepts, and `--help-doc` gives the
scene ops' field tables. A nested field is supported when its path is
listed, when its top-level field is listed with ".*", or, for a scene op,
when the scene op's field tree has the path or reaches one of the scene's
expression, condition, command or JSON fields on the way (validated whole
by the scene's own languages, measured by decl_parity.py).

Then it probes the runner: every field reported unsupported is sent in a
command of its op, and the rejection must name the field (or the op, for an
op the vocabulary does not implement). Writes build-parity/catalog-coverage.json
and the coverage table in docs/parity/CATALOG.md (between the markers).
"""
import json, os, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))
from paths import OLD_SDK, OUT, REPO
RUNNER = Path(os.environ.get('CATALOG_RUN', REPO / 'build-catalog' / 'catalog_run'))
DOC = REPO / 'docs' / 'parity' / 'CATALOG.md'
WHOLE = {'expression', 'condition', 'command', 'json'}

# Scene ops whose table takes an old field but whose meaning differs: the
# old binding names an old object by family and id, the scene's an element;
# the scene rejects an old-shaped binding ("Invalid value binding"), so the
# field is not counted as supported.
NOT_THE_SAME = {('define', 'binding'): 'old bindings name old objects by family and id',
                ('bind', 'binding'): 'old bindings name old objects by family and id',
                ('style-rule', 'selector'): 'old selectors name old families and ids; the scene requires an op (rejected)',
                ('style-rule', 'style'): 'old style members are old object fields'}

def scene_accepts(table, path):
    """Whether the scene op's field tree has this dotted path, or reaches a
    field whose whole subtree is the scene's own expression, condition,
    command or JSON language on the way."""
    fields = table
    for part in path.replace('[]', '').split('.'):
        f = next((x for x in fields if x['name'] == part), None)
        if f is None: return False
        if f['type'] in WHOLE: return True
        fields = f.get('fields') or []
    return True

def probe_value(types):
    t = ' '.join(types)
    if t.startswith('boolean'): return False
    if t.startswith('number') or t.startswith('0') or t.startswith('1'): return 0
    if t.startswith('string') or t.startswith('"'): return ''
    if 'Vector3' in t or '[number, number, number]' in t: return [0, 0, 0]
    if '[]' in t: return []
    return {}

def main():
    inv = json.load(open(OLD_SDK / 'docs/current/command-inventory.json'))
    OUT.mkdir(parents=True, exist_ok=True)
    cov_path, help_path, empty = OUT / 'catalog-coverage-raw.json', OUT / 'catalog-help.json', OUT / 'catalog-empty.json'
    empty.write_text('[]')
    subprocess.run([RUNNER, empty, '--coverage', cov_path, '--help-doc', help_path], check=True)
    routes = {o['op']: o for o in json.load(open(cov_path))}
    scene_ops = {o['op']: o for o in json.load(open(help_path))['operations']}
    fields = {}
    for f in inv['fields']:
        fields.setdefault(f['op'], []).append(f)
    report, probes = [], []
    for op in inv['operations']:
        r = routes[op]
        rows = []
        for f in fields.get(op, []):
            name, top = f['field'], f['field'].split('.')[0]
            if r['route'] == 'catalog':
                listed = set(r['supported']) - set(r.get('fixed', '').split())
                ok = name in listed or (top + '.*') in listed
                drives = r['drives'] if ok else ''
                if not ok and top in r.get('fixed', '').split():
                    drives = 'fixed: accepted only at the value the example art draws'
            elif r['route'] == 'scene':
                ok = scene_accepts(scene_ops[op]['fields'], name) and (op, top) not in NOT_THE_SAME
                drives = f'scene op {op}' if ok else ''
            else:
                ok, drives = False, ''
            rows.append({'field': name, 'supported': ok, 'drives': drives})
            if not ok and '.' not in name and not drives.startswith('fixed'):
                command = {'op': op, name: probe_value(f['types'])}
                if (op, name) in NOT_THE_SAME and op != 'style-rule':
                    command = {'op': op, 'path': '/bound' if op == 'bind' else '/probe', name: {'family': 'widget', 'id': 1, 'field': 'value'}}
                elif (op, name) in NOT_THE_SAME:
                    selector = {'op': 'label'} if name == 'style' else {'id': 1}
                    command = {'op': op, 'id': 1, 'selector': selector, 'style': {'alpha': .9}}
                if name != 'id' and any(x['field'] == 'id' for x in fields[op]): command['id'] = 1
                probes.append((op, name, r['route'], command))
        report.append({'op': op, 'route': r['route'], 'drives': r['drives'], 'fields': rows,
                       'supportedFields': sum(x['supported'] for x in rows), 'totalFields': len(rows)})
    # Every unsupported field must be rejected, naming it.
    setup = [{'op': 'define', 'path': '/bound', 'value': 0}, {'op': 'widget', 'id': 1}]
    lines = '\n'.join(json.dumps(c) for c in setup + [c for _, _, _, c in probes]) + '\n'
    out = subprocess.run([RUNNER, empty, '--probe'], input=lines, capture_output=True, text=True, check=True).stdout.splitlines()[len(setup):]
    if len(out) != len(probes):
        raise RuntimeError(f"Expected {len(probes)} probe responses, received {len(out)}")
    named = failed = 0
    for (op, name, route, command), answer in zip(probes, out):
        good = answer.startswith('error') and (f'.{name}:' in answer or f'.{name}.' in answer or f'old op {op} not supported' in answer)
        named += good
        if not good:
            failed += 1
            print('probe not rejected by name:', json.dumps(command), '->', answer)
    ops_full = sum(1 for o in report if o['supportedFields'] == o['totalFields'] and o['route'] != 'unsupported')
    ops_any = sum(1 for o in report if o['route'] != 'unsupported')
    total = sum(o['totalFields'] for o in report); supported = sum(o['supportedFields'] for o in report)
    fixed = sum(1 for o in report for x in o['fields'] if x['drives'].startswith('fixed'))
    summary = {'ops': len(report), 'opsAccepted': ops_any, 'opsFullyCovered': ops_full,
               'fields': total, 'fieldsSupported': supported, 'fieldsFixedValue': fixed,
               'unsupportedProbes': len(probes), 'unsupportedRejectedByName': named}
    json.dump({'summary': summary, 'ops': report}, open(OUT / 'catalog-coverage.json', 'w'), indent=1)
    print(json.dumps(summary))
    table = ['| Op | Route | Fields accepted | Drives |', '|---|---|---|---|']
    for o in report:
        table.append(f"| `{o['op']}` | {o['route']} | {o['supportedFields']}/{o['totalFields']} | {o['drives'] or '-'} |")
    block = (f"<!-- coverage:begin -->\n{ops_any} of {len(report)} ops accepted ({ops_full} with every field); "
             f"{supported} of {total} fields supported, {fixed} more accepted only at the value the example art draws. {named} of {len(probes)} unsupported top-level fields "
             f"probed are rejected with an error naming them.\n\n" + '\n'.join(table) + '\n<!-- coverage:end -->')
    text = DOC.read_text() if DOC.exists() else '# CATALOG\n\n<!-- coverage:begin -->\n<!-- coverage:end -->\n'
    head, rest = text.split('<!-- coverage:begin -->', 1)
    DOC.write_text(head + block + rest.split('<!-- coverage:end -->', 1)[1])
    return 1 if failed else 0

if __name__ == '__main__':
    sys.exit(main())
