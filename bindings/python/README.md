# Nocturne for Python

Build the 2.0.0 wheel using an installed Nocturne 2.x C SDK, CMake and a C compiler.
Set `NOCTURNE_SDK_PREFIX` to the SDK prefix. The wheel embeds selected
native archives and generates its CFFI declarations from their installed
public headers (ABI version 2). An empty `NOCTURNE_PYTHON_COMPONENTS`
selects the core. Select optional components with a comma-separated list
of `posix_host`, `graph`, `spatial`, and `simulation`. Simulation also
selects spatial. On Windows, build from an x64 Visual Studio developer
shell with the Windows SDK available and use a C SDK built for the same
toolchain. Select `graph,spatial,simulation` for the portable optional
modules.

```sh
export NOCTURNE_SDK_PREFIX=/path/to/nocturne-install
export NOCTURNE_PYTHON_COMPONENTS=graph,spatial,simulation
python -m venv .venv && . .venv/bin/activate
python -m pip wheel ./bindings/python --no-deps --wheel-dir ./wheels
python -m pip install ./wheels/nocturne_sdk-*.whl
```

Install the generated platform wheel into your Python environment.
The wheel includes the SDK's MIT license and the Unicode license for the
tables embedded in its native extension.

Run the tests against the installed wheel. Set `NOCTURNE_SDK_PREFIX` too
and the raw inventory test checks that every function, type, enumerator and
macro of the installed headers is reachable through `nocturne.raw`.

```sh
python -m unittest discover -s bindings/python/tests
```

Run `python bindings/python/examples/signal_meter.py` and enter `+` or `-`
to change the level, or `q` to quit. The example uses the same installed
package as any other application.
`python bindings/python/examples/original_look.py` draws the stock widgets
with the original Nocturne look (a progress meter, the hued rule, segment
digits, a donut) and a model view of an OBJ string; see its docstring for
the kinds, `--dump PATH` and `--obj FILE`. Its dumps and the Signal frames
equal the C examples cell for cell:

```sh
python bindings/python/tests/compare_with_c.py --widget-sheet build/widget_sheet \
    --model-view build/model_view --signal build/nocturne_signal
```

`nocturne.available_components()` reports the native components linked into
the wheel. `nocturne.raw` exposes their native CFFI types and functions;
floating macros such as `NT_DATA_NUMBER_LIMIT` are module attributes of
`nocturne.raw`.

## Core wrappers

Use `Text` as a context manager for owned, counted UTF-8. Its cluster spans
use native byte offsets. The text value can contain embedded zero bytes.

Use `Tree` as a context manager for an owned native tree. Mount a
`Component` beneath an ordinary layout or as the root. Supply a clock
to `tick`, publish an explicit frame size, and dispatch normalized `Input`
values. `DispatchError.delivery` describes an admitted event through any
callback failure. A `Frame` checks that its native publication is still
current. Reading a cell copies only the requested grapheme. The `Text`
and `Tree` objects serialize their own native operations. Mount and update
the stock label with `mount_label` and `set_label`; mount configurable boxes
with `mount_box`. For controls without a typed wrapper, `mount_native` and
`call_native` scope access to native operations under the same tree lock and
retain the native component in the Python tree.

Callback contexts expire when their callback returns. Python exceptions
from callbacks arrive in `CallError` after the native call. A focus
notification can fail after focus has committed, so the error carries
the Python cause and an empty native result. Closing the tree disposes
its mounted components and reports any failure from teardown.

## Typed wrappers

Each capability is a submodule, imported on use. Options are frozen
dataclasses that mirror the C records; colors are `(r, g, b, a)` tuples or
`0xRRGGBB`, styles are `(foreground, background)` pairs, and vectors are
tuples. The `Tree` methods `mount_*` return a `Node`, `set_*` replace every
option and the getters read state back.

| Module | What it wraps |
| --- | --- |
| `skin` | glyph, ramp, pattern, border glyphs and control marks; `ControlStyle` |
| `controls` | progress, scrollbar, cursor, wait, rule, panel (with a background shade), button, item, checkbox, list, radio and select |
| `paint`, `shade`, `mix` | paint hooks (glyph, fill, before, after, replace, cadence, blend) with Python callbacks, per-cell shades, mix and flatten rules |
| `surface` | owned `OffscreenFrame`, `Surface` views with `SurfaceTap`, `Tree.set_post_process` |
| `plot` | charts and digits, with ink, turn and cell-face callbacks |
| `canvas`, `blend` | canvas, sampler options, depth plane and fragments, composite options |
| `spatial` | transforms, cameras, projection, owned `Mesh` (colors, OBJ options), lines, points, light, `rasterize`, mounted model view and hit |
| `scene` | `Scene`: JSON commands, advance, render, dispatch, info, snapshot, Python ops and named callbacks, resources |
| `strict_json` | strict bounded reader and writer |
| `text_effect`, `window`, `status`, `prompt`, `editor` | text transitions, window chrome and the modal stack, status areas, the prompt, the editor and its stock key map |
| `particle`, `deposit`, `cell_layer` | emitters with stepped programs, the deposit store, cell layers |
| `camera`, `backdrop`, `graph3d`, `simulation_view` | camera rigs, backdrop field layers, 3D graph layout, the simulation scene |
| `assets`, `material`, `numeric`, `color` | palettes, TheDraw and outline fonts, cell art, materials, deterministic math, color conversion |

Python callbacks run synchronously inside the native call. Their records are
plain mutable values (change a field to change what is drawn), failures
arrive as `CallError` carrying each `CallbackFailure`, and the objects the
native side borrows are kept by the tree until the node is removed, its
options are set again or the tree closes. An owned `Mesh` or `Editor` that a
mounted node borrows refuses to close until then. Buffers a callback hands to
C (a replacement glyph) are kept until the outermost native call returns.

A wheel built without `spatial` or `simulation` still imports; the modules
that need them raise `ImportError` on import and their tests skip.
