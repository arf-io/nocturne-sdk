# Nocturne component SDK

> **This is the last release of Nocturne.** Its successor is
> [Argand](https://github.com/arf-io/argand), ARF's SDK for user interfaces
> in the terminal, in a window and on the web. New work happens there.

Nocturne is a software development kit for composing dynamic terminal interfaces
from reusable components and documented contracts. Version 2.2.0 uses native ABI 2
and includes bindings for Go, Rust, TypeScript and Python.

The SDK provides animation, 2D path movement, Unicode 17 text layout,
styled text, color and image sampling, subcell drawing and offscreen layers.
Mount custom and stock components in rows, columns, stacks, panels and
scrolling viewports. A frame sink presents the result as plain text or ANSI.
Terminal adapters connect the tree to POSIX and Windows consoles. Optional
packages add graph composition, spatial geometry and surface simulation.

[Install and compatibility](docs/COMPATIBILITY.md) · [Language bindings](docs/BINDINGS.md)

## See it running

![The Nocturne Gallery in a terminal: the hall, the Orrery turning, a change of palette and the Oblique Sky](docs/gallery/nocturne-gallery.webp)

The Gallery in a terminal: walking the hall, stepping into the Orrery, changing the palette and stepping into the Oblique Sky.

![The Nocturne Studio in a terminal: the packs sheet, a placed prompt, the code sheet and the Operations sample](docs/gallery/nocturne-studio.webp)

The Studio in a terminal: choosing a component from a pack, placing it, reading the program it writes, and opening the Operations sample.

**[arf-io.github.io/nocturne-sdk](https://arf-io.github.io/nocturne-sdk/)** runs the
SDK in your browser, compiled to WebAssembly. The two recordings above are from a terminal; the
pages are not recordings: they host the same C programs.

- The [Gallery](https://arf-io.github.io/nocturne-sdk/gallery/) is a hall of
  running exhibits ([apps/gallery](apps/gallery), [apps/exhibits](apps/exhibits/README.md)).
  Each exhibit is a scene document and the code that supplies its data;
  Signal Desk's is written in C, Rust, Go, Python and TypeScript. [apps/players](apps/players) plays
  Signal Desk from C, Go, Rust and Python, and the four frame dumps are
  identical byte for byte. The other exhibits play in the C player
  today.
- Exhibits in the Gallery, each a scene document of stock components and
  the code that supplies its data ([apps/exhibits](apps/exhibits)). In the hall, the digits 1 to 8
  redraw every exhibit in one of the SDK's page palettes and 0 gives each its
  own colours again.

  | | |
  |---|---|
  | ![Prompt Materials](docs/gallery/prompts.png) | **Prompt Materials**: the sixteen stock prompt materials, each live and typeable, with the record each name stands for and the scene command that gives it. |
  | ![Oblique Sky](docs/gallery/oblique.png) | **Oblique Sky**: stars in a clear volume streaming at a slant over the stock haze sky field, with live heading, slant, speed, streak, density, twinkle, haze depth, hue turn and camera roam. |
  | ![Page Palettes](docs/gallery/palettes.png) | **Page Palettes**: the eight stock page palettes, role by role, with a small screen drawn in each. |
  | ![Night Radio](docs/gallery/radio.png) | **Night Radio**: eight pieces a small sequencer writes as it plays; each has its own stage background and title transition. |
  | ![Writing Room](docs/gallery/writing.png) | **Writing Room**: a draft in a stepping ink over a paper of aurora, set in type by one of ten stock text transitions. |
  | ![Tidewatch](docs/gallery/tidewatch.png) | **Tidewatch**: this machine's processors, memory, load, network and disk, read twice a second; the arrow keys and the wheel inspect past readings. Where there is no machine to read, as on the web page, it shows made-up readings and says so. |

- The [Studio](https://arf-io.github.io/nocturne-sdk/studio/) composes a
  screen by hand, keys its values on a timeline and exports the scene
  document with a program that plays it in C, Rust, Go, Python and
  TypeScript, each on that language's binding ([apps/studio](apps/studio)).
  It also opens a program in any of those languages that sends scene
  commands, reading it without running it: `nocturne-studio --import FILE`
  ([Importing a program](docs/SCENE.md#importing-a-program)).
- [site/](site/README.md) builds the pages. In a terminal, the same programs
  are `nocturne-gallery`, `nocturne-studio` and `nocturne-front`:

```sh
cmake -S . -B build -DNOCTURNE_BUILD_POSIX_HOST=ON && cmake --build build -j
cmake --install build --prefix "$PWD/install"
cmake -S apps -B build-apps -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-apps -j
./build-apps/gallery/nocturne-gallery
./build-apps/gallery/nocturne-gallery --gui         # in a window, with GTK 4
./build-apps/gallery/nocturne-gallery --tui --gui   # in both at once
```

## Runnable examples

[![The Nocturne Gallery running the SDK in a browser](docs/gallery/gallery.png)](docs/gallery/gallery.png)

The [Gallery and Workshop](gallery/README.md) are two single-file web pages
with the SDK embedded as WebAssembly. The Gallery plays every catalogue
entry live, with controls generated from each component's field table. The
Workshop composes scenes and exports runnable programs.
`node tools/gallery/build.mjs` writes both pages to `dist/`.

### A look is data

Stock components draw nothing house-styled by themselves. Glyph sets,
palettes, colour formulas and presets are values the caller passes in:
options records, skins, paint hooks and callbacks. The examples build
complete looks that way, each on the public API alone, and the catalogue
plays them.

[![Copper Causeway from examples/scenic-art: world-space art projected into the SDK depth canvas and reduced to braille](docs/gallery/look-landscape.png)](docs/gallery/look-landscape.png)

| Example | What it builds from stock parts |
|---|---|
| [widget-sheet](examples/widget-sheet/README.md) | 19 widget kinds, each dressed only by its options and a paint hook |
| [mixed-materials](examples/mixed-materials/README.md) | A 160 × 52 screen of donuts in three samplings, a progress bar, a braille line and text over a wave background |
| [stage-sheet](examples/stage-sheet/README.md) | 14 stage node kinds, status areas, the SDK's stage backgrounds and 16- or 256-colour reductions |
| [scenic-art](examples/scenic-art/README.md) | Five landscapes from world-space art, drawn into the depth canvas or the SDK's own 3D raster |
| [model-view](examples/model-view/README.md) | Any OBJ model in one call, in four draw modes |
| [text-transitions](examples/text-transitions/main.c) | The SDK's 36 stock text transitions, every parameter on the command line |
| [window-catalog](examples/window-catalog/main.c) | The SDK's 43 stock window transitions in three scenes, its 15 window backgrounds, title-bar chrome and a modal layer |
| [weather-catalog](examples/weather-catalog/main.c) | The SDK's 28 stock weathers and 4 surface fields in the catalogue study, with electrical-arc studies |
| [camera-sky](examples/camera-sky/README.md) | Camera rigs, flight plans, and skies composed from the SDK's 7 sky fields, 2 starfields and 15 window backgrounds |
| [prompt-catalog](examples/prompt-catalog/main.c) | Prompt presentations, caret styles, typing effects, status areas, vim-style editing and the SDK's 16 stock prompt materials |
| [surface-flow-float](examples/surface-flow-float/README.md) | Floating bodies, waves, flow, foam and deposits, each scene one simulation view |
| [graph-3d](examples/graph-3d/README.md) | A work graph laid out and drawn in 3D with cards, an inspector and stars |
| [asset-lab](examples/asset-lab/main.c) | TheDraw and TrueType lettering, cell art, palettes and the SDK's 24 stock materials |
| [scene-json](examples/scene-json/main.c) | 22 of the example screens and 38 widget states as JSON documents |

The same donut, with `--sampling cell`, `half` and `braille`:

[![One donut from examples/widget-sheet in cell, half-block and braille sampling](docs/gallery/look-samplings.png)](docs/gallery/look-samplings.png)

Where a look is set:

- [`<nocturne/skin.h>`](include/nocturne/skin.h) holds the glyphs a
  component draws with: bar ramps, rule patterns, border sets, cursor and
  scrollbar glyphs, and the marks beside buttons, items and choices.
- `nt_tree_set_paint_hook` restyles, augments or replaces what any mounted
  node paints, stock or custom: every glyph and every fill, including
  label, button and editor text.
- `nt_tree_set_post_process` rewrites the finished frame.
- `nt_cell_sample_with` and [`<nocturne/mix.h>`](include/nocturne/mix.h)
  choose how subcell colours are averaged and mixed.
- [`<nocturne/scene.h>`](docs/SCENE.md) builds and changes all of it from
  JSON commands, with values, expressions, triggers and schedules.

The [reference by area](docs/areas/README.md) has one page per area with
its headers, options, example and tests.

The [scene-gallery example](examples/scene-gallery/README.md) runs Flight
Deck, Tidal Console, Signal Desk and an agent workspace with streamed text
and file diffs.

## Build and run

Requires a C99 compiler and CMake 3.20 or newer. The core uses the target's
C and math runtimes. The commands below run the POSIX motion example.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/nocturne_motion 750
./build/nocturne_motion --animate
```

The first example command prints a plain frame at 750 milliseconds. `--animate`
runs a six-second terminal demonstration; Ctrl-C exits and restores the screen and cursor visibility.
Its two custom labels use independent paths and brightness tracks, while a
keyframe track drives a progress indicator.

## Use the components

```c
#include <nocturne/animation.h>
#include <nocturne/motion.h>

const NtPoint points[] = {{0, 0}, {30, 0}, {30, 10}};
NtPath path = {points, 3, 0, NT_ONCE};
NtTween movement = {0, 40, 1000000, 0, NT_LINEAR, NT_ONCE};
NtAnimationSample distance;
NtPathSample position;

/* The application supplies time and chooses what property to update. */
if (nt_tween_sample(&movement, 875000, &distance) == NT_OK &&
    nt_path_sample(&path, distance.value, &position) == NT_OK) {
    /* position.position is (30, 5): apply it to any application object. */
}
```

Use `<nocturne/timeline.h>` to compile a sequence or parallel group of
scalar tracks. Assign tracks to application channels and sample from
`NtPlayback` or an explicit elapsed time. The same API provides bounded
rates, quantized clocks, dwells, skips, and deterministic random tracks
and stagger schedules. [Timeline contract](docs/CONTRACTS.md#timelines-and-track-modifiers) ·
[Installed timeline consumer](tests/consumer/timeline.c)

Use `NtSpring` to animate a scalar property with a critically damped
response. Retarget with the displayed position and velocity preserved,
reset velocity at the same position, or settle immediately. Reduced motion
samples the target with zero velocity. [Spring contract](docs/CONTRACTS.md#springs-and-retargeting) ·
[Installed spring consumer](tests/consumer/spring.c)

`<nocturne/text.h>` validates counted UTF-8 and visits extended grapheme clusters
as byte spans, using caller-owned iterator state. The installed C consumer
exercises it with a combining mark and an emoji ZWJ sequence.

Use `nocturne/text_layout.h` to measure mixed text without a scene or terminal.
This layout borrows the source for its lifetime, uses four-column tab stops
and constrains word wrapping to 20 columns. The resulting records expose
visual positions and original UTF-8 byte spans. Use `nocturne/frame.h`
when you need mutable cell storage with wide-glyph continuations.

```c
#include <nocturne/text_layout.h>

const char source[] = "Hello \xe4\xb8\xad \xd7\x90\xd7\x91";
const NtTextLayoutOptions options = {
    .width = {NT_WIDTH_ONE, NT_WIDTH_TWO},
    .bounds.columns = {0, 20, true},
    .wrap = NT_WRAP_WORD,
    .align = NT_TEXT_ALIGN_START,
    .base_direction = NT_DIRECTION_AUTO,
    .tab_stop = 4
};
NtTextLayout *layout;
if (nt_text_layout_create_borrowed(NULL, (NtByteView){source, sizeof(source) - 1},
                                   &options, &layout) == NT_RESULT_OK) {
    NtCellSize size = nt_text_layout_size(layout);
    /* Use size and the visual glyph records to position content. */
    (void)size;
    nt_text_layout_destroy(layout);
}
```

[Layout and caret contracts](docs/CONTRACTS.md#terminal-text-layout-and-caret-mapping)

Use `nocturne/text_effect.h` to reveal, move and substitute whole graphemes
with an explicit clock, and `nocturne/text_transition.h` for 36 stock
transitions by name. [Animated text contract](docs/CONTRACTS.md#animated-text-effects) ·
[Text effect recipes](docs/TEXT-RECIPES.md)

Use `<nocturne/tdf.h>` to read TheDraw `.tdf` fonts (colour, block and
outline) and draw their lettering as cell art, and
`<nocturne/outline_font.h>` for TrueType and CFF text on the sample grid.
The TDF reader follows the font layout documented by
[tdfiglet](https://github.com/arf-io/tdfiglet), the SDK author's fork of
the tdfiglet figlet for TheDraw fonts. It renders all three font types, lists the fonts in a multi-font file with `-L`, and documents the
format in `docs/TDF-CLASSIC.md`. Its repository carries a font collection:
1198 TheDraw files holding 3711 fonts, in
[`fonts/`](https://github.com/arf-io/tdfiglet/tree/master/fonts) and
[`unused-fonts/`](https://github.com/arf-io/tdfiglet/tree/master/unused-fonts).
`nt_tdf_decode` reads all 1198 files (3711 fonts), descenders included; tdfiglet is a quick
way to look through the collection before loading a font here.
[Assets](docs/areas/assets.md)

Use `nocturne/panel_transform.h` to move, scale and rotate offscreen content
through fixed clips and animated masks. [Panel projection contract](docs/CONTRACTS.md#panel-projection-and-transitions) ·
[Panel transition recipes](docs/PANEL-RECIPES.md)

Use `nocturne/text_paint.h` to paint spans onto a clipped surface. Use
`nocturne/content.h` for caller-supplied cells and image textures, and
`nocturne/present.h` to send a frame to a host. The installed presentation
consumer moves a retained Unicode text layer through a viewport and
draws a braille line. With tmux available, the presentation gate builds
the consumer from a relocated installation and captures both placements
from real terminal output.

```sh
python3 tools/check_presentation.py build
```

Use `<nocturne/binding.h>` to apply typed inputs and computed values to
stock or custom component properties. A binding prepares every target
before committing the changes, and a removed component makes its graph
stale. [Binding contract](docs/CONTRACTS.md#typed-properties-and-explicit-bindings) ·
[Installed binding consumer](tests/consumer/binding.c)

Use `<nocturne/style.h>` to resolve state, role, ancestry and Unicode
text selectors. Apply matching values to chosen component properties or
paint foreground and background rules over logical text regions.
[Stylesheet contract](docs/CONTRACTS.md#stylesheets-states-and-text-regions) ·
[Installed style consumer](tests/consumer/style.c)

Use `<nocturne/event_rules.h>` in a component event callback to match the
event and routing phase, test a predicate against typed properties, and
derive application intent fields. Drain typed and byte intents from the
same tree queue. [Event rules contract](docs/CONTRACTS.md#event-rules-and-typed-intents) ·
[Installed event rules consumer](tests/consumer/event_rules.c)

Use `<nocturne/property.h>` to apply explicit atomic assignments,
`<nocturne/schedule.h>` for deadline-ordered batches and mount-scoped
intent receivers, and `<nocturne/state.h>` to capture and restore versioned
property snapshots. [Scheduling contract](docs/CONTRACTS.md#scheduled-batches-and-scoped-subscriptions) ·
[Snapshot contract](docs/CONTRACTS.md#versioned-property-snapshots) ·
[Installed state update consumer](tests/consumer/state_update.c)

Use `<nocturne/plot.h>` for bars, pie and donut charts, scatter and line
plots, independent edges, and signed fixed-point digits. The mount owns
its data and uses the component's assigned viewport. [Plot contract](docs/CONTRACTS.md#plot-and-numeric-components) ·
[Installed plot consumer](tests/consumer/plot.c)

Use `<nocturne/graph.h>` with `Nocturne::graph` to arrange caller-supplied
nodes and edges in layered, radial or force-directed layouts. The mounted
view supports pinning, Unicode labels and selection by stable ID.
[Graph contract](docs/CONTRACTS.md#graph-layout-and-mounted-graph-view) ·
[Installed graph consumer](tests/consumer/graph_workflow.c)

Use `<nocturne/window.h>` for floating, docked and animated panels, and
`<nocturne/notification.h>` for expiring notifications and persistent
status cards. Windows can host ordinary components or a caller-authored
panel content provider, and `<nocturne/window_transition.h>` gives 43 stock
transitions by name for a window to enter and leave, and
`<nocturne/window_background.h>` 15 animated backgrounds, a palette and glass.
[Window contract](docs/CONTRACTS.md#window-workspace-and-panel-content-providers) ·
[Notification contract](docs/CONTRACTS.md#notifications-and-persistent-status-cards)

Use `<nocturne/pattern_material.h>` for 24 stock materials by name, ready
to install on any node: colours that move as channels in OKLCH, OKLab, HSL,
HSV, RGB or CMYK, and 12 integer pattern fields (plasma, aurora, moire,
chevrons, rings and more) each over a palette of its own.
[Stock material contract](docs/CONTRACTS.md#stock-materials-and-the-pattern-material) ·
[Installed pattern material consumer](tests/consumer/pattern_material.c)

Use `<nocturne/prompt_material.h>` for 16 stock prompt materials by name:
a whole prompt surface as data, from a prompt under twinkling stars to a
playground of menu, bars and an interference graph, with animated fields
at cell, half-block, shade or braille resolution, cursors and per-character
hue, laid out at any size around a typeable input row.
[Prompt material contract](docs/CONTRACTS.md#stock-prompt-materials-and-the-prompt-surface) ·
[Installed prompt look consumer](tests/consumer/prompt_look.c)

Use `<nocturne/particle.h>` for seeded emission, explicit-time particle
motion, bounded trails, and a mounted view with reduced-motion support.
[Particle contract](docs/CONTRACTS.md#seeded-particle-emission-motion-and-trails) ·
[Installed particle consumer](tests/consumer/particles.c)

Use `<nocturne/particle_effect.h>` for configurable bursts, nova,
glitter, rain, snow, embers, leaves, sparks and fireworks. Sample or draw
seeded visual branches at the same explicit caller time as other components.
[Effect contract](docs/CONTRACTS.md#visual-particle-recipes-and-branches) ·
[Installed effect consumer](tests/consumer/particle_effects.c)

Use `<nocturne/field.h>` to sample timed ripples and analytic waves for
motion or palette color, or draw the result into clipped cell backgrounds.
[Field contract](docs/CONTRACTS.md#optical-fields-ripple-trains-and-analytic-waves) ·
[Installed field consumer](tests/consumer/fields.c)

Use `<nocturne/weather.h>` (spatial) for 28 stock weathers by name, from
embers, sparks and rain to simulated snow that settles on a floor, 4 surface
fields and electrical arcs, each drawn by a layer view.
[Weather contract](docs/CONTRACTS.md#stock-weathers-surface-fields-and-electrical-arcs) ·
[Installed weather consumer](tests/consumer/weather.c)

Use `<nocturne/sky.h>` (spatial) for 6 stock sky fields by name, from a flat
background to plasma, caustics and contours, under a twinkling study
starfield or glyph stars that streak behind a moving camera, as backdrop
layers.
[Sky contract](docs/CONTRACTS.md#stock-skies) ·
[Installed sky consumer](tests/consumer/sky.c)

Use `<nocturne/stage_background.h>` (spatial) for 12 stage backgrounds by
name, one per pattern kind: an integer pattern field with ripples spreading
from impulses, under a twinkling star and nova lattice, in half blocks,
whole cells or braille, as backdrop layers. Use
`<nocturne/color_reduction.h>` to show any screen as a 16-colour or
256-colour terminal would, or in a palette of its own, as a frame
post-process or a node that reduces its tree while it is mounted.
`<nocturne/widget_look.h>` gives any widget four named looks: a hue
travelling along a rule, a hue for each digit segment, bars that brighten
as they grow and a breathing fill, each also a stock scene callback.
[Widget looks](docs/CONTRACTS.md#widget-looks) ·
[Installed widget look consumer](tests/consumer/widget_look.c)

`<nocturne/stage_look.h>` adds the stage's colour animations as a paint
(integer HSV, a palette walked along the glyphs, fixed-point OKLCH, with a
dim and a 1.6 s pulse) and its four-by-five block digit face.
[Stage backgrounds](docs/CONTRACTS.md#stage-backgrounds) ·
[Stage inks](docs/CONTRACTS.md#stage-inks-and-the-stage-digit-face) ·
[Colour reductions](docs/CONTRACTS.md#colour-reductions) ·
[Installed stage background consumer](tests/consumer/stage_background.c) ·
[Installed colour reduction consumer](tests/consumer/color_reduction.c)

Use `<nocturne/deposit.h>` to aggregate timed contacts into
cell piles and release seeded particles from them. The Aurora Survey
consumer composes fields, particles and moving Unicode text with an
editor, a selectable graph and a plot in a live terminal.
[Deposit contract](docs/CONTRACTS.md#deposits-tiles-and-re-emission) ·
[Composed consumer](tests/consumer/visual_terminal.c)

## Install and consume

```sh
cmake --install build --prefix "$PWD/install"
```

A separate project's `CMakeLists.txt` can use:

```cmake
find_package(Nocturne 2.2 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE Nocturne::nocturne)
```

Configure that project with `-DCMAKE_PREFIX_PATH=/absolute/path/to/install`.
The package contains public headers, a static library, CMake metadata and the
SDK and Unicode licenses and the NOTICE file. It builds and installs from
this checkout alone.

For 3D vectors, affine transforms, paths, camera poses, projection, clipping,
picking, mesh rendering, surface poses and swept contact queries, request
the `spatial` component and link
`Nocturne::spatial`.

```cmake
find_package(Nocturne 2.2 CONFIG REQUIRED COMPONENTS spatial)
target_link_libraries(my_app PRIVATE Nocturne::spatial)
```

Configure the SDK with `-DNOCTURNE_BUILD_SPATIAL=OFF` to omit that extension.
[Spatial contract](docs/CONTRACTS.md#spatial-transforms-paths-and-cameras)
· [Mesh and raster example](tests/consumer/spatial_mesh.c)
· [Surface motion and contact example](tests/consumer/spatial_surface.c)
· [Model Bench terminal example](examples/model-bench/README.md)

For waves, channel flow, thickness, spray, and water, foam and heat transport, include
`<nocturne/simulation.h>`. Request the `simulation` CMake component
and link `Nocturne::simulation`. Simulation can be disabled with
`-DNOCTURNE_BUILD_SIMULATION=OFF`. It depends on the spatial extension.
[Simulation contract](docs/CONTRACTS.md#water-waves-channel-flow-and-spray)
· [Flow consumer](tests/consumer/surface_flow.c)
· [Transport consumer](tests/consumer/surface_transport.c)

To verify installation with fresh C and C++ consumers in a temporary directory:

```sh
python3 tools/check_install.py build
```

The real terminal example can be checked in a pseudo-terminal for normal
completion and interrupted cleanup with `python3 tools/check_terminal.py`.

To run native contract checks with address and undefined-behavior sanitizers:

```sh
cmake -S . -B build-sanitize -DNOCTURNE_SANITIZE=ON
cmake --build build-sanitize
ctest --test-dir build-sanitize --output-on-failure
```

## Custom components

`<nocturne/component.h>` exposes mounted state, explicit updates and
deadlines, child measurement and placement, and transactional frame
publication. Consumer components use the same callbacks throughout the
tree. See the [installed C consumer](tests/consumer/component.c) for an
animated component, and the [component contract](docs/CONTRACTS.md#component-tree-and-publication)
for ownership and error behavior.

Use `<nocturne/layout.h>` for row, column and stack layout,
`<nocturne/viewport.h>` for clipped scrolling and anchors, and
`<nocturne/widgets.h>` for labels, panels and rules. The installed consumer
rearranges the same components in two layouts and links its custom indicator
as a separate translation unit. [Installed composition](tests/consumer/composition.c)

On POSIX, link `Nocturne::posix_host` and include `<nocturne/posix_host.h>`
to let the adapter own a tty. Open the host with the terminal capabilities
and your clock's starting time, call `nt_posix_host_step` from your event
loop, and close the host before handing the terminal back. A step drives
component updates, key and pointer dispatch, terminal resize, and rendering.
Use the same portable tree and frame APIs with a different host if your
application already owns the terminal. [POSIX host contract](docs/CONTRACTS.md#posix-terminal-host)

To show the same tree in a browser, link `Nocturne::web_host` and include
`<nocturne/web_host.h>`. It listens on 127.0.0.1 only, prints nothing, and
admits a browser that opens the address `nt_web_host_url` returns. It can
drive the tree alone or mirror a terminal host. [Web host contract](docs/CONTRACTS.md#web-host),
[web host page](docs/areas/web-host.md)

To show the tree in a window, link `Nocturne::gtk_host` (built where GTK 4
is found) and include `<nocturne/gtk_host.h>`. The window takes keyboard,
pointer, wheel, focus, resize and close input back, and can drive the tree
alone or mirror a terminal or a browser host; you call `nt_gtk_host_step`
from your own loop. [GTK host contract](docs/CONTRACTS.md#gtk-host),
[GTK host page](docs/areas/gtk-host.md)

To show it in a native window as well, link the app kit (`NocturneKit::kit`,
built from `apps/kit` with GTK 4 when `pkg-config` finds it). The same
executable then runs in a terminal (`--tui`), a window (`--gui`), both at
once, browsers (`--serve`, `--web-only`) or headless, and the window shows
the cells the terminal shows. The kit links GTK itself and does not use
`Nocturne::gtk_host`. [Window harness page](docs/areas/window-harness.md)

`nt_posix_terminal_probe` suggests color, glyph and input settings for the
available descriptors. When output is redirected, use the reported capabilities
with `NtAnsiPresenter` to emit plain text. The installed profile consumer shows
both paths, with an explicit motion preference. [Capability and fallback example](tests/consumer/terminal_profile.c)

Use `<nocturne/editor.h>` for an owned editor buffer with grapheme-aware
selection, movement and replacement. Create a layout from the buffer to
map clicks and caret positions in wrapped or bidirectional text.
[Editor contract](docs/CONTRACTS.md#editor-buffer-and-grapheme-selection) · [Installed editor consumer](tests/consumer/editor.c)

Set editor limits to use undo and submitted history. Pass a caller-owned
key map to bind commands and optionally share a register bank across
editors. Text and paste input also work with an empty key map.
[Undo and history contract](docs/CONTRACTS.md#editor-undo-and-submitted-history) · [Key-map and register contract](docs/CONTRACTS.md#opt-in-editor-key-maps-and-registers)

Mount buttons, items, choices, and indicators through `<nocturne/controls.h>`.
Drain typed changes with `nt_control_event_decode` and keep application actions
in the consumer. Mount an editor view in a panel for framed input, or use a
read-only buffer for a scrollable reader.
[Basic controls contract](docs/CONTRACTS.md#basic-controls-and-typed-intents) · [Installed controls consumer](tests/consumer/controls.c)

Build and run Field Log against the installed SDK to try editable input,
keyboard focus, a selectable list, progress, a scrollable reader and
an animated custom component.
[Quickstart](docs/QUICKSTART.md) · [Control reference](docs/CONTROL-REFERENCE.md) · [Custom component tutorial](docs/CUSTOM-COMPONENT.md)

## Contributing

People and agents are both welcome. [CONTRIBUTING.md](CONTRIBUTING.md) says
what a pull request needs: tests that show the change works and tests that
show it refuses bad input, at least 70% line coverage of what changed, and
a green run of the checks. [LLMs.md](LLMs.md) is a guide for language
models making screens, components and effects with the SDK.
[AGENTS.md](AGENTS.md) and [CLAUDE.md](CLAUDE.md) are working instructions
for agents in this repository. [skills/](skills/README.md) holds the same
knowledge as agent skills, split by task and installed with the SDK. Report bugs at
<https://github.com/arf-io/nocturne-sdk/issues>. The licence is
[Apache License 2.0](LICENSE.md).

## SDK documentation

- [Installation and compatibility](docs/COMPATIBILITY.md)
- [Component catalog](docs/COMPONENTS.md)
- [JSON scene layer](docs/SCENE.md)
- [Component packs](docs/PACKS.md)
- [Reference by area](docs/areas/README.md)
- [Public contracts](docs/CONTRACTS.md)
- [Language bindings](docs/BINDINGS.md)
- [Release builds and package contents](docs/RELEASES.md)
- [Identifiers renamed in ABI 2](docs/ABI-2-RENAMES.md)
