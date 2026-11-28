#!/bin/sh
# Compare the Rust original_look example with the C examples cell for cell.
#
#   NOCTURNE_SDK_PREFIX=/path/to/install examples/original_look_parity.sh
#
# Builds examples/widget-sheet and examples/model-view against the installed
# SDK, dumps rule, progress, digits and donut in both states and the model
# view, and diffs every dump with the Rust example's.
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
sdk=$(cd "$here/../.." && pwd)
prefix=${NOCTURNE_SDK_PREFIX:?set NOCTURNE_SDK_PREFIX}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
for example in widget-sheet model-view; do
    cmake -S "$sdk/examples/$example" -B "$work/$example" -DCMAKE_PREFIX_PATH="$prefix" >/dev/null
    cmake --build "$work/$example" >/dev/null
done
cargo build --quiet --manifest-path "$here/Cargo.toml" --features spatial --example original_look
rust="$here/target/debug/examples/original_look"
status=0
for kind in rule progress digits donut; do
    for state in default active; do
        "$work/widget-sheet/widget_sheet" "$kind" "$state" --dump "$work/c.tsv"
        "$rust" "$kind" "$state" --dump "$work/rust.tsv"
        if cmp -s "$work/c.tsv" "$work/rust.tsv"; then
            echo "$kind $state: $(wc -l < "$work/c.tsv" | tr -d ' ') cells identical"
        else
            echo "$kind $state: DIFFERENT ($(diff "$work/c.tsv" "$work/rust.tsv" | grep -c '^<') cells)"
            status=1
        fi
    done
done
"$rust" model --print-obj > "$work/cube.obj"
for time in 0 700; do
    "$work/model-view/model_view" "$work/cube.obj" --size 80x32 --time "$time" --dump "$work/c.tsv" >/dev/null
    "$rust" model --time "$time" --dump "$work/rust.tsv"
    if cmp -s "$work/c.tsv" "$work/rust.tsv"; then
        echo "model $time ms: $(wc -l < "$work/c.tsv" | tr -d ' ') cells identical"
    else
        echo "model $time ms: DIFFERENT ($(diff "$work/c.tsv" "$work/rust.tsv" | grep -c '^<') cells)"
        status=1
    fi
done
exit $status
