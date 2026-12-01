# Scene: JSON commands over the component SDK

`<nocturne/scene.h>` is a retained scene driven by JSON commands. It owns an
`NtTree`, a value store, triggers, scheduled commands, delivered events and a
table of elements. Every element is a node of a stock or registered component.
`<nocturne/json.h>` (strict, bounded reader and writer) and
`<nocturne/expression.h>` (typed values, expression languages, conditions)
work on their own as well.

The value layer (`define`, `set`, `bind`, `remove-value`, `trigger`,
`remove-trigger`, `schedule`, `cancel-schedule`, `batch`, `emit-intent`,
`ack-intent`) is described below. The component vocabulary is
the SDK's own: one element op per stock component, with fields that mirror
the component's options record, and resource ops for the objects elements
share (art, fonts, palettes, paints, materials, frames, meshes, images).

## Using a scene

```c
NtScene *scene;
nt_scene_create(NULL, NULL, &scene);          /* zero options: stock limits, 120 value steps/s */
nt_scene_register_stock(scene);               /* value layer + stock components */
nt_scene_register_spatial(scene);             /* optional: model view, 3D graph, backdrop, layer view */
nt_scene_register_simulation(scene);          /* optional: the simulation view (simulation library) */
nt_scene_command(scene, (NtByteView){json, length});   /* one object or an array: one transaction */
nt_scene_advance(scene, now_us, NT_MOTION_FULL);
nt_scene_render(scene, (NtCellSize){80, 24}, &frame);
nt_scene_dispatch(scene, &event, key_text, NULL, &routed);
nt_scene_info(scene, writer);  nt_scene_help(scene, writer);
nt_scene_snapshot(scene, writer);  nt_scene_restore(scene, bytes);
```

`examples/scene-json` is a standalone runner that feeds a document of steps to
a scene and renders or dumps it.

## Elements

An element op creates an element the first time an `id` is used. Later
commands with the same `id` update it, and their fields replace the
authored ones. A `null` on a nullable field resets it to its default.
Common fields:
`id` (1 to 63 of `A-Z a-z 0-9 _ - .`), `parent` (fixed at creation, absent
mounts at the tree root, which holds one element), `role`, `enabled`,
`focusable`, `hitTestable`, `paintHook` (a registered paint hook) and
`material` (a material resource, exclusive with `paintHook`).
`{"op":"remove","id":...}` removes an element and its descendants.
`{"op":"focus","id":...}` moves focus to an element at the next render:
to its node, or, when that node takes no focus, to the first node inside
it that does (a prompt with a `look` focuses its input row).

A later command for an existing element updates the node through the
component's setter: node, focus and pressed state are kept. A node is
mounted again only when the component kind changes (or, for `content`, the
content's shape). Property-backed fields the command leaves unchanged keep
the value input gave them.

Absent fields read as the zero value of the C record, exactly as a
zero-initialized options struct. Colors in particular are transparent when
absent. Colors are `"#rrggbb"`, `"#rrggbbaa"`, `0xRRGGBB` as a number, or
`{"space":"oklch","channels":[l,c,h],"alpha":1,"gamut":"clip"}`.

**Any element field, at any depth, may be `{"expression": E}`**, where E is a
data expression. Besides values it can read `{"time":"us"|"ms"|"s"}`,
`{"element":id,"property":"text|value|checked|selected|offset|foreground|background"}`
(a live node property) and `{"element":id,"field":name}` (another element's
resolved field). The scene settles after each command, advance and
dispatch: it re-resolves every element with expressions, and realizes again
each element whose resolved fields changed. A field declared with a
`property` id is written through `nt_tree_properties_apply` when it is the
only kind of change. Otherwise the op's apply updates the node, through the
component's setter or by mounting again.

### Motion as data

Two more leaves move numbers with the scene clock, so a document animates
without a callback and plays the same in every binding:

```json
{"track": {"keys": [{"atUs": 0, "value": 4, "easing": "ease-out"},
                    {"atUs": 600000, "value": 30}],
           "repeat": "once", "startUs": 0}}
{"wave": {"shape": "sine", "periodUs": 4000000, "min": 0.2, "max": 0.8, "phase": 0, "startUs": 0}}
```

- **`track`** is a keyframe track: 1 to 64 keys in strictly ascending
  `atUs` (absent is zero). A key's `easing` shapes the segment that starts
  at it (the easing names of every other field: `linear`, `ease-in`,
  `ease-out`, `ease-in-out`, `smooth`, `smoother`, `sine`, `step-start`,
  `step-end`, `cubic-in-out`, `bounce-out`). Before the first key the track
  holds its value. `repeat` is `once` (hold the last value), `loop` or
  `ping-pong`. `startUs` is the scene time the keys count from, so a
  command sent at scene time T with `startUs: T` starts a motion now.
- **`wave`** oscillates between `min` (default 0) and `max` (default 1)
  with period `periodUs`: `sine` (starting at `min`), `triangle`, `saw`
  (rising) or `square`. `phase` is in turns.

Both yield numbers, so they compose with the numeric operators
(`{"round": {"track": ...}}` for an integer field, `{"add": [...]}` to
offset one motion by another) and can drive any field at any depth: a
progress value, a box `padding.left` (position), a plot sample, an OKLCH
channel of a color. In an element's color, and in each color of a color
list, every channel and the `alpha` of the object form may be an expression
of its own, so a color is keyed as numbers are:
`{"space":"oklch","channels":[{"expression":{"track":...}},0.12,{"expression":{"track":...}}],"alpha":1}`
resolves to a plain color at each settle. Resource colors hold still.
Unknown members, an empty or unordered key list and a
zero period are refused when the command is validated. Snapshots carry the
expressions, so restored scenes keep moving
(`tests/consumer/scene_motion.c`).

Data and art are kept apart. Glyph ramps, patterns, border sets, marks,
colors, averaging rules and chart options are fields, and so are the SDK's
stock effects: a `text-effect` names one of its 36 transitions with
`transition` and its parameters with `transitionOptions`, and a
`panel-mesh` item names one of its 43 window transitions the same way, a
`shade` names one of its 15 window backgrounds or draws its glass, a
`backdrop` flies its warp starfield over a window background (in the
workspace or observatory variant), a backdrop layer names one of its 7 sky
fields with `field.sky` or one of its 2 sky starfields with `stars.sky`, and
`skyOptions`, wherever backdrop layers are taken, a `backdrop` names one
of its 12 stage backgrounds with `stage` and its members with
`stageOptions`, a `color-reduction` element reduces every frame to the
16-colour or 256-colour palette or `colors` of its own while it exists, a
`paint` resource names one of its 4 stage inks with `stageInk` and
`stageInkOptions`, a `digits` element takes the stage face with
`"face": "stage"`, and a
`layer-view` draw or paint item names one of its 28 weathers with `weather`
and `weatherOptions` or one of its 4 surface fields with `surfaceField` and
`surfaceFieldOptions`, in place of a `formula`, and a `prompt` names one of
its 16 prompt materials with `look` and changes its members with
`lookOptions` (the element becomes a prompt surface; focus on it reaches
the input row), and a `material` resource names one of its 24 stock
materials with `stock` and its parameters and pattern members with
`stockOptions` (a `paint` resource takes the same two fields for the
stock ink alone); the material's other fields, when present, then
replace the stock's.
The stock vocabulary registers five callbacks itself, marked `"stock": true`
in `nt_scene_help`: `caret-breathe` (`nt_caret_breathe`) for a caret's
`style`, and the widget looks of `<nocturne/widget_look.h>`: `rule-hue` and
`pulse-fill` for a `paintHook`, `segment-hue` for a digits `ink` and
`bar-ink` for a plot `ink`, each taking its record's members as `params`.
An application that registers one of these names replaces it. Other formulas are
callbacks that the application registers by name with
`nt_scene_register_callback`: a paint hook (`NT_SCENE_CALLBACK_PAINT_HOOK`),
a digits ink, or a `FUNCTION` with a signature string that another op
interprets. Documents name them, as `"name"` or
`{"callback": name, "params": {...}}`. A callback with `make` gets the
params and the element's resolved fields at each realization and returns
an instance, which its function receives; `release` frees it after the next
successful realization or on removal. Providers (signatures such as
`panel-mesh`, `backdrop-field`, `backdrop-stars`, `layer-draw`,
`layer-paint`, `text-effect`, `camera-math`, `particle-program`) fill the
callback members of the component's record from their instance.

## Component packs

A component pack is a named, versioned set of ready components in this
vocabulary: commands with their resources, colours named by page palette
role, parameters and interaction rules. `nt_scene_register_pack` keeps a
pack beside the model (like an op, never in a snapshot) and the `place`
command op makes one of its components, or merges a motion component into
an element that is there. [PACKS.md](PACKS.md) has the format and the
packs that ship in `packs/`.

## Resources

A resource op (`NT_SCENE_OP_RESOURCE`) makes a shared object under an `id`.
Fields of type `resource` name one; the op reads it with
`nt_scene_context_resource`. Rules:

- create dependencies before consumers: a field naming a missing resource,
  or one of the wrong kind, fails validation;
- remove consumers before resources: `remove-resource` of a resource that
  an element or another resource names fails;
- a command for an existing id replaces the object when only elements
  consume it, and those elements are realized again in the same
  transaction (or the whole command rolls back); a resource other
  resources depend on cannot be replaced;
- objects are refcounted, so a consumer's old realization keeps its object
  until it is replaced.

`reset` returns the scene to its initial state: no values, rules,
schedules, events, elements or resources, and a fresh tree.

## Values, rules and the clock

Values are numbers (within +-1e12), booleans, strings or JSON (4095 bytes,
128 tokens, 8 levels). A value can be bound to an element field
(`"binding":{"element":id,"field":name}`): each write sets that field, and a
write the field rejects fails the transaction.

Time advances in steps of `1/steps_per_second` (stock 120):
`step(t) = ((t+1)*hz - 1) / 1e6` and `timeUs(step) = step*1e6/hz`.
`nt_scene_advance` runs these steps in order:

1. Each step runs the due scheduled commands, ordered by `atUs` then by
   registration, and then one value tick. With
   `NtSceneOptions.advance_chunk_steps` set (the catalog vocabulary uses 240),
   every chunk of that many steps commits on its own, so a failure in a
   later chunk keeps the earlier ones; otherwise the advance is one
   transaction.
2. After the last step, one more tick runs at the exact target time.
3. Then the tree ticks.

A tick evaluates every trigger in slot order against a copy of the values
taken before the tick, so there are no cascades within a tick. A tick:

- applies Schmitt hysteresis per condition leaf, and debounce and cooldown;
- applies the rising, falling, change and level edges;
- consumes events once per rule;
- writes the rule's target, with set or increment, from a constant, the
  event value or an expression;
- runs the rule's `commands` (an extension) without a nested tick.

Each of these other paths runs one tick right away:

- `set`
- `emit-intent`
- `nt_scene_dispatch`, whose control intents become events named
  `/element/<id>/<activated|checkbox-changed|...>`; intents from nodes the
  host mounted become `/host/<name>/<what>` when the host named the node
  (`nt_scene_name_node`), else `/host/node/<what>` with payload
  `{slot, generation}`

`batch` defers to one tick at its end.

## Input and time as commands

A host that speaks only JSON sends input through `nt_scene_command` too.
These are top-level commands; each runs once its transaction has
committed, in order, exactly as `nt_scene_dispatch` and `nt_scene_advance`
would, and a failed transaction runs none of them.

| Command | Fields |
|---|---|
| `pointer` | `kind` (`down`, `move`, `up`, `cancel`), `x`, `y` in cells of the last rendered frame, `button`, `held` (a move with the button held is a drag), `modifiers`, `id` |
| `wheel` | `x`, `y`, `dx`, `dy`, `modifiers` |
| `key` | `key` (a name such as `backspace`, or one character), `modifiers`, `state` (`press`, `repeat`, `release`), `text` (what the key types, if anything) |
| `text`, `paste` | `text`, at most 512 bytes a command |
| `time` | `us`, the scene time to advance to; `motion` (`full`, `reduced`) |

```json
[{"op": "pointer", "kind": "down", "x": 4, "y": 1}, {"op": "pointer", "kind": "up", "x": 4, "y": 1},
 {"op": "text", "text": "hello"}, {"op": "key", "key": "enter"}, {"op": "time", "us": 1500000}]
```

## Style rules

`style-rule` overrides element fields while its guard holds:

- **Selector.** It selects elements by `op`, plus optional `id`, `role`, and
  `states` (`selected`, `checked`, `focused`, read from the live node;
  `hovered` and `pressed`, true for the element nearest above the tree's
  hover or press node).
- **Values.** Each style member is a literal of the field's type, or
  `{"path","inputMin","inputMax","outputMin","outputMax"}`, which maps a
  number value onto a number field.
- **Priority.** Per field, the highest `priority` wins, and a later slot
  wins a tie.
- **Guard.** The guard is a condition tree (`when`) or a boolean expression
  (`whenExpression`). It is evaluated when the scene settles.
- **Validation.** Styled values go through the field's own validation.

## Transactions

`nt_scene_command`, `nt_scene_advance` and `nt_scene_dispatch` each run as
one transaction:

1. The commands run against a deep copy of the model.
2. Elements are reconciled into the tree (sync).
3. The copy is committed.

If a command fails, the tree is not touched. If a realization fails, every
element the sync touched is realized again from its committed fields. Nodes
created only by the trial are removed. Removals are applied only at commit.
On any failure, info, snapshot and frame are byte-identical to before, and
`nt_scene_error` reports `"<path>: <reason>"`. The path is a command path
such as `$[2].fill`, or `element <id>.field` for a realization error.

`schedule` validates its command on a throwaway copy, realized and then
rolled back, against the current state. A scheduled command that fails when
it falls due fails the whole advance.

Snapshots are JSON. A snapshot holds:

- the model: values in their slots, rules with their runtime state and the
  per-leaf condition state, schedules, events, and element records in
  creation order;
- the live component state that input changed: property-backed fields,
  editor text and carets (an op's `save`/`load`), and focus;
- resources, as their commands in creation order.

`nt_scene_restore` treats the snapshot as hostile JSON. It realizes the
snapshot in a fresh tree, which replaces the old one only on success. That
is how time goes backward. `nt_scene_tree` returns the new tree afterwards.

## Adding vocabulary

Everything is table driven. To add an op, call `nt_scene_register` with an
`NtSceneOp`:

```c
static const NtSceneField gauge_fields[] = {
    {"value", NT_SCENE_NUMBER, NT_SCENE_BOUNDED, 0, 1, NULL, NULL, "Fill fraction.", NULL, 0, 0, 0, 0},
    {"face",  NT_SCENE_OBJECT, 0, 0, 0, NULL, NULL, "Colors.", style_fields, 2, 0, 0, 0},
    {"ink",   NT_SCENE_CALLBACK, 0, 0, 0, "paint-hook", NULL, "Optional art.", NULL, 0, 0, 0, 0},
};
static NtResult gauge(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    MyGaugeOptions o = {nt_scene_number(nt_scene_get(a, "value")) /* ... */};
    NtNodeId node = nt_scene_context_node(c);           /* zero on first realization */
    if (node.tree) return my_gauge_set(nt_scene_context_tree(c), node, &o);
    NtResult r = my_gauge_mount(nt_scene_context_tree(c), nt_scene_context_parent(c),
                                nt_scene_context_mount(c), &o, &node);
    return r ? r : nt_scene_context_bind(c, node);
}
nt_scene_register(scene, &(NtSceneOp){"gauge", "A gauge.", NT_SCENE_OP_ELEMENT,
                                      gauge_fields, 3, NULL, gauge, NULL, 0});
```

How the table is used:

- **Validation.** Every command is validated against the table before
  `apply` runs. Unknown fields, type, range, choice, required members, item
  counts, element and callback references are all checked.
- **Defaults.** Fallbacks fill the normalized arguments.
- **Help.** The same table generates `nt_scene_help`.
- **Cross-field rules.** "a OR b", "x requires y" and similar rules go in
  the optional `check` callback.
- **Command ops.** `NT_SCENE_OP_COMMAND` runs inside the transaction. It
  can run other commands with `nt_scene_context_command`, so an
  op of another vocabulary can be written as a translation to scene ops
  (the catalog vocabulary in `catalog/` does this).

Registering an existing name replaces the op; stock ops are no exception.
`nt_scene_unregister` removes an op that no element uses.

Field types are number, integer, boolean, string, choice, color, glyph,
element, path, json, object (a member table), map (any keys, one value
type), tuple (an array of exactly `field_count` items, item k described by
`fields[k]`), expression, condition, command, callback and resource (the id
of a resource made by one of the ops in `choices`). Flags are required,
list, dynamic, nullable and bounded. A field's `property` id lets the scene
write it as a node property.

An op also declares `realizes` (the public mount function it wraps, which
`tests/consumer/scene_vocabulary.c` checks against the headers), optional
`save`/`load` for live state that has no property, and `collect`, run after
dispatch to emit events from component state (`nt_scene_context_emit`).

Libraries outside the core register their own ops the same way, from
their own library, against the public API:
`nt_scene_register_graph` (`<nocturne/scene_graph.h>`),
`nt_scene_register_spatial` (`<nocturne/scene_spatial.h>`) and
`nt_scene_register_simulation` (`<nocturne/scene_simulation.h>`: the
`simulation-view` element, a whole surface simulation as data, whose running
state snapshots carry).

What an op can use from its context:

- `nt_scene_context_lookup` finds another element's node by id.
- `nt_scene_context_authored_time` is the scene time of the last command that
  changed the element's fields. An advance realizes elements once, at its
  end; an op whose component keeps time-dependent state (the simulation
  view) applies a change scheduled within the advance at that time.
- `nt_scene_context_memory`, with a release callback, gives an element
  memory that persists across realizations. The editor op keeps its
  `NtEditor` there.
- `nt_scene_context_keep` keeps memory for one realization (text and
  arrays a component borrows).
- `nt_scene_context_instance` returns a callback field's instance;
  `nt_scene_context_resource` and `nt_scene_context_provide` read and make
  resources.

## Invariants and their tests

| Invariant | Test |
|---|---|
| A failed command, batch or late realization leaves info, snapshot and frame byte-identical | `tests/consumer/scene.c` (rollback blocks) |
| Malformed and hostile JSON is rejected with a located error and changes nothing | `scene.c` hostile list, `tests/consumer/json.c` |
| Exact numbers in and out | `tests/consumer/json.c` (decimal conversion and number formatting) |
| Expressions and conditions evaluate over typed values and payload paths | `tests/consumer/expression.c` |
| Updates keep node, focus and pressed state; rollback restores input-made live state | `tests/consumer/scene_layer.c` (setters, rollback) |
| Resources: dependencies first, consumers removed first, replacement re-realizes consumers, nothing leaks, snapshots restore them | `scene_layer.c` (resources) |
| Reset equals a new scene; a chunked advance keeps committed chunks | `scene_layer.c` (reset, chunks) |
| Hover and pressed selectors follow the pointer; editor text survives a snapshot; host intents are delivered | `scene_layer.c` |
| Every public mount function has an op; help lists every op and field | `tests/consumer/scene_vocabulary.c` |
| The scene documents in `examples/scene-json/scenes` render the same cells as the C examples they describe | `tools/scenes/check_documents.py` (47 documents) |
| A text-effect's `transition` field paints the frames `nt_text_transition_create` does, for every option | `tests/consumer/text_transition.c` |
| A panel-mesh item's `transition` field draws the frames `nt_window_transition_mesh` does, for every option | `tests/consumer/window_transition.c` |
| A shade's `background` and `glass` and a backdrop's `windowBackground` draw the frames the C calls do | `tests/consumer/window_background.c` |
| A backdrop layer's `sky` and `skyOptions`, and a window background's `variant` and `cellInk`, draw the frames `nt_sky_layers` and `nt_window_background_warp` do | `tests/consumer/sky.c` |
| A layer-view item's `weather` and `surfaceField` draw the frames `nt_weather_draw`, `nt_weather_paint` and the surface field calls do | `tests/consumer/weather.c` |
| A material or paint resource's `stock` and `stockOptions` draw the frames `nt_material_stock` does | `tests/consumer/pattern_material.c` |
| A prompt's `look` and `lookOptions` draw the frames `nt_prompt_surface_mount` does, update in place, switch between a look and a plain prompt, and take typing through focus | `tests/consumer/prompt_look.c` |
| A simulation-view keeps its running state through a failed transaction, lands scheduled changes at their time, and resumes from a snapshot exactly | `tests/consumer/simulation_view.c` |
| Packs register, place in a palette, roll back, keep their rules apart, merge into a target, survive reset and restore and stay out of snapshots | `tests/consumer/scene_pack.c`, `scene_pack_shipped.c` |
| Op override, unregister and op composition | `scene.c` |
| A snapshot taken mid-run and restored into a fresh scene continues identically; a failed restore changes nothing; restore seeks back | `scene.c` |
| Element expressions re-evaluate on values, time and element state; bindings write element fields | `scene.c` |
| The widget documents in `examples/scene-json/widgets` render the same cells as `widget_sheet` (34 of 36; the two progress documents still use the `progress` op) | `tools/scenes/check_documents.py` |
