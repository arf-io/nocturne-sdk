# Exhibits

An exhibit is one real, usable screen. It hangs in the Gallery, and it is
the unit the Studio opens and exports.

```
apps/exhibits/<id>/
  scene.json   the document: scene commands over the SDK's components
  feed.c       its ExhibitSpec, its live data, and any formulas it registers
  feed.rs  feed.go  feed.py  feed.ts  feed.wasm.mjs   the same feed, per language (placard)
apps/exhibits/ORDER   what hangs, one id per line, in order
```

`<id>` is lowercase letters, digits and underscores. Adding a directory and
a line to `ORDER` is all it takes; the build embeds the document and the
sources and generates the list.

## The document

`scene.json` is `{"size": [columns, rows], "timeUs": N, "steps": [commands]}`,
the format `examples/scene-json` runs. Every command is in the SDK's scene
vocabulary ([docs/SCENE.md](../../docs/SCENE.md)); list the vocabulary with

```sh
build-scene/scene_json FILE --help-doc help.json      # every op and field
build-scene/scene_json apps/exhibits/<id>/scene.json --time 2000 --dump out.cells
python3 tools/render/cells2png.py out.cells out.png --cell 9x19
```

Rules that keep a document usable everywhere:

- **It must lay out at any size** from 72 x 22 to 240 x 70: the hall shows it
  small and stepping in gives it the window. Use `box` rows and columns
  with `growColumns`/`growRows` and bounded side columns, never absolute
  positions. Render at 80x24, 120x36 and 200x56 before calling it done.
- **Data and formulas stay apart.** Colours, glyphs, ramps and timings are
  fields. Anything computed per cell or per frame is a callback the feed
  registers by name with `nt_scene_register_callback`.
- **Time comes from the scene.** Animate with `{"expression": {"time": "s"}}`,
  text effects, particle emitters, rule patterns and paint tracks, or from
  the feed. Never from a wall clock inside a formula.

## The feed

`feed.c` defines `const ExhibitSpec exhibit_<id>` (see
[signal/feed.c](signal/feed.c)). Its `feed(exhibit, now)` runs before every
frame with the scene's own time and sends commands with
`exhibit_command(exhibit, "<json>", ...)`. A command for an existing `id`
merges into the element, so a feed sends only what changed. Throttle to
what the data needs (10 Hz is plenty for a chart) with `exhibit->last_feed`.

`open` runs before the document loads: register callbacks and allocate
`exhibit->data` there; free it in `close`. Real data (the system, files, a
clock) is read in the feed, never faked when the real thing is available.

Run one exhibit without the hall:

```sh
cmake -S apps -B build-apps -DCMAKE_PREFIX_PATH=$PWD/install && cmake --build build-apps
build-apps/gallery/nocturne-gallery --exhibit <id> --inside                 # in a terminal
build-apps/gallery/nocturne-gallery --exhibit <id> --inside --size 120x36 --seconds 3 --dump out.cells
build-apps/gallery/nocturne-gallery --exhibit <id> --inside --script steps.txt   # wait/key/text/click/drag/dump
NK_TRACE=1 ...                                                                 # print refused commands
```

## The look

Nocturne is movement and colour first: a quiet dark room in which light,
type and data move. An exhibit is judged by its rendered frames.

- **One colour story per exhibit**, named in its spec. Use only that
  story's colours (hex below), at most three accents on screen at once,
  and keep large areas at `ink`/`deep`. Type has four weights: `faint`
  for furniture, `dim` for labels, `text` for content, `bright` for the
  one thing that matters.

  | story | ink | deep | raised | line | faint | dim | text | bright | a | b | c | d | e |
  |---|---|---|---|---|---|---|---|---|---|---|---|---|---|
  | `NK_STORY_VELVET` | 0c0d16 | 11121d | 191a2a | 2a2b42 | 3c3e5a | 6d6f90 | b7b8d2 | eeedf8 | 647795 | af88bb | 69a9a5 | b89477 | 7f73ad |
  | `NK_STORY_TIDAL` | 061118 | 0a1921 | 0f232e | 1b3845 | 2d505e | 5a8491 | a7cbd2 | e6f6f5 | 3a7d9c | 59b8b0 | 8fd6c2 | d9c08a | 4d6fa3 |
  | `NK_STORY_COPPER` | 110c0a | 19120f | 231914 | 3a2a21 | 574132 | 92725b | d6baa4 | f7ece2 | b5653a | d99a5b | e7c88f | 7fa39a | 8d5a6b |
  | `NK_STORY_PEARL` | 0d0e11 | 131519 | 1b1e24 | 2f333b | 464b56 | 7b8290 | c3c8d2 | f4f5f8 | 9aa7c7 | d7b9c9 | bfd8d2 | e3d3b0 | a99fc9 |

  good `7fd1a6`, warn `e2b46a`, bad `e07a86`.
- **Space is a material.** One-cell margins inside panels, a blank row
  between groups, titles in letter-spaced capitals (`"S I G N A L"`),
  labels in small capitals on the frame (`" THROUGHPUT "`). Rounded frames
  in `line`, never bright borders. No boxes inside boxes inside boxes.
- **Subcell first.** Lines and curves in braille, bars and gradients in
  half blocks and eighths, big numbers in `digits`, lettering in `tdf-text`
  or `outline-text`. Plain ASCII art is the look of 1985; avoid it.
- **Everything arrives.** Text inks in (`text-effect`), charts reveal
  (`reveal`), values glide rather than jump. Motion is slow and continuous;
  nothing blinks, flashes or bounces for attention.
- **It works.** Keys and the pointer do what the hint row says. Focus is
  visible. An empty or loading state is designed, not accidental.
