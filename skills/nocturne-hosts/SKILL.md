---
name: nocturne-hosts
description: Puts a Nocturne component tree or scene in front of a person, in a terminal, a native window, a web page or headless, and chooses the language binding to do it from. Load it when writing or debugging a host loop (clock, input, presentation, restoring the terminal), handling colour, glyph, width and motion fallbacks, building the WebAssembly pages, or choosing between C, Rust, Python, Go and TypeScript.
---

# Nocturne hosts

A host is the code between a Nocturne tree and the world. The SDK never
reads a clock, a terminal, a window or a socket; it turns time and events
into a frame of cells. The host supplies the time and the events, decides
the size, and shows the frame. Because the frame is only cells (a glyph, a
foreground and a background each), one tree serves a terminal, a web page,
a native window, and a headless run that writes the cells to a file.

Building the SDK and looking at a frame: [nocturne](../nocturne/SKILL.md).

## The contract

Read from `component.h`, `scene.h`, `frame.h`, `present.h`, `event.h` and
`input.h`; [references/host-contract.md](references/host-contract.md) has
the detail.

- **The application owns the clock.** It passes microseconds from a
  monotonic clock, never earlier than the last value, to `nt_tree_tick` or
  `nt_scene_advance`. Headless, the clock is a frame counter.
- **The host chooses the size.** `nt_tree_publish(tree, size)` or
  `nt_scene_render(scene, size, &frame)` lays out and paints at that many
  cells. A resize is a new size on the next frame.
- **Input goes in normalized.** Keys, text, paste, pointer, wheel, focus,
  cancel and resize are `NtEvent` records, dispatched with
  `nt_tree_dispatch` or, for a scene, `nt_scene_dispatch`. A terminal's
  bytes become events through the input decoder.
- **The frame comes out as cells.** `nt_frame_cell` reads one cell. A
  frame sink (`NtFrameSink`, `nt_frame_present`) or your own drawing code
  turns it into escape sequences, canvas calls or toolkit drawing.
- **The host chooses the policies.** Colour depth, glyph support, width
  policy and `NT_MOTION_FULL` or `NT_MOTION_REDUCED` are the host's
  decisions, passed in; the SDK draws to them.

## Choosing the host

| Put it | When | What `main` gives you | Open |
|---|---|---|---|
| in a terminal | a tool, a dashboard, anything run from a shell or over SSH | the POSIX host (`posix_host.h`): raw mode, alternate screen, decoding, resize, differential presentation, signal-safe restore; the Windows console host (C only, from its docs) | [terminal.md](references/terminal.md) |
| in a web page | a demonstration, documentation, the Gallery | the SDK compiled to wasm32-wasi with the page as host: `apps/kit/nk_web.c` + `site/src/js/host.mjs`, and `gallery/wasm` + `gallery/web/`. The native web host (`web_host.h`, `Nocturne::web_host`) serves a tree to browsers on a loopback address | [web.md](references/web.md) |
| in a native window | a desktop application, or a terminal program with a linked window | no GUI code; the frame and event API, and two drawing hosts to copy (the canvas and `cells2png.py`) | [window.md](references/window.md) |
| nowhere (headless) | tests, CI, pictures, recordings, an agent looking at its work | `--dump`, `--script`, `--record` on the runner and the applications; `cells2png.py`, `record.py` | [headless.md](references/headless.md) |

Every host should also have the headless mode: it is how you, a test and
another language check the same cells.

A scene document is the screen as data: the same commands give the same
cells in every binding and every host. A host for a scene keeps its own
small tree with one stage component that projects the scene's frame and
passes events to `nt_scene_dispatch`; `apps/players/c/nocturne_app.h` is
that host in one header.

## Choosing the language

[references/bindings.md](references/bindings.md) has the packages, the
typed and raw layers, and which hosts each reaches. In short:

- **C** for the terminal hosts fully typed, the Windows console host, the
  app kit (one program for terminal, page and headless), and paint code
  with no language boundary.
- **Rust** for a typed `Scene` with `Drop` and panics caught at the FFI
  boundary; the POSIX host only through `nocturne::raw`.
- **Python** for feeds, tools and tests; the POSIX host through
  `nocturne.raw`, closed in `finally`.
- **Go** for its typed component API; its `Scene` does not lend its tree,
  so the Go player writes its own terminal code.
- **TypeScript** for the web; the JavaScript side owns all I/O.

The players (`apps/players/<language>`) play the same exhibit and must
write the same dump: build yours, `cmp` against `nocturne-play`, and you
know the binding, the clock and the feed agree. Here the Rust and Go
players matched the C player byte for byte.

## Traps

- **Terminal not restored.** The POSIX host restores the terminal on
  close, on a caught `SIGINT`, `SIGTERM`, `SIGHUP` or `SIGQUIT`, and on a
  failed step. It does not on a crash, `abort()`, `kill -9`, or a return
  from `main` without `nt_posix_host_destroy`. In a binding, close it in
  `Drop`, `finally` or `defer`.
- **Ctrl+C is a key.** The host turns off the terminal's signal keys, so
  Ctrl+C, Ctrl+Z and Ctrl+\ arrive as key events. Handle a quit key, or
  nothing quits.
- **The clock on the wrong side.** Reading time inside a component, a
  formula or a feed makes headless runs differ from live ones and breaks
  every comparison. Take time once per frame in the host and pass it down.
- **Assuming truecolour.** The probe gives truecolour only for `COLORTERM`
  `truecolor`/`24bit` or a `-direct`/`-truecolor` `TERM`; `xterm-256color`
  is indexed and needs a palette (open refuses indexed colour without
  one); `TERM=xterm` or `NO_COLOR` is monochrome. Preview with a
  `color-reduction` node. A locale spelt `UTF_8` turns UTF-8 off and every
  non-ASCII glyph becomes `?`.
- **Measuring glyph widths by hand.** Use `nt_glyph_measure` with the same
  `NtWidthPolicy` the presenter has; a glyph whose width disagrees is
  drawn as `?`. Never use `wcwidth`, string length or a font's advance.
- **Handing a scene's tree to the host.** `nt_tree_dispatch` on the scene's
  tree skips the scene's events, and `nt_scene_restore` replaces that tree.
  Use a stage.
- **Machine data in a page.** A page has no machine to read. Show made-up
  data only as made-up, as Tidewatch does ("a made-up machine").
- **Focus before the first frame.** `nt_tree_set_focus` before the first
  publish returns `NT_RESULT_INVALID_ARGUMENT`. Focus after a frame.

## Checking a host

1. Headless: write a dump at a fixed time and size, render it with
   `tools/render/cells2png.py` and look at it at 80x24, 120x36 and 200x56.
2. Compare: the same document and time through `build-scene/scene_json
   --dump` (or the C player) must give the same file; `cmp` it.
3. Live: run it inside a private tmux server, capture the pane, send the
   quit key and a `kill -TERM`, and check `#{alternate_on} #{cursor_flag}`
   goes from `1 0` to `0 1` ([terminal.md](references/terminal.md)).

[examples/](examples/README.md) has two documents for these checks and
two small C hosts that build against an installed SDK: a terminal host
with a headless mode, and a program that draws a frame's cells itself.

## References

| Open | When you are |
|---|---|
| [host-contract.md](references/host-contract.md) | writing any host loop; reading a frame; building events; deciding between a tree and a scene |
| [terminal.md](references/terminal.md) | using the POSIX or Windows console host, redirected output, tmux or SSH, or the repository's terminal checks |
| [fallbacks.md](references/fallbacks.md) | handling colour depth, missing glyphs, ASCII forms, width policy or reduced motion |
| [web.md](references/web.md) | building or changing the WebAssembly pages, or writing a page host |
| [window.md](references/window.md) | drawing cells with a GUI toolkit |
| [bindings.md](references/bindings.md) | choosing or setting up a language package, or comparing players |
| [headless.md](references/headless.md) | writing dumps, pictures, scripts or recordings |

What was run and what was read: the POSIX host, tmux, the web builds and
tests, and the Rust and Go players were run on macOS arm64 at this commit.
Linux was not available; the Windows console host is described from
`docs/WINDOWS-HOST.md` and its header, and was not run.

## Related skills

- [nocturne](../nocturne/SKILL.md): building the SDK, looking at frames,
  which skill to load.
- [nocturne-screens](../nocturne-screens/SKILL.md): what goes in the
  document a host shows.
- [nocturne-live-data](../nocturne-live-data/SKILL.md): feeds, values and
  replay, the data side of a host loop.
- [nocturne-effects](../nocturne-effects/SKILL.md) and
  [nocturne-components](../nocturne-components/SKILL.md): what the tree is
  made of.
- [nocturne-contributing](../nocturne-contributing/SKILL.md): changing a
  host in the SDK itself, with its tests.
