#!/usr/bin/env python3
"""The SDK's version: where it is written, raising it, and checking a release.

    python3 tools/release.py version            print the version
    python3 tools/release.py check              every place agrees, and none is missing from the list
    python3 tools/release.py bump [patch|minor] raise the version everywhere it is written
    python3 tools/release.py increased          fail unless the version is above the newest release tag
    python3 tools/release.py tags               print the two tags a release of this version gets

The version is MAJOR.MINOR.PATCH, written once in CMakeLists.txt and repeated
in the language packages, their lock files, the documentation and the code
the Workshop generates. PLACES names every file that repeats it and the
pattern it appears in there; `check` fails when a place disagrees and when
the version turns up in a file that is not listed, so a new place cannot be
forgotten. A release of version V is the commit on main tagged Nocturne-vV;
the Go module is tagged bindings/go/vV on the same commit.

A patch is the default rise. A minor rise also moves the MAJOR.MINOR that
`find_package(Nocturne ...)` names, because the CMake package accepts the
same minor version only. A major rise changes the Go module path and the
ABI: that is a migration made by hand, and this tool refuses it.
"""
import argparse
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VERSION = r'(\d+\.\d+\.\d+)'
TAG = 'Nocturne-v'
GO_TAG = 'bindings/go/v'

# file, then the patterns in it that hold the version (one group each).
PLACES = [
    ('CMakeLists.txt', [r'^project\(Nocturne VERSION ' + VERSION + r' ']),
    ('README.md', [r'Version ' + VERSION + r' uses native ABI']),
    ('apps/players/go/go.mod', [r'bindings/go/v\d+ v' + VERSION + r'$']),
    ('apps/players/rust/Cargo.lock', [r'name = "nocturne"\nversion = "' + VERSION + r'"']),
    ('apps/studio/codegen.c', [r'nocturne-' + VERSION, r'bindings/go/v\d+ v' + VERSION, r'version = \\\"=' + VERSION,
                              r'nocturne-sdk==' + VERSION, r'@arf-io/nocturne-sdk\\\": \\\"' + VERSION]),
    ('apps/studio/test/run.py', [r'nocturne-' + VERSION + r"'"]),
    ('bindings/go/README.md', [r'Go ' + VERSION + r' uses the module path', r'nocturne-config@v' + VERSION]),
    ('bindings/python/README.md', [r'Build the ' + VERSION + r' wheel']),
    ('bindings/python/pyproject.toml', [r'^version = "' + VERSION + r'"']),
    ('bindings/rust/Cargo.toml', [r'\A\[package\]\nname = "nocturne"\nversion = "' + VERSION + r'"']),
    ('bindings/rust/Cargo.lock', [r'name = "nocturne"\nversion = "' + VERSION + r'"']),
    ('bindings/typescript/package.json', [r'\A\{\n  "name": "@arf-io/nocturne-sdk",\n  "version": "' + VERSION + r'"']),
    ('bindings/typescript/package-lock.json', [r'"name": "@arf-io/nocturne-sdk",\n\s+"version": "' + VERSION + r'"']),
    ('docs/BINDINGS.md', [r'use version `' + VERSION + r'`', r'at `v' + VERSION + r'`']),
    ('docs/QUICKSTART.md', [r'nocturne-sdk-' + VERSION + r'-']),
    ('docs/RELEASES.md', [r'nocturne-sdk-' + VERSION + r'-']),
    ('gallery/test/export.test.mjs', [r'nocturne-config@v' + VERSION, r"'nocturne-" + VERSION + r"'"]),
    ('gallery/web/codegen-go.mjs', [r'bindings/go/v\d+ v' + VERSION + r'$', r'nocturne-config@v' + VERSION]),
    ('gallery/web/codegen-python.mjs', [r'Nocturne ' + VERSION + r' Python wheel', r'nocturne_sdk-' + VERSION + r'-']),
    ('gallery/web/codegen-rust.mjs', [r'version = "=' + VERSION + r'"', r'nocturne-' + VERSION + r'[".]']),
    ('skills/nocturne-hosts/references/bindings.md', [r'Every package is version ' + VERSION + r' and expects']),
    ('tests/consumer/windows_attached_console/README.md', [r'nocturne-sdk-' + VERSION + r'-']),
]

# Lines that name a version as history, not as the version of this tree.
HISTORY = [('docs/BINDINGS.md', '## Moving to 2.0.0'),
           ('tests/consumer/camera_flight_golden.c', '* Nocturne-v2.0.2 (commit a96e0d8d); rebuilt that way against a later SDK')]

# Files that are built, generated or third-party: the version found in them is not a place to keep.
# The design documents speak of versions past and to come; they are not part of a release.
SKIPPED = ('docs/design/', 'bindings/typescript/dist/', 'bindings/go/raw_api.inc', 'bindings/typescript/native/raw_api.inc')


def read(path):
    with open(os.path.join(ROOT, path), encoding='utf-8') as f:
        return f.read()


def current():
    found = re.search(PLACES[0][1][0], read('CMakeLists.txt'), re.M)
    if not found:
        sys.exit('release: CMakeLists.txt does not name the version')
    return found.group(1)


def parts(version):
    return tuple(int(n) for n in version.split('.'))


def git(*args, needed=True):
    """git's output, or None when this is not a checkout and the caller can do without."""
    try:
        done = subprocess.run(['git', '-C', ROOT] + list(args), capture_output=True, text=True)
    except OSError:
        done = None
    if done is None or done.returncode:
        if not needed:
            return None
        sys.exit(f'release: git {" ".join(args[:3])} failed: {done.stderr.strip() if done else "git is not installed"}')
    return done.stdout


def occurrences(path, text):
    """Every (start, end) of a version held by one of the file's patterns."""
    spans = []
    for path_listed, patterns in PLACES:
        if path_listed != path:
            continue
        for pattern in patterns:
            matches = list(re.finditer(pattern, text, re.M))
            if not matches:
                sys.exit(f'release: {path} no longer holds the version where expected: {pattern}')
            spans += [m.span(1) for m in matches]
    return sorted(set(spans))


def check():
    version, problems = current(), []
    listed = {path for path, _ in PLACES}
    for path in sorted(listed):
        text = read(path)
        for start, end in occurrences(path, text):
            if text[start:end] != version:
                line = text.count('\n', 0, start) + 1
                problems.append(f'{path}:{line}: says {text[start:end]}, the version is {version}')
    # The version anywhere else in the tree is a place this tool does not know.
    listing = git('ls-files', '-z', needed=False)
    if listing is None:
        # An unpacked archive has no list of its files: the listed places are all that can be checked.
        if problems:
            sys.exit('release: the version is not consistent:\n  ' + '\n  '.join(problems))
        print(f'release: {version} in {len(listed)} files (not a checkout: the rest of the tree was not searched)')
        return
    tracked = listing.split('\0')
    bare = re.compile(r'(?<![\d.])' + re.escape(version) + r'(?![\d.])')
    for path in tracked:
        if not path or path.startswith(SKIPPED) or path == 'tools/release.py':
            continue
        try:
            text = read(path)
        except (UnicodeDecodeError, OSError):
            continue
        if version not in text:
            continue
        known = occurrences(path, text) if path in listed else []
        for found in bare.finditer(text):
            if any(start <= found.start() and found.end() <= end for start, end in known):
                continue
            line_start = text.rfind('\n', 0, found.start()) + 1
            line = text[line_start:text.find('\n', found.start())]
            if (path, line.strip()) in HISTORY:
                continue
            if path.endswith(('Cargo.lock', 'package-lock.json')):
                continue        # another package that happens to share the number
            number = text.count('\n', 0, found.start()) + 1
            problems.append(f'{path}:{number}: holds {version} and is not listed in tools/release.py: {line.strip()[:90]}')
    if problems:
        sys.exit('release: the version is not consistent:\n  ' + '\n  '.join(problems))
    print(f'release: {version} in {len(listed)} files, nowhere else')


def bump(kind):
    old = current()
    major, minor, patch = parts(old)
    if kind == 'major':
        sys.exit('release: a major version changes the Go module path and the ABI; make that change by hand')
    new = f'{major}.{minor + 1}.0' if kind == 'minor' else f'{major}.{minor}.{patch + 1}'
    for path, _ in PLACES:
        text = read(path)
        for start, end in reversed(occurrences(path, text)):
            text = text[:start] + new + text[end:]
        with open(os.path.join(ROOT, path), 'w', encoding='utf-8') as f:
            f.write(text)
    changed = len(PLACES)
    if kind == 'minor':
        # find_package(Nocturne MAJOR.MINOR ...) accepts that minor version only, and so does the
        # find_dependency in a package file that asks for the SDK.
        package = re.compile(r'(find_(?:package|dependency)\(Nocturne )' + re.escape(f'{major}.{minor}') + r'(?![\d.])')
        for path in git('grep', '-l', '-I', '-e', f'find_package(Nocturne {major}.{minor}',
                        '-e', f'find_dependency(Nocturne {major}.{minor}').split('\n'):
            if not path or path.startswith(SKIPPED):
                continue
            text = read(path)
            moved = package.sub(lambda m: m.group(1) + f'{major}.{minor + 1}', text)
            if moved != text:
                with open(os.path.join(ROOT, path), 'w', encoding='utf-8') as f:
                    f.write(moved)
                changed += 1
    print(f'release: {old} -> {new} in {changed} files')
    print('release: rebuild what is built from these (the TypeScript package, lock files of consumers) and run the tests')


def newest_release():
    """The highest version among the release tags, or None."""
    versions = []
    for tag in git('tag', '--list', TAG + '*').split('\n'):
        found = re.fullmatch(re.escape(TAG) + VERSION, tag.strip())
        if found:
            versions.append(parts(found.group(1)))
    return max(versions) if versions else None


def increased():
    version, newest = current(), newest_release()
    if newest is None:
        print(f'release: {version}, and no release tag yet')
        return
    shown = '.'.join(str(n) for n in newest)
    if parts(version) == newest and git('rev-parse', TAG + shown + '^{commit}').strip() == git('rev-parse', 'HEAD').strip():
        print(f'release: this commit is the release {shown}')
        return
    if parts(version) <= newest:
        sys.exit(f'release: the version is {version} and {TAG}{shown} is already released; '
                 f'raise it with: python3 tools/release.py bump')
    print(f'release: {version} is above the newest release, {shown}')


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('command', choices=['version', 'check', 'bump', 'increased', 'tags'])
    parser.add_argument('kind', nargs='?', default='patch', choices=['patch', 'minor', 'major'])
    args = parser.parse_args()
    if args.command == 'version':
        print(current())
    elif args.command == 'check':
        check()
    elif args.command == 'bump':
        bump(args.kind)
        check()
    elif args.command == 'increased':
        increased()
    else:
        print(TAG + current())
        print(GO_TAG + current())


if __name__ == '__main__':
    main()
