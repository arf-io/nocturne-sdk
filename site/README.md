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
| `/` | The front: a wordmark and running exhibits, then the page | `apps/front` as WebAssembly, `site/pages.mjs` |
| `/gallery/` | The Gallery, in the whole window | `apps/gallery` as WebAssembly |
| `/studio/` | The Studio, in the whole window | `apps/studio` as WebAssembly |
| `/docs/…` | The documentation | the repository's Markdown, listed in `DOCS` in `site/pages.mjs` |
| `/catalogue/`, `/workshop/` | Every catalogue entry live; the scene composer | `tools/gallery/build.mjs pages` |

Nothing on the site is a recording of the SDK except the two Switchyard
clips. The front, the Gallery and the Studio are the C programs under
`apps/`, compiled for wasm32-wasi with `apps/kit/nk_web.c` as their run
loop, and `site/src/js/host.mjs` is the page's half: a small WASI host, the
frame loop, and the browser's input turned into SDK events. A program that
writes a file (the Studio saving or exporting) hands the page a download.

The Studio keeps its library in the browser's IndexedDB (a library an
earlier page kept in localStorage is moved there). On `/studio/`, a
Wavefront OBJ file chosen with "open a model" or dropped on the stage is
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

## Parts

- `build.mjs`: the build. `pages.mjs`: what each page says and the shell
  they share. `markdown.mjs`: the Markdown renderer for the documentation
  (no packages). `highlight.mjs`: colour for code.
- `src/js/host.mjs`: one application on one canvas. `src/js/site.mjs`:
  starts the stages as they near the viewport, the code tabs, the Studio's
  demonstration. `src/site.css`: the colours are the app kit's Velvet
  Circuitry story.
- `test/markdown.test.mjs`: `node --test site/test/`.
  `test/shots.mjs`: screenshots of every page in headless Chrome, and a
  failure if a page logs an error.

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
