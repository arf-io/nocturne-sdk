# Stage Sheet

Stage Sheet mounts the 14 nocturne-tui-sdk stage component kinds (text,
box, rule, button, item, cursor, progress, bars, pie, donut, scatter, line,
digits, edge) and the old layout areas from stock SDK components: label,
panel, rule, item, cursor, wait, progress, plot and digits. It takes the old
node fields and renders one frame.

![Old stage components beside Stage Sheet](../../docs/gallery/parity/stage.png)

```sh
cmake -S examples/stage-sheet -B build-stage -DCMAKE_PREFIX_PATH=/path/to/nocturne-install
cmake --build build-stage
./build-stage/stage_sheet kind=progress x=8 y=5 width=37 height=3 style=1 value=910 fromValue=120 \
    changedMs=50 durationMs=1300 colorAnimation=1 --time 470
./build-stage/stage_sheet --nodes nodes.txt --size 144x48 --time 1200 --dump cells.tsv
```

Node keys are the old `source-stage-component` fields; `--nodes` reads one
node per line. Lines can also mirror the old `area`, `status` and
`material` commands, the source-stage scene (`kind=scene`), the
environment sky, the header bar, the prompt and wait indicators, so a whole
old screen is drawn by the SDK. The source comment in `main.c` lists every
key and option.

The build compiles two shared art sources from other examples: the old
pattern material (`examples/asset-lab/source_pattern.c`) and the old
environment skies (`examples/camera-sky`). It needs the SDK's `spatial`
component for `nt_backdrop_mount`.

The look comes from component options and skins, and from paint hooks
that carry the old formulas: per-glyph hue animation, reveal, the cursor
pulse, and the old cell compositing rule through `NtPaintHook.blend`.
Tweened values are sampled with `nt_tween_sample` on the tree clock and set
on the components before each tick.

Every enumerated case and both atlas screens match the old engine cell for
cell; see [docs/parity/STAGE.md](../../docs/parity/STAGE.md).
