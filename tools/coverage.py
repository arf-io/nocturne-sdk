#!/usr/bin/env python3
"""Line coverage of the SDK's sources under its own tests.

    python3 tools/coverage.py                      build, test, print the table
    python3 tools/coverage.py --min 70             fail if the total is below 70%
    python3 tools/coverage.py --min 70 --files src/sky.c src/weather.c
                                                   fail if any named file is below 70%
    python3 tools/coverage.py --since origin/main --min 70
                                                   fail if, in any src/ file, the lines changed since that
                                                   commit are covered by less than 70%

It configures a separate build directory (build-coverage) with clang's
source-based coverage, runs ctest there, merges the profiles and reads the
result with llvm-cov. It needs clang, llvm-profdata and llvm-cov (on macOS
they come with the command line tools and are found through xcrun).
Only files under src/ are counted: tests and examples are the measuring
instruments, not the measured code.
"""
import argparse
import glob
import json
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def tool(name):
    """llvm-profdata or llvm-cov: on PATH, versioned on PATH, or through xcrun."""
    found = shutil.which(name)
    if found:
        return [found]
    for version in range(25, 13, -1):
        found = shutil.which(f"{name}-{version}")
        if found:
            return [found]
    if shutil.which("xcrun") and subprocess.run(["xcrun", "--find", name], capture_output=True).returncode == 0:
        return ["xcrun", name]
    sys.exit(f"coverage: {name} not found (install LLVM, or the Xcode command line tools)")


def run(argv, **more):
    done = subprocess.run(argv, **more)
    if done.returncode:
        sys.exit(f"coverage: {' '.join(argv[:4])} ... exited {done.returncode}")
    return done


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--build", default=os.path.join(ROOT, "build-coverage"), help="build directory (build-coverage)")
    parser.add_argument("--min", type=float, default=None, help="lowest line coverage accepted, in percent")
    parser.add_argument("--files", nargs="*", default=None, help="check these src/ files instead of the total")
    parser.add_argument("--since", default=None, help="check every src/ file changed since this commit")
    parser.add_argument("--jobs", default=str(os.cpu_count() or 4))
    parser.add_argument("--keep", action="store_true", help="reuse the build directory's profiles instead of running the tests")
    args = parser.parse_args()

    profdata, cov = tool("llvm-profdata"), tool("llvm-cov")
    build, raw = args.build, os.path.join(args.build, "profiles")
    if not args.keep:
        flags = "-fprofile-instr-generate -fcoverage-mapping"
        # The linker flags reach every language the project enables, so the
        # C++ compiler (used by one header test) must be clang's too.
        compilers = ["-DCMAKE_C_COMPILER=clang"] + (["-DCMAKE_CXX_COMPILER=clang++"] if shutil.which("clang++") else [])
        run(["cmake", "-S", ROOT, "-B", build, "-DCMAKE_BUILD_TYPE=Debug",
             f"-DCMAKE_C_FLAGS={flags}", f"-DCMAKE_EXE_LINKER_FLAGS={flags}"] + compilers, stdout=subprocess.DEVNULL)
        run(["cmake", "--build", build, "-j", args.jobs], stdout=subprocess.DEVNULL)
        shutil.rmtree(raw, ignore_errors=True)
        os.makedirs(raw)
        env = dict(os.environ, LLVM_PROFILE_FILE=os.path.join(raw, "%p-%m.profraw"))
        tests = subprocess.run(["ctest", "--test-dir", build, "-j", args.jobs, "--output-on-failure"], env=env,
                               capture_output=True, text=True)
        tail = [line for line in tests.stdout.splitlines() if "tests passed" in line or "Failed" in line]
        print("\n".join(tail))
        if tests.returncode:
            sys.stdout.write(tests.stdout[-4000:])
            sys.exit("coverage: the tests failed, so there is nothing to measure")

    profiles = glob.glob(os.path.join(raw, "*.profraw"))
    if not profiles:
        sys.exit("coverage: no profiles were written")
    merged = os.path.join(build, "coverage.profdata")
    listing = os.path.join(build, "profiles.txt")
    with open(listing, "w") as out:
        out.write("\n".join(profiles) + "\n")
    run(profdata + ["merge", "-sparse", "-f", listing, "-o", merged])

    listed = json.loads(run(["ctest", "--test-dir", build, "--show-only=json-v1"], capture_output=True, text=True).stdout)
    programs = sorted({test["command"][0] for test in listed.get("tests", [])
                       if test.get("command") and os.path.isfile(test["command"][0])
                       and os.path.realpath(test["command"][0]).startswith(os.path.realpath(build))})
    if not programs:
        sys.exit("coverage: ctest lists no test programs in the build directory")
    objects = [programs[0]] + [part for program in programs[1:] for part in ("-object", program)]
    exported = run(cov + ["export", "-format=lcov", f"-instr-profile={merged}"] + objects, capture_output=True, text=True)

    # lcov: SF:<file>, then DA:<line>,<count> for every line that holds code.
    source = os.path.join(os.path.realpath(ROOT), "src") + os.sep
    lines, name = {}, None
    for record in exported.stdout.splitlines():
        if record.startswith("SF:"):
            path = os.path.realpath(record[3:])
            name = "src/" + path[len(source):] if path.startswith(source) else None
            if name:
                lines.setdefault(name, {})
        elif name and record.startswith("DA:"):
            number, count = record[3:].split(",")[:2]
            lines[name][int(number)] = max(lines[name].get(int(number), 0), int(count))
    lines = {name: hits for name, hits in lines.items() if hits}
    if not lines:
        sys.exit("coverage: no file under src/ was measured")

    def share(hits, only=None):
        chosen = [count for number, count in hits.items() if only is None or number in only]
        return sum(1 for count in chosen if count), len(chosen)

    def percent(pair):
        return 100.0 * pair[0] / pair[1] if pair[1] else 100.0

    totals = {name: share(hits) for name, hits in lines.items()}
    for name in sorted(totals, key=lambda n: percent(totals[n])):
        print(f"{percent(totals[name]):6.1f}%  {totals[name][0]:6d} / {totals[name][1]:<6d}  {name}")
    covered, count = sum(t[0] for t in totals.values()), sum(t[1] for t in totals.values())
    print(f"{100.0 * covered / count:6.1f}%  {covered:6d} / {count:<6d}  total, {len(totals)} files under src/")

    if args.min is None:
        return
    failed = []
    if args.since:
        # The lines this change adds or alters, file by file.
        diff = run(["git", "-C", ROOT, "diff", "-U0", "--diff-filter=AM", args.since, "--", "src"],
                   capture_output=True, text=True).stdout
        changed, name = {}, None
        for record in diff.splitlines():
            if record.startswith("+++ "):
                name = record[6:] if record.startswith("+++ b/") else None
            elif name and record.startswith("@@"):
                added = record.split("+")[1].split(" ")[0]
                first, _, length = added.partition(",")
                changed.setdefault(name, set()).update(range(int(first), int(first) + int(length or 1)))
        print(f"\nlines changed since {args.since}:")
        all_covered = all_count = 0
        for name in sorted(changed):
            if not name.endswith((".c", ".h")):
                continue
            pair = share(lines.get(name, {}), changed[name])
            if not pair[1]:
                if name.endswith(".c") and name not in lines:
                    failed.append(f"{name}: no test reaches this file")
                continue
            print(f"{percent(pair):6.1f}%  {pair[0]:6d} / {pair[1]:<6d}  {name}")
            all_covered += pair[0]
            all_count += pair[1]
            if percent(pair) < args.min:
                failed.append(f"{name}: {percent(pair):.1f}% of its changed lines")
        if all_count:
            print(f"{100.0 * all_covered / all_count:6.1f}%  {all_covered:6d} / {all_count:<6d}  all changed lines")
        else:
            print("  none that hold code under src/")
    for given in args.files or []:
        name = os.path.relpath(os.path.realpath(given), os.path.realpath(ROOT))
        if name not in totals:
            failed.append(f"{name}: no test reaches this file")
        elif percent(totals[name]) < args.min:
            failed.append(f"{name}: {percent(totals[name]):.1f}%")
    if not args.since and not args.files and 100.0 * covered / count < args.min:
        failed.append(f"the total: {100.0 * covered / count:.1f}%")
    if failed:
        sys.exit("coverage: below {:g}%:\n  {}".format(args.min, "\n  ".join(failed)))
    print(f"coverage: at {args.min:g}% or more")


if __name__ == "__main__":
    main()
