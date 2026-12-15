# The Nocturne site

The project's web pages, built into `dist-site/` as static files.

```sh
node site/build.mjs                     # everything
python3 -m http.server -d dist-site     # then open http://localhost:8000/
```

The first run needs [zig](https://ziglang.org) for the WebAssembly builds
(`tools/wasi/toolchain.cmake`), CMake and Node 22 or newer. Later runs can
name only the steps that changed: `sdk`, `apps`, `catalogue`, `pages`.

## What is on it

| Address | What it is | Where it comes from |
|---|---|---|
| `/` | The front: a wordmark over a sky, and the Gallery's exhibits one at a time, running, then the page | `apps/front` and `apps/players/c` as WebAssembly, `site/pages.mjs` |
| `/gallery/` | The Gallery, in the whole window | `apps/gallery` as WebAssembly |
| `/studio/` | The Studio, in the whole window | `apps/studio` as WebAssembly |
| `/docs/…` | The documentation | the repository's Markdown, listed in `DOCS` in `site/pages.mjs` |
| `/catalogue/`, `/workshop/` | Every catalogue entry live; the scene composer | `tools/gallery/build.mjs pages` |

Nothing on the site is a recording of the SDK. The front, the Gallery and the Studio are the C programs under
`apps/`, compiled for wasm32-wasi with `apps/kit/nk_web.c` as their run
loop, and `site/src/js/host.mjs` is the page's half: a small WASI host, the
frame loop, and the browser's input turned into SDK events. A program that
writes a file (the Studio saving or exporting) hands the page a download.

The Studio keeps its library in the browser's IndexedDB (a library an
earlier page kept in localStorage is moved there). On `/studio/`, a
Wavefront OBJ file chosen with "open a file" or dropped on the stage is
written into the program's files as `/models/<name>` and its path pasted
into the Studio, as a terminal pastes the path of a dragged file; the file
is kept in IndexedDB and handed to the Studio again after a reload. Nothing
is sent anywhere with it.

TheDraw fonts of the [tdfiglet](https://github.com/arf-io/tdfiglet)
collection are not part of the site. When a visitor picks one in the Studio
(for example `fonts/fraktur.tdf`), the page fetches that one file from
GitHub's raw file host and keeps it in IndexedDB beside the library. For
that, and only that, the Studio page's Content-Security-Policy is
`connect-src 'self' https://raw.githubusercontent.com`: no other host can be
reached, and every other page keeps `connect-src 'self'`. `node site/test/studio-files.mjs dist-site` serves the built site itself,
with a local stand-in for the raw file host, and checks the export, the model
harness, the reload, the font fetch and the policy.

## The top of the front page

The front is a terminal program, and in a terminal it draws its sky and its word in cells and runs two exhibits beside
each other. On the page it keeps its text in cells and hands over the rest as numbers, so that the page can draw it at
the screen's own pixels:

| The page says | The program hands over | The page draws |
|---|---|---|
| `sky` | the camera, the stars, the haze's colours (`apps/kit/nk_sky.h`) | the haze on a mesh, each star with its streak |
| `word` | the strokes, when the pen comes to each, the light on them, the lights on the sky (`apps/front/page.c`) | fine dots on a smooth outline |
| `screens` | where each exhibit hangs, which it is, how far it has come in (`apps/kit/nk.h`) | `nocturne-play ID`, in a thread of its own, at that place |

The page says so in the program's environment before it starts (`NK_DRAWS="sky word screens"`), and the program asks with
`nk_app_draws`. `nk_app_part` hands over a part's numbers; the page reads them with `nw_part` and is told by
`nw_part_version` when they have changed. A program that is told nothing draws everything itself.

Nothing is sent or drawn that has not changed. `nw_changed` says which cells of a frame differ from the frame before, and
only those go to the graphics card. The stars, the haze's colours and the strokes go there when the window or the colours
change. What moves in every picture is the sky, and for that the program hands over a few hundred bytes.

One exhibit runs at a time: the one in the middle. One at the side runs until it has drawn itself, for three seconds of
its own clock, and again while it moves to the middle or away. An exhibit is started with `NK_PACE=display` in its
environment, and takes a step for every picture the display shows; `nk_app_step` is how it asks. Time comes from the
page's clock in every program, so a slow machine shows fewer pictures of the same motion.

Where the browser has no WebGL2 the page says only `screens`: the program draws its sky and its word in cells, and each
exhibit lies over it on a canvas of its own. Adding `?renderer=2d` to the address shows that. Where it has no module
workers the exhibits run in the page. Without scripts the hero is text.

## Parts

- `build.mjs`: the build. `pages.mjs`: what each page says and the shell
  they share. `markdown.mjs`: the Markdown renderer for the documentation
  (no packages). `highlight.mjs`: colour for code.
- `src/js/front.mjs`: the top of the front page. `src/js/layers.mjs`: its
  canvas, drawn with WebGL2. `src/js/player.mjs`: an exhibit in a thread of
  its own.
- `src/js/host.mjs`: one application on one canvas. `src/js/files.mjs`: the
  files it reads and writes, and the ones the browser keeps. `src/js/site.mjs`:
  starts the stages as they near the viewport, the code tabs, the Studio's
  demonstration. `src/site.css`: the colours are the app kit's Velvet
  Circuitry story.
- `test/markdown.test.mjs`: `node --test site/test/*.test.mjs`.
  `test/shots.mjs`: screenshots of every page in headless Chrome, and a
  failure if a page logs an error.
- `test/front-program.mjs`: what the front hands the page, counted, with no
  browser. `test/sky.mjs`: the page's sky against the one the program draws in
  cells. `test/front-page.mjs`: the top of the front page as a visitor uses
  it. `test/hero.mjs`: what the top of the front page costs to open and to
  draw, and pictures of it at eleven sizes.

## Addresses that change with the content

The build asks for each program (`wasm/*.wasm`), each script and the
stylesheet by a hash of its content (`?v=…`), so a browser that kept an
earlier build fetches the new one and never runs one build's script
against another build's program. The pages themselves keep their
addresses.

## Publishing

`dist-site/` uses only relative addresses, so it can be served from any
path. For GitHub Pages, publish its contents as the `gh-pages` branch (it
carries a `.nojekyll`), and set Pages to serve that branch.
