# catalog: the old engine's command vocabulary over NtScene

This directory replays the old engine's JSON commands (the nocturne-tui-sdk
1.0 contract: `docs/current/Commands.md`, `command-inventory.json`,
`command-help.json` of that tree) on an `NtScene`. It is a consumer of the
installed SDK, like the examples: nothing here is compiled into or
installed with the SDK, and the SDK gains no named look from it. The art
(formulas, palettes, glyph sets) stays in `examples/`, reached through the
named callbacks of `examples/scene-json/streams/` or by compiling an
example's sources where they are.

## Layout

| Path | What |
|---|---|
| `vocabulary/old_tables.inc` | Generated: one field table per old op (157), with the old field names, types, choices, defaults and descriptions. `vocabulary/generate.py` writes it. |
| `vocabulary/vocabulary.c` | The registry: every old op registered under its old name; records; the shell; coverage. |
| `vocabulary/world.c` | Family-free ops: `resize`, `environment`, `camera`, and `emitter`, `field` and the seven weather style ops (drawn through the weather stream's formulas, checked against `studies.inc`, which `vocabulary/studies.py` generates from the old Gallery studies). |
| `scenes/` | The old command sequences as Gallery documents (`tools/parity/catalog_documents.py`). |
| `vocabulary/glue/<family>.c` | Ops whose art lives in one example family (core, window, weather, sky, float); compiled inside that family. |
| `vocabulary/all.c`, `catalog.h` | What a host calls: scene options of the old clock, registration, one old command, the screen size. |
| `runner.c` | `catalog_run`, the replay runner. |
| `cmake/` | Family compilation with per-family symbol prefixes, so all families link into one program. |

## How the vocabulary works

- **Every old op exists.** `catalog_register` registers all 157 ops. The
  value layer the scene already takes in the old JSON (`define`, `set`,
  `bind`, `trigger`, `schedule`, `batch`, `emit-intent`, `style-rule` and
  their removals) stays the scene's own. Stock ops whose names the old
  contract reuses (`prompt`, `window`, `material`, `mesh`, `model-view`,
  `cell-art`, `reset`) are kept as `sdk.<name>`.
- **Nothing is ignored.** An op no glue implements fails with
  `old op <name> not supported by the catalog vocabulary`. A field its
  implementation does not list fails with `<op>.<field>: old field not
  supported by the catalog vocabulary`; so does a member of a JSON field
  (`catalog_members`). Unknown fields fail as `Unknown field`, as the old
  engine's `ALLOW` lists do.
- **Records.** An old object (widget 1, the environment) is a record
  element `old.<op>-<id>` (`old.<op>` for singletons) of op
  `catalog.<op>`, holding the old fields merged over every command for it.
  Partial updates mean what they meant in the old engine, and rollback,
  snapshots and restore cover records like any element. Names every
  element reserves (`enabled`, `material`, ...) are stored as `old.<name>`.
  An implementation's `apply` reads records with `catalog_record` and
  writes the scene's element ops (`catalog_put`, `catalog_run`).
- **The shell** is the old default world, made on the first old command:
  `shell.screen` (panel), `shell.layers`, `shell.world` (a layer view with
  the weather stream's environment and default starfield under the old
  camera), `shell.content` (widgets and other screen content),
  `shell.chrome` (prompt and header) and `shell.records`. It is emitted
  again from the `resize`, `environment` and `camera` records.
- **Host ops.** The old `time` op is the host's advance: `catalog_command`
  turns it into `nt_scene_advance`.

## Adding an op

1. Find the op in the old engine's `native/src/commands.c`: its `ALLOW`
   list, ranges and defaults are the validation to reproduce.
2. Write a `CatalogOp` in the glue of the family whose art it needs (or in
   a family-free file): `supported` lists the field paths it accepts
   (`"x y cursor.shape"`, or `"cursor.*"` for a whole JSON field it checks
   itself), `drives` names the scene ops and SDK functions it drives,
   `check` the old validation, `apply` the translation, `realize` a record
   element's own mount when the record draws itself, and `fixed` the
   supported fields the example art accepts only at the value it was made
   for (checked by the op, counted apart in coverage).
3. `catalog_implement(scene, &op)` from the family's `catalog_register_<family>`.
4. Run `tools/parity/catalog_coverage.py`, then the parity proof.

## Running the proofs

```sh
cmake -S . -B build && cmake --build build -j8 && cmake --install build --prefix "$PWD/install"
cmake -S catalog -B build-catalog -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-catalog -j8
export NOCTURNE_TUI_SDK=/path/to/nocturne-tui-sdk
python3 tools/parity/catalog_coverage.py   # per op and field; build-parity/catalog-coverage.json
python3 tools/parity/catalog_parity.py     # replay and whole-frame comparison; build-parity/catalog-parity.json
python3 tools/parity/catalog_documents.py  # Gallery documents and manifest entries from the same sequences
```

`catalog_run FILE --time US --dump out.tsv` replays one sequence (an array
of old commands, or `{"seed", "timeUs", "commands", "actions"}`).
`catalog_run --probe` reads one command per line and prints `ok` or the error.
