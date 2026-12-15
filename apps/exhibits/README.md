# Exhibits

An exhibit is one real, usable screen. It hangs in the Gallery, and it is
the unit the Studio opens and exports.

```
apps/exhibits/<id>/
  scene.json   the document: scene commands over the SDK's components
  feed.c       its ExhibitSpec, its live data, and any formulas it registers
  feed.rs  feed.go  feed.py  feed.ts  feed.wasm.mjs   the same code, per language, which the Gallery shows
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

## The code that supplies the data

`feed.c` defines `const ExhibitSpec exhibit_<id>` (see
[signal/feed.c](signal/feed.c)). Its `feed(exhibit, now)` runs before every
frame with the scene's own time and sends commands with
`exhibit_command(exhibit, "<json>", ...)`. A command for an existing `id`
merges into the element, so a feed sends only what changed. Throttle to
what the data needs (10 Hz is plenty for a chart) with `exhibit->last_feed`.

`input(exhibit, event)`, when set, sees every event before the scene does
and returns true to keep it from the scene: for keys a screen binds
whatever element has the focus (page up and down in a room whose prompt
holds the focus). It runs between frames, so it records what it wants and
the feed sends the commands with the scene's time.

`open` runs before the document loads: register callbacks and allocate
`exhibit->data` there; free it in `close`. Real data (the system, files, a
clock) is read in the feed, never faked when the real thing is available.

Every exhibit here is Featured: the site's front page hangs two of them at a
time, drawn by lot, and changes one every so often (`apps/front`). An exhibit
that should not be shown there says `.not_featured = true`.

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
  | `NK_STORY_EMBER` | 140b0c | 1c1012 | 27161a | 402429 | 5e383e | 9a6a70 | dcc0c2 | fbeeee | c8553d | e08a4f | f0c27b | 8fb3a6 | a45a7a |
  | `NK_STORY_MOSS` | 0b100c | 10170f | 172117 | 273826 | 3d543b | 6f8c6a | bdd2b6 | eef6ea | 6f9a5b | a9c46c | d8cf8a | 6aa7a0 | 9a86b8 |
  | `NK_STORY_DUSK` | 100c16 | 17111f | 21192c | 382a48 | 54416a | 8b77a6 | cfc2e2 | f6f0fc | 8f6fc2 | d07fa8 | f0a98a | 6fa3c9 | b9a4e8 |
  | `NK_STORY_FROST` | 0a0e14 | 0e141c | 141c27 | 223042 | 34485f | 6884a3 | b9cde2 | f0f6fc | 6fa8dc | 9fc9e8 | d8e8f2 | 8fd0c4 | a3a0dc |

  The stories are the SDK's page palettes (`<nocturne/page_palette.h>`).
  Write colours as these hex values: when a visitor picks another palette
  in the hall, every one of them is redrawn as the same role of that
  palette (a colour that is not a role stays as it is, and a colour sent as
  a number is never recoloured).

  good `7fd1a6`, warn `e2b46a`, bad `e07a86` (velvet; each palette has its own).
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
