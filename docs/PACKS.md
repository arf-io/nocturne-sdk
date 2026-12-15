# Component packs

A component pack is a named, versioned set of ready components: scene
fragments with their resources, their motion, their colours taken from a
page palette, and their interaction rules. A pack is JSON in the scene
vocabulary. The scene layer loads it and places any of its components by
name, with parameters, so every host can use a pack: a C program, each of
the four bindings, the Studio.

The packs that ship with Nocturne are in [`packs/`](../packs) and are
installed to `share/nocturne/packs`.
What every entry is made of, as a list and a tree, is in [PACK-CONTENTS.md](PACK-CONTENTS.md).

## Using a pack

```c
nt_scene_register_pack(scene, (NtByteView){pack_json, pack_length});
nt_scene_command(scene, json("{\"op\": \"place\", \"pack\": \"operations\", \"component\": \"cpu-gauge\","
                             " \"id\": \"cpu\", \"parent\": \"page\", \"palette\": \"tidal\","
                             " \"params\": {\"label\": \"CPU\"}}"));
```

- `nt_scene_register_pack(scene, bytes)` reads a pack and keeps a copy. A
  pack with the name of a registered pack replaces it. A pack is vocabulary,
  like an op or a callback: it is not part of the scene model, so snapshots
  never contain packs, `reset` and `restore` keep them, and a transaction
  that fails does not touch them. It returns `WRONG_PHASE` while a
  transaction is open and `INVALID_ARGUMENT`, with `nt_scene_error`
  explaining, for a document that is not a valid pack.
- `nt_scene_unregister_pack(scene, name)` forgets one. Elements placed from
  it stay: once placed they are ordinary elements.
- `{"op": "place", ...}` is a command op. It places one component in the
  same transaction as the commands around it, so a place that fails changes
  nothing.
- `nt_scene_expand(scene, request, writer)` writes what `place` would run,
  without running it (see [Expanding](#expanding)). The Studio places
  components this way, so it can edit every part afterwards.
- `nt_scene_help` lists the registered packs under `"packs"` (only when at
  least one is registered): each pack's name, title, version and
  description, and each component's name, title, description, size,
  parameters with their defaults and help, the element kinds it can be
  applied to, and whether it stands on its own.

### `place`

| Field | Type | Meaning |
|---|---|---|
| `pack` | string, required | The registered pack's name. |
| `component` | string, required | The component's name within the pack. |
| `id` | string, required | The id of the component's root element. Every other element and resource it makes gets an id that begins with this id and `-`. |
| `parent` | element | The element the root goes in; absent, it mounts at the tree root. |
| `target` | element | Apply the component to this existing element instead of making a new one (camera flights and other motion). |
| `palette` | choice | One of the eight page palettes (`<nocturne/page_palette.h>`): `velvet` (the default), `tidal`, `copper`, `pearl`, `ember`, `moss`, `dusk`, `frost`. |
| `params` | object | Values for the component's parameters; absent ones take their defaults. |

A place without `target` refuses an id that an element or a resource
already has, so a component cannot overwrite another by accident.

## In the Studio

`p`, or the packs button, opens the packs: every component of every pack,
filtered by typing, with what it is, what it applies to and its rules, and
the component itself running in the screen's palette. Enter places it at
the centre of the stage as a piece whose parts and rules are edited on the
desk like any other; with a backdrop, a layer view or a model view
selected, Enter flies that one with a camera flight instead, and Tab
places the flight on its own. Ctrl+S in the sheet saves the selected
piece as a component of your own pack, `my-components`, in the library
(`packs/my-components.json`): its colours written as palette roles and its
ids as `$id`, so it re-themes and places again like the shipped ones.
`nocturne-studio --check-packs` places every component in two palettes,
compares each with what the place op draws in the same screen, and applies
every flight to a backdrop, a layer view and a model view.

## The format, version 1

```json
{
  "format": "nocturne.pack.v1",
  "name": "operations",
  "title": "Operations",
  "version": "1.0.0",
  "description": "Gauges, charts, status areas and alerts for a screen that watches something.",
  "components": [
    {
      "name": "cpu-gauge",
      "title": "CPU gauge",
      "description": "A labelled bar that breathes between two loads.",
      "size": [30, 2],
      "params": {"label": {"default": "CPU", "help": "The word over the bar."}},
      "commands": [
        {"op": "box", "id": "$id", "kind": "column", "items": [{"growColumns": true}, {"growColumns": true}]},
        {"op": "label", "id": "$id-label", "parent": "$id", "text": "$(label)", "foreground": "$dim"},
        {"op": "progress", "id": "$id-bar", "parent": "$id", "maximum": 100,
         "value": {"expression": {"wave": {"shape": "sine", "periodUs": 6000000, "min": 30, "max": 70}}},
         "filled": {"foreground": "$a", "background": "$deep"}, "remaining": {"foreground": "$line", "background": "$deep"}}
      ],
      "rules": [],
      "preview": {"size": [34, 4], "atUs": 1500000}
    }
  ]
}
```

| Member | Required | Meaning |
|---|---|---|
| `format` | yes | `"nocturne.pack.v1"`. |
| `name` | yes | 1 to 63 of `a-z 0-9 -`; how `place` names the pack. |
| `title`, `description` | yes | What a person browsing packs reads. |
| `version` | yes | Text, such as `"1.0.0"`; a pack registered again under its name replaces the old one whatever the version. |
| `components` | yes | 1 to 1024 components with different names. |

A component:

| Member | Required | Meaning |
|---|---|---|
| `name` | yes | 1 to 63 of `a-z 0-9 -`, unique in the pack. |
| `title`, `description` | yes | What it is and what it does. |
| `size` | yes | `[columns, rows]`, 1 to 1000 each: the cells it is made for. The Studio gives the placed piece this size and previews it at this size. |
| `params` | no | Parameter name (1 to 63 of `a-z A-Z 0-9 -`) to `{"default": value, "help": text}`. The default is required and is any JSON value. |
| `commands` | one of these two | Scene commands: element and resource ops only. Exactly one is an element with `"id": "$id"`, the root, and it has no `parent`. Every other command has an id that begins `$id-`; an element among them names its parent (`$id` or another part). Resources come before what names them, as in any document. |
| `targets` | one of these two | Element op name to a fields object: what to merge into an existing element of that kind when the component is placed with `target`. Objects merge member by member; any other value replaces. |
| `rules` | no | Interaction rules (below). |
| `hidden` | no | Ids of element parts (`$id-...`) that are not made when the component is placed; a `show` rule makes them. |
| `preview` | no | `{"size": [columns, rows], "atUs": time}`: how to show it in a browser of packs (stock: its `size`, at 1.5 s). |

A component with both `commands` and `targets` stands on its own and can
also be applied: a camera flight is a starfield flying that flight, and the
same flight merged into a backdrop you already have.

### Tokens

Substitution is done on string values of the parsed document, never on keys
and never inside text, so a label reading "$identity" or "cost: $5" cannot
be changed by accident. A string that begins with `$` must be one of these;
anything else is refused when the pack is registered. Write `$$` to begin a
string with a literal `$`.

| String | Becomes |
|---|---|
| `"$id"`, `"$id-…"` | The placed id, then the rest: `"$id-bar"` placed as `cpu` is `"cpu-bar"`. |
| `"$ink"`, `"$deep"`, `"$raised"`, `"$line"`, `"$faint"`, `"$dim"`, `"$text"`, `"$bright"`, `"$a"` … `"$e"`, `"$good"`, `"$warn"`, `"$bad"` | That role of the chosen page palette, as `"#rrggbb"`. |
| `"$role/hh"`, such as `"$deep/c0"` | The role with two hex digits of alpha: `"#rrggbbc0"`. |
| `"$(name)"` | The parameter's value, whatever its type: `"$(value)"` with the value 62 is the number 62. |
| `"$$…"` | The same string with one `$` fewer. |

Colours written as page palette roles are what make a component re-theme:
the same component placed with `"palette": "ember"` draws in ember.

### Rules

A rule is what an element does when one of its events arrives. It has the
same shape as the Studio's rules:

| Member | Meaning |
|---|---|
| `when` | The event's name: `activated`, `checkbox-changed`, `selection-changed`, `input-effect` and the others an element raises (`/element/<id>/<when>`). |
| `source` | The element that raises it; stock the root. |
| `do` | `set` (a field of the target; a hidden target has it when it is next shown), `show` (make a hidden part and the parts inside it; nothing when it is shown), `hide` (remove the target; nothing when it is hidden), `focus` (focus the target; nothing when it is hidden). |
| `target` | The element acted on; stock the root. |
| `field` | For `set`: the field, a dotted path for a member of an object (`style.foreground`). |
| `value` | For `set`: a string, number or boolean. |
| `from` | For `set`: `event-value` or `event-time` to write the event's value or its time instead of `value`. |

`place` turns each rule into a scene `trigger` on the event, with ids it
takes from the top of the trigger range (65535 down) that no rule of the
scene holds, and values under `/pack/<id>/`. A scene made with stock
options holds 32 rules and 64 values, so count them when a screen holds
many interactive components (`NtSceneOptions.triggers` and `.values` raise
both).

## Expanding

`nt_scene_expand(scene, request, writer)` takes the fields of `place`, and
`targetOp` (the op of the element named by `target`) in place of looking
the target up, and writes:

```json
{"pack": "operations", "component": "cpu-gauge", "root": "cpu", "size": [30, 2],
 "commands": [...], "hidden": [...], "rules": [...], "fields": {...}}
```

`commands` are the component's commands with every token replaced, hidden
parts included; `hidden` names the parts `place` leaves out; `rules` are
the rules with their ids replaced, not yet turned into triggers; `fields`
(present with `targetOp`) is what `place` merges into the target. It reads
nothing of the scene's model, so it can be called at any time outside a
transaction.

## Exhibit packs

Each exhibit in [`apps/exhibits/ORDER`](../apps/exhibits/ORDER) has a pack of
its own, `exhibit-<id>`, held in `packs/exhibit_<id>.json` (a C symbol cannot
hold a hyphen, and the Studio embeds a pack by its file name). They are
written by `tools/packs/exhibit_packs.py`, called from `make_packs.py`, out of
the exhibit's own `scene.json`: when an exhibit changes, `make_packs.py
--check` (test `packs_current`) fails until the pack is written again.

Every pack holds the exhibit at three sizes of piece, named by the size:

| Name begins | What it is |
|---|---|
| `whole-screen` | The whole screen, as the exhibit draws it. |
| `section-` | One region of it with everything inside: a framed panel with its chart, a list with its style, the header, a footer. Sections can hold sections. |
| `piece-` | One element, with the resources it uses: one plot, one animated title, one list style, one bar, a backdrop. |

The pack format has no member for "part of", and none was added. The
description of every entry says it instead: `Part of: whole-screen >
section-board.` names the entries it sits in, from the whole down, and
`Element: board.` names the element of the exhibit it is cut from. The check
in `make_packs.py` reads both back and tests them against `scene.json`: the
element is in the exhibit, every part is the same op under the same parent as
in the exhibit and lies inside the element, and the element of each entry lies
inside the element of the entry it is part of. `tests/consumer/scene_pack_shipped.c`
tests the shape: one whole, sections and pieces by name, and a chain of names
of entries in the same pack that begins at the whole.

Colours that are roles of the exhibit's story are written as page palette
roles (`$ink`, `$a`, `$deep/cc` ...), so each entry takes the palette it is
placed in. A colour that is no role stays as it is: a haze's two mid tones,
fully transparent backgrounds, and the colours inside text (an OBJ mesh).

Nothing needs the exhibit's program. The pieces that the program fills with
data run on their own: numbers move by `wave` and `track` expressions, plot
samples are expressions or a fixed series, text is a sample line, a board is
filled with sample rows that flip in. Where the program registers a formula,
the entry uses a stock effect that gives the same kind of picture: glyph
stars in place of Starwrite's sky formula, a mesh made in the pack in place
of the Orrery's, a continuous ember emitter in place of the one the program
fires, and the stock lattice in place of the Orrery's warm stars. Parts that
only mean something to the program (its input provider, the ring emitters of
Starwrite, the inspection mark of Tidewatch) are not in the pack.

| Exhibit | Pack | Whole | Sections | Pieces |
|---|---|---|---|---|
| Signal desk | `exhibit-signal` | 1 | 6 | 8 |
| Orrery | `exhibit-orrery` | 1 | 2 | 7 |
| Departures board | `exhibit-departures` | 1 | 7 | 8 |
| Starwrite | `exhibit-starwrite` | 1 | 3 | 7 |
| Prompt materials | `exhibit-prompts` | 1 | 4 | 8 |
| Oblique sky | `exhibit-oblique` | 1 | 3 | 7 |
| Page palettes | `exhibit-palettes` | 1 | 6 | 8 |
| Night radio | `exhibit-radio` | 1 | 5 | 11 |
| Writing room | `exhibit-writing` | 1 | 4 | 6 |
| Tidewatch | `exhibit-tidewatch` | 1 | 7 | 11 |
| Palette ramps | `exhibit-ramps` | 1 | 4 | 3 |
| Logbook | `exhibit-logbook` | 1 | 6 | 3 |

## Camera flights

`packs/flights.json` holds 19 flight plans of the scene vocabulary: push in, pull out, crane up, dolly sideways, orbit (level, high, low), spiral in and out, figure of eight, slalom, barrel roll, dive and recover, whip pan, reveal from behind, slow drift, handheld sway, square circuit and landing approach. The seven flights of `motion.json` stay where they are. The entries are made by `tools/packs/flights.py`.

Each entry flies a star sky when placed on its own. Each also has `targets` for the three ops whose camera takes a flight: `backdrop` and `layer-view` (the `view.camera.flight` field) and, for a `model-view`, the move written as the azimuth, elevation and distance that give the same look (a model view has no flight field; it takes those three). Speed, sweep, period and closing rate are parameters where the plan's field is a number.

Made only from the plan steps `cruise`, `turn`, `climb`, `dive`, `roll` and `orbit`, the `cruise` and `orbit` plans, the `heading` of a cruise plan, the `yaw`, `pitch` and `roll` of a step, `repeat`, and the eased profile. A step has no field for a path through points, so a flight through given points is built from legs and turns (the square circuit). A chase, a crane and a dolly exist as camera rigs, which follow input and have no clock, so they are not flights here.

## Components and looks

The shelf of the Studio and the packs name the same things more than once: sixteen prompts are on the shelf and in `writing`, a window background is a shelf field, a framed window and a stage. [`packs/components.json`](../packs/components.json) arranges every starter of `apps/studio/starters.json` and every entry of every pack as components, each once, with its looks. It only arranges: nothing is removed from the starters or the packs, so old projects and packs keep working. It is written by `tools/packs/components_index.py` and read by the Studio's component window and by the documentation.

- **Component.** One thing a person would name: Prompt, Progress bar, Bar chart, Background. A line chart, a donut and a scatter plot are different representations and each is a component; so are a title and a paragraph. Colour, speed and sampling never make a component.
- **Look.** A way of showing the component that differs in style or feeling: a braille gauge and a solid one, a dissolve and a glyph rain, an orbit and a whip pan, a plasma and an aurora background. Every look has its own name, unique inside its component, and its `from`: the starter (`{"starter": "Label"}`) or the pack entry (`{"pack": "writing", "entry": "prompt-iris"}`) that draws it. `words` are what a person might search for. A Background look also says what it `fills`: one window, or the whole screen.
- **Same.** `same` lists entries that draw what `from` draws. They were found by placing both at three moments and comparing the cells, not by title. Where the glyphs agree and only the colours differ (a pack prompt takes the page palette, the starter's stock look has its own colours), the pack entry is the `from`.
- **Setting.** A variant of a look that differs only in colour, speed, size or the sample it shows ("Comet stitch" has one, "As a paragraph"). A setting has a name and a `from`, and is found by that name, but is not a look. Two things that share a routine and feel different are two looks: a bar that bounces and a bar that starts slowly run the same code.
- **Screens.** Whole screens and the sections of the exhibit packs are arrangements of components, so they are not components: they are listed under `screens` with their exhibit. Each piece of an exhibit is a look of the component it shows.

`make_packs.py --check` (the test `packs_current`) fails when an entry or a starter is missing from the index or is in it twice, when a source does not exist, when two components or two looks of one component share a name, when a component has no group, no line or no look, or when `components.json` differs from what `components_index.py` writes. That every source draws is covered by the tests that place them: `scene_pack_shipped` for pack entries and the Studio's starter test for starters.

## Contents and tree

[PACK-CONTENTS.md](PACK-CONTENTS.md) lists, for every entry of every shipped pack, what it is made of. It is generated, never typed: `tools/packs/contents.py` reads the pack files and the scene vocabulary of the library (the JSON that `scene_json --help-doc` writes) and the test `pack_contents_current` fails when the document differs.

```sh
python3 tools/packs/contents.py --vocabulary vocabulary.json packs/exhibit_signal.json   # text, every part of the tree
python3 tools/packs/contents.py --vocabulary vocabulary.json --json packs/flights.json   # the same for a program
python3 tools/packs/contents.py --vocabulary vocabulary.json --markdown docs/PACK-CONTENTS.md
```

How it is worked out:

- **Parts.** A command is a part when its op is an element op in the vocabulary. The parts are counted by op, and each op is named by the first sentence of its help in the vocabulary, cut where it starts to explain ("Pressable label", "Row, column or stack layout"), with the op's name beside it when they differ.
- **Tree.** A part is a child of the part named by its `parent`. The part with no parent is the root, `$id`. Children are in the order of the commands. Each line is the part's id (with the tokens still in it) and its op. The document shows the first 14 parts of an entry and says how many more there are; the tool prints all.
- **Resources.** Commands of resource ops (`paint`, `material`, `mesh`, `image`, `frame`, fonts and the like) are not in the tree: they are listed apart with their title and the number of commands that name them by id.
- **Hidden parts.** A part in the component's `hidden` list is shown with `[hidden]`; its children carry `[inside a hidden part]`. They are in the tree because the commands hold them, but `place` does not make them until a `show` rule does. The entry also says so in a line of its own, and the rules are listed.
- **Materials, transitions, effects and scenery.** Collected by name from the commands: a stock material named by a `look` or the `stock` of a `material` op, a `paint` by its kind and pattern, a `transition`, a text or glyph `effect`, a `reveal` style, the kinds of `fillEffects` and `inkEffects`, a particle `emitter`, a camera `flight`, the kinds of expression (`wave`, `track` and the like), a `paintHook`, and the stock `sky`, `stage`, `weather`, `surfaceField` and `windowBackground` that an element names. A name that is a token (`$...`) is a parameter and is not listed.
- **Rules, parameters, targets.** Copied from the component: each rule as "when ... from ...: do target.field", each parameter with its default, and the ops the entry can be dropped on.

The exhibit packs have no `partOf` member (see above), so the tree of a whole screen, its sections and its pieces is the one in each entry's description ("Part of: ..."); the tree here is the tree of one entry's own parts.

## Tests

| Invariant | Test |
|---|---|
| A pack registers, lists in help, places, draws in the colours of the palette named, and a failed place changes nothing | `tests/consumer/scene_pack.c` |
| Malformed packs, unknown tokens, undeclared parameters, ids without the `$id` prefix, unknown packs and components, a used id, and a target of a kind the component does not take are refused | `tests/consumer/scene_pack.c` |
| Two placements of one interactive component get their own rules and answer their own input | `tests/consumer/scene_pack.c` |
| Packs survive reset and restore, never enter a snapshot, and refuse to register during a transaction | `tests/consumer/scene_pack.c` |
| Every shipped pack registers, every component places in every palette and draws, and the palettes give different frames | `tests/consumer/scene_pack.c` (`packs/`) |
| Every exhibit pack has one whole screen, sections and pieces by name, and each entry names an exhibit element and the entries it is part of; the element and the chain agree with the exhibit's `scene.json` | `tools/packs/make_packs.py --check` (`packs_current`) and `tests/consumer/scene_pack_shipped.c` |
| Every starter and pack entry is in `packs/components.json` once, every look resolves, and no two components or looks of one component share a name | `packs_current` (`tools/packs/components_index.py`) |
| `docs/PACK-CONTENTS.md` is what `tools/packs/contents.py` writes from the packs and the library's vocabulary | `pack_contents_current` (after `pack_vocabulary`) |
| Every entry of every pack has a preview whose moment draws more than a background, and one that moves differs between two moments | `tests/consumer/scene_pack_shipped.c` |
| The Studio places every shipped component in two palettes, and the frame it draws equals `place` in the same screen, cell for cell; every flight applies to a backdrop, a layer view and a model view | `apps/studio/test` (`packs`) |
| The Studio's packs sheet opens, places, applies a flight to a selected backdrop and saves the selection as a component of your own | `apps/studio/test` (`pack_sheet`) |
