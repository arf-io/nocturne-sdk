# Component packs

A component pack is a named, versioned set of ready components: scene
fragments with their resources, their motion, their colours taken from a
page palette, and their interaction rules. A pack is JSON in the scene
vocabulary. The scene layer loads it and places any of its components by
name, with parameters, so every host can use a pack: a C program, each of
the four bindings, the Studio.

The packs that ship with the SDK are in [`packs/`](../packs) and are
installed to `share/nocturne/packs`.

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
| `do` | `set` (a field of the target), `show` (make a hidden part and the parts inside it), `hide` (remove the target), `focus` (focus the target). |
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

## Tests

| Invariant | Test |
|---|---|
| A pack registers, lists in help, places, draws in the colours of the palette named, and a failed place changes nothing | `tests/consumer/scene_pack.c` |
| Malformed packs, unknown tokens, undeclared parameters, ids without the `$id` prefix, unknown packs and components, a used id, and a target of a kind the component does not take are refused | `tests/consumer/scene_pack.c` |
| Two placements of one interactive component get their own rules and answer their own input | `tests/consumer/scene_pack.c` |
| Packs survive reset and restore, never enter a snapshot, and refuse to register during a transaction | `tests/consumer/scene_pack.c` |
| Every shipped pack registers, every component places in every palette and draws, and the palettes give different frames | `tests/consumer/scene_pack.c` (`packs/`) |
| The Studio places every shipped component in two palettes, and the frame it draws equals `place` in the same screen, cell for cell; every flight applies to a backdrop, a layer view and a model view | `apps/studio/test` (`packs`) |
| The Studio's packs sheet opens, places, applies a flight to a selected backdrop and saves the selection as a component of your own | `apps/studio/test` (`pack_sheet`) |
