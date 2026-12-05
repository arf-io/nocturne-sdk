// The site's pages: what each says, and the shell they share.
const SOURCE = 'https://github.com/arf-io/nocturne-sdk';
const ADDRESS = 'https://arf-io.github.io/nocturne-sdk/';
const e = s => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');

// The documentation: every page is a Markdown file in the repository,
// rendered as it is. To add one, name it here.
export const DOCS = [
    {name: 'Start', pages: [
        {slug: 'overview', source: 'README.md', title: 'Overview', line: 'What the SDK contains and what was built with it.'},
        {slug: 'quickstart', source: 'docs/QUICKSTART.md', title: 'Quickstart', line: 'Build Field Log, a small terminal application, step by step.'},
        {slug: 'install', source: 'docs/COMPATIBILITY.md', title: 'Install and compatibility', line: 'Prefixes, optional packages, supported platforms and setup problems.'},
        {slug: 'releases', source: 'docs/RELEASES.md', title: 'Release builds', line: 'The archives, what each holds and how they are made.'},
    ]},
    {name: 'Build', pages: [
        {slug: 'components', source: 'docs/COMPONENTS.md', title: 'Component catalog', line: 'Every stock component and the fields it takes.'},
        {slug: 'custom-component', source: 'docs/CUSTOM-COMPONENT.md', title: 'A custom component', line: 'Mount your own clock-driven component beside the stock ones.'},
        {slug: 'scene', source: 'docs/SCENE.md', title: 'Scene documents', line: 'The whole tree as JSON commands: values, expressions, triggers, schedules.'},
        {slug: 'packs', source: 'docs/PACKS.md', title: 'Component packs', line: 'Ready components with motion, palette colours and rules, placed by name.'},
        {slug: 'controls', source: 'docs/CONTROL-REFERENCE.md', title: 'Control reference', line: 'Buttons, lists, editors and the keys they answer.'},
        {slug: 'text-recipes', source: 'docs/TEXT-RECIPES.md', title: 'Text effect recipes', line: 'The text transitions, with the options that make each.'},
        {slug: 'panel-recipes', source: 'docs/PANEL-RECIPES.md', title: 'Panel transition recipes', line: 'Window and panel transitions as recipes.'},
    ]},
    {name: 'Languages', pages: [
        {slug: 'bindings', source: 'docs/BINDINGS.md', title: 'Language bindings', line: 'Go, Rust, TypeScript and Python over one native ABI.'},
        {slug: 'go', source: 'bindings/go/README.md', title: 'Go', line: 'The Go module.'},
        {slug: 'rust', source: 'bindings/rust/README.md', title: 'Rust', line: 'The Rust crate.'},
        {slug: 'typescript', source: 'bindings/typescript/README.md', title: 'TypeScript', line: 'The Node and WebAssembly package.'},
        {slug: 'python', source: 'bindings/python/README.md', title: 'Python', line: 'The Python package.'},
    ]},
    {name: 'Applications', pages: [
        {slug: 'exhibits', source: 'apps/exhibits/README.md', title: 'Writing an exhibit', line: 'A scene document and a feed: how a Gallery piece is made.'},
        {slug: 'catalogue', source: 'gallery/README.md', title: 'Catalogue and Workshop', line: 'The two single-file pages that play every catalogue entry.'},
        {slug: 'workshop-projects', source: 'gallery/PROJECT.md', title: 'Workshop projects', line: 'The project format the Workshop saves, loads and exports.'},
        {slug: 'catalog-vocabulary', source: 'catalog/README.md', title: 'Catalog command vocabulary', line: 'The catalogue\'s own commands over a scene, and how its documents replay.'},
        {slug: 'player-go', source: 'apps/players/go/README.md', title: 'Go player', line: 'Run an exhibit from Go.'},
        {slug: 'player-rust', source: 'apps/players/rust/README.md', title: 'Rust player', line: 'Run an exhibit from Rust.'},
        {slug: 'player-python', source: 'apps/players/python/README.md', title: 'Python player', line: 'Run an exhibit from Python.'},
    ]},
    {name: 'Examples', pages: [
        {slug: 'example-widget-sheet', source: 'examples/widget-sheet/README.md', title: 'Widget sheet', line: 'Every stock widget on one sheet.'},
        {slug: 'example-stage-sheet', source: 'examples/stage-sheet/README.md', title: 'Stage sheet', line: 'Stage widgets, status areas and scene backgrounds.'},
        {slug: 'example-mixed-materials', source: 'examples/mixed-materials/README.md', title: 'Mixed materials', line: 'Charts drawn over pattern materials.'},
        {slug: 'example-scenic-art', source: 'examples/scenic-art/README.md', title: 'Scenic art', line: 'Landscapes on the depth canvas.'},
        {slug: 'example-model-view', source: 'examples/model-view/README.md', title: 'Model view', line: 'A mesh from an OBJ file, lit and turning.'},
        {slug: 'example-model-bench', source: 'examples/model-bench/README.md', title: 'Model bench', line: 'Timing the 3D raster.'},
        {slug: 'example-camera-sky', source: 'examples/camera-sky/README.md', title: 'Camera and sky', line: 'Camera rigs, flight plans and skies.'},
        {slug: 'example-graph-3d', source: 'examples/graph-3d/README.md', title: 'Graph in space', line: 'A graph laid out and drawn in three dimensions.'},
        {slug: 'example-surface-flow-float', source: 'examples/surface-flow-float/README.md', title: 'Surface, flow and float', line: 'Water, flow, foam and floating bodies.'},
        {slug: 'example-surface-lab', source: 'examples/surface-lab/README.md', title: 'Surface lab', line: 'Surface simulation experiments.'},
        {slug: 'example-scene-gallery', source: 'examples/scene-gallery/README.md', title: 'Scene gallery', line: 'Composed screens from scene documents.'},
    ]},
    {name: 'By area', pages: [
        {slug: 'areas', source: 'docs/areas/README.md', title: 'Reference by area', line: 'One page per area: headers, options, the example and its tests.'},
        {slug: 'text-transitions', source: 'docs/areas/text-transitions.md', title: 'Text transitions', line: 'Grapheme-by-grapheme reveals, hides, poses and trails.'},
        {slug: 'windows', source: 'docs/areas/windows.md', title: 'Windows', line: 'Workspaces, chrome, modal layers, panel meshes and shades.'},
        {slug: 'widgets-and-prompts', source: 'docs/areas/widgets-and-prompts.md', title: 'Widgets and prompts', line: 'Stock widgets, skins, paint hooks, the prompt and status areas.'},
        {slug: 'plots', source: 'docs/areas/plots.md', title: 'Plots', line: 'Charts and digits with sampling, reveals and grounds.'},
        {slug: 'graphs', source: 'docs/areas/graphs.md', title: 'Graphs', line: 'Planar and 3D layouts, the graph view and the graph scene.'},
        {slug: 'spatial', source: 'docs/areas/spatial.md', title: 'Spatial and 3D', line: 'Cameras, meshes, the model view and the depth canvas.'},
        {slug: 'camera', source: 'docs/areas/camera.md', title: 'Camera and backdrops', line: 'Camera rigs, flight plans, fields and starfields.'},
        {slug: 'stage', source: 'docs/areas/stage.md', title: 'Stage components', line: 'A screen of positioned nodes from stock components.'},
        {slug: 'weather', source: 'docs/areas/weather.md', title: 'Weather and particles', line: 'Emitters, deposits, optical fields and cell layers.'},
        {slug: 'simulation', source: 'docs/areas/simulation.md', title: 'Simulation', line: 'Waves, flow, foam, transport, hulls and contact.'},
        {slug: 'simulation-view', source: 'docs/areas/simulation-view.md', title: 'Simulation view', line: 'A whole surface simulation as one component.'},
        {slug: 'assets', source: 'docs/areas/assets.md', title: 'Assets', line: 'TheDraw and TrueType fonts, cell art, palettes and materials.'},
        {slug: 'scenes', source: 'docs/areas/scenes.md', title: 'Declarative scenes', line: 'JSON commands, values, snapshots and the document check.'},
        {slug: 'catalogue-screens', source: 'docs/areas/catalogue-screens.md', title: 'Catalogue screens', line: 'The catalog command vocabulary and its documents.'},
    ]},
    {name: 'Contribute', pages: [
        {slug: 'contributing', source: 'CONTRIBUTING.md', title: 'Contributing', line: 'Who is welcome, and what a pull request needs.'},
        {slug: 'llms', source: 'LLMs.md', title: 'For language models', line: 'How to make screens, components and effects, and how to check them.'},
        {slug: 'agents', source: 'AGENTS.md', title: 'For agents', line: 'Working instructions for an agent in this repository.'},
        {slug: 'claude', source: 'CLAUDE.md', title: 'For Claude', line: 'Instructions specific to Claude.'},
        {slug: 'license', source: 'LICENSE.md', title: 'Licence', line: 'MIT.'},
    ]},
    {name: 'Underneath', pages: [
        {slug: 'contracts', source: 'docs/CONTRACTS.md', title: 'Public contracts', line: 'What every API promises: ownership, time, failure.'},
        {slug: 'component-protocol', source: 'docs/COMPONENT-PROTOCOL.md', title: 'Component and host contracts', line: 'Measure, layout, paint, events; what a host must do.'},
        {slug: 'abi', source: 'docs/ABI.md', title: 'C ABI', line: 'Discovery, ownership and callback lifetime for bindings.'},
        {slug: 'abi-2-renames', source: 'docs/ABI-2-RENAMES.md', title: 'ABI 2 renames', line: 'Identifiers renamed or removed in ABI 2.'},
        {slug: 'packages', source: 'docs/PACKAGE-DEPENDENCIES.md', title: 'Package dependencies', line: 'Which optional package needs which.'},
        {slug: 'windows-host', source: 'docs/WINDOWS-HOST.md', title: 'Windows console host', line: 'The Windows adapter.'},
        {slug: 'binding-replay', source: 'tests/consumer/binding_replay/README.md', title: 'Binding replay test', line: 'How an installed binding is replayed against recorded frames.'},
        {slug: 'windows-console-test', source: 'tests/consumer/windows_attached_console/README.md', title: 'Windows console test', line: 'The attached-console test of the Windows host.'},
        {slug: 'site', source: 'site/README.md', title: 'This site', line: 'How the site is built, tested and published.'},
    ]},
];

const ICON = "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 32 32'%3E%3Crect width='32' height='32' fill='%230c0d16'/%3E%3Cpath d='M9 24V8l14 16V8' fill='none' stroke='%2369a9a5' stroke-width='2.6' stroke-dasharray='1.2 2.2' stroke-linecap='round'/%3E%3C/svg%3E";

// The build names the script and the stylesheet by a hash of their content
// (see site/build.mjs), so a page never loads ones kept from an earlier build.
let ASSET = {script: '', css: ''};
export function setAssetVersions({script = '', css = ''} = {}) {
    ASSET = {script: script ? `?v=${script}` : '', css: css ? `?v=${css}` : ''};
}

// connect names the hosts a page may reach besides the site itself: none, except where a page asks.
function shell({title, description, root, path, body, bodyClass = '', script = true, connect = ''}) {
    return `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; style-src 'self'; img-src 'self' data: blob:; connect-src 'self'${connect ? ` ${connect}` : ''}; base-uri 'self'; form-action 'none'">
<meta name="color-scheme" content="dark">
<meta name="theme-color" content="#0c0d16">
<title>${e(title)}</title>
<meta name="description" content="${e(description)}">
<meta property="og:type" content="website">
<meta property="og:site_name" content="Nocturne">
<meta property="og:title" content="${e(title)}">
<meta property="og:description" content="${e(description)}">
<meta property="og:url" content="${ADDRESS}${path}">
<link rel="canonical" href="${ADDRESS}${path}">
<link rel="icon" href="${ICON}">
<link rel="stylesheet" href="${root}site.css${ASSET.css}">
</head>
<body${bodyClass ? ` class="${bodyClass}"` : ''}>
<a class="skip" href="#content">Skip to the content</a>
${body}
${script ? `<script type="module" src="${root}js/site.mjs${ASSET.script}"></script>` : ''}
</body>
</html>
`;
}

const NAV = [['gallery/', 'Gallery'], ['studio/', 'Studio'], ['docs/', 'Docs'], ['catalogue/', 'Catalogue'], ['workshop/', 'Workshop']];
function topbar(root, where, current) {
    return `<header class="topbar"><div class="inner">
<a class="mark" href="${root}">NOCTURNE</a><span class="where">${e(where)}</span>
<nav aria-label="Site">${NAV.map(([href, name]) => `<a href="${root}${href}"${href === current ? ' aria-current="page"' : ''}>${name}</a>`).join('')}<a href="${SOURCE}">Source</a></nav>
</div></header>`;
}

function footer(root) {
    return `<footer class="site">
<p>Nocturne SDK 2.0 &middot; MIT License &middot; &copy; 2025&ndash;2026 Damien Heiser<br>Apart from two recordings of Switchyard, everything that moves on this site is the SDK drawing it live, compiled to WebAssembly.</p>
<nav aria-label="Footer"><a href="${root}gallery/">Gallery</a><a href="${root}studio/">Studio</a><a href="${root}docs/">Docs</a><a href="${root}catalogue/">Catalogue</a><a href="${root}workshop/">Workshop</a><a href="${SOURCE}">Source</a></nav>
</footer>`;
}

const stage = (app, attrs, label, poster) =>
    `<div class="stage ${attrs.includes('data-keys="none"') ? '' : 'interactive'}" data-app="${app}" ${attrs}><canvas tabindex="${attrs.includes('data-keys="none"') ? -1 : 0}" role="img" aria-label="${e(label)}"></canvas><p class="poster">${e(poster)}</p></div>`;

// ---- the front page ------------------------------------------------------

export function home({feeds, exhibits, entries, media}) {
    const tabs = feeds.map((f, i) => `<button role="tab" id="feed-tab-${f.ext}" aria-controls="feed-${f.ext}" aria-selected="${i === 0}" tabindex="${i === 0 ? 0 : -1}">${f.name}</button>`).join('');
    const panels = feeds.map((f, i) => `<div class="tabpanel" role="tabpanel" id="feed-${f.ext}" aria-labelledby="feed-tab-${f.ext}"${i ? ' hidden' : ''}><pre><code>${f.html}</code></pre></div>`).join('\n');
    const body = `<header class="hero">
${stage('front', 'data-keys="focus" data-wheel="never" data-min-columns="64" data-min-rows="30"', 'The word Nocturne drawn stroke by stroke in braille dots over a slow starfield, above two terminal applications that are running: a rotating three-dimensional knot and a departures board.', 'N O C T U R N E')}
<div class="sr-only">
<h1>Nocturne: a component SDK for terminal interfaces with depth, motion and light</h1>
<p>One C library, with bindings for Rust, Go, Python and TypeScript. The same frame is presented in a terminal and, compiled to WebAssembly, on this page.</p>
<nav aria-label="Main"><a href="gallery/">Gallery</a> <a href="studio/">Studio</a> <a href="docs/">Documentation</a> <a href="${SOURCE}">Source on GitHub</a></nav>
</div>
<a class="down" href="#content" aria-label="Continue to the page">&darr;</a>
</header>
<noscript><p style="padding:24px">The moving parts of this page are the Nocturne SDK running as WebAssembly and need JavaScript. Everything written below does not.</p></noscript>
<main id="content">

<section id="what" aria-labelledby="what-h">
<p class="eyebrow"><b>01</b> What it is</p>
<h2 id="what-h">A component SDK for terminal interfaces that <em>move</em>.</h2>
<p class="lede">Nocturne composes a terminal interface from components: layout, Unicode 17 text, colour, subcell drawing, offscreen layers, three-dimensional models, graphs and surface simulation, all animated on one clock. The result is a frame of cells. A terminal host writes it as ANSI; on this page a canvas paints it. The frames above and below are not recordings.</p>
<div class="cols">
<div><h3>Components</h3><p>Rows, columns, stacks, panels and scrolling viewports. Stock labels, buttons, lists, editors, plots, digits, progress, model views and backdrops, and your own components through the same measure, layout, paint and event protocol.</p></div>
<div><h3>Motion</h3><p>Tweens, critically damped springs, keyframe tracks, paths and compiled timelines. The application supplies the time; reduced motion is an input every component honours.</p></div>
<div><h3>Scenes</h3><p>The whole tree can be built and changed with JSON commands that carry values, expressions, triggers and schedules. One scene document plays the same from C, Rust, Go, Python and TypeScript.</p></div>
</div>
<dl class="facts">
<div><dt>C99</dt><dd>One library on the C and math runtimes. Nothing else to install.</dd></div>
<div><dt>5 languages</dt><dd>C, Rust, Go, Python and TypeScript, plus WebAssembly.</dd></div>
<div><dt>${entries}</dt><dd>catalogue entries, each playable live with every field exposed.</dd></div>
<div><dt>Unicode 17</dt><dd>Grapheme clusters, wide glyphs and bidirectional text laid out in cells.</dd></div>
</dl>
</section>

<section id="gallery" aria-labelledby="gallery-h">
<p class="eyebrow"><b>02</b> The Gallery</p>
<h2 id="gallery-h">A hall of working screens. Every piece is <em>running</em>.</h2>
<p class="lede">The Gallery is a terminal application: a room with exhibits on the wall. The one in front of you is drawn cell for cell and takes your keys; its neighbours are soft miniatures of their own live frames. Click the stage, then walk.</p>
<div class="live">
${stage('gallery', 'data-keys="focus" data-wheel="focus" data-min-columns="132" data-min-rows="40"', 'The Nocturne Gallery: a hall with running exhibits. Arrow keys walk, Enter steps into a piece.', 'Opening the Gallery')}
<p class="caption"><span><kbd>&larr;</kbd> <kbd>&rarr;</kbd> walk &nbsp; <kbd>enter</kbd> step in &nbsp; <kbd>c</kbd> the code &nbsp; <kbd>1</kbd>&ndash;<kbd>8</kbd> palette &nbsp; <kbd>0</kbd> own colours &nbsp; <kbd>esc</kbd> back</span><span>${exhibits.length} pieces hang today</span></p>
</div>
<div class="media">
<figure><img src="${media('docs/gallery/prompts.png')}" alt="Prompt Materials: a list of sixteen prompt materials beside a live prompt drawn in the chosen one" loading="lazy"><figcaption><strong>Prompt Materials.</strong> The sixteen stock prompt materials, each live and typeable, with the record and the scene command that give it.</figcaption></figure>
<figure><img src="${media('docs/gallery/oblique.png')}" alt="Oblique Sky: stars streaking at a slant over a haze of deep colours, with a panel of nine settings" loading="lazy"><figcaption><strong>Oblique Sky.</strong> Stars in a clear volume over the stock haze sky field; heading, slant, speed, streak, density, twinkle, haze and camera are live.</figcaption></figure>
<figure><img src="${media('docs/gallery/palettes.png')}" alt="Page Palettes: the sixteen roles of a palette as swatches, a small screen drawn in it, and all eight palettes side by side" loading="lazy"><figcaption><strong>Page Palettes.</strong> The eight stock page palettes as swatches. In the hall, the digits 1 to 8 redraw every exhibit in one of them.</figcaption></figure>
<figure><img src="${media('docs/gallery/radio.png')}" alt="Night Radio: elapsed time in large digits, a piece title, a spectrum of bars and a track list over a moving background" loading="lazy"><figcaption><strong>Night Radio.</strong> Eight pieces a sequencer writes as it plays, each with its own stage background and title transition.</figcaption></figure>
<figure><img src="${media('docs/gallery/writing.png')}" alt="Writing Room: a draft in coloured ink beside the same text set in type" loading="lazy"><figcaption><strong>Writing Room.</strong> A draft in a stepping ink over a paper of aurora, set in type by stock text transitions.</figcaption></figure>
<figure><img src="${media('docs/gallery/tidewatch.png')}" alt="Tidewatch: processor load in large digits and a chart, memory, load averages, network and disk panels" loading="lazy"><figcaption><strong>Tidewatch.</strong> This machine read twice a second; the arrow keys and the wheel inspect past readings. On this page, where there is no machine to read, the readings are made up and the screen says so.</figcaption></figure>
</div>
<a class="more" href="gallery/">Open the Gallery in the whole window</a>
</section>

<section id="studio" aria-labelledby="studio-h">
<p class="eyebrow"><b>03</b> The Studio</p>
<h2 id="studio-h">Place it, key it, <em>export the program</em>.</h2>
<p class="lede">The Studio composes a screen by hand. Click a material on the shelf and it appears in the middle of the screen; drag to move, pull a handle to resize. Every option has its own field on the desk, every number can be keyed on a 60 second timeline, and six sample screens show complete applications with live data. The code sheet shows the scene as you change it.</p>
<p class="lede">It saves a project and exports the scene document with a program that plays it in each of C, Rust, Go, Python and TypeScript, every one on that language&rsquo;s binding and drawing the same cells. Below, the Studio is demonstrating itself; click it and it is yours.</p>
<div class="live wide">
${stage('studio', 'data-keys="focus" data-wheel="focus" data-tab data-columns="170" data-rows="50" data-demo="studio"', 'The Nocturne Studio: a shelf of materials, a stage, a desk of values and a timeline.', 'Opening the Studio')}
<p class="caption"><span>click a material to place it &nbsp; <kbd>o</kbd> all options &nbsp; <kbd>k</kbd> key a value &nbsp; <kbd>space</kbd> play &nbsp; <kbd>c</kbd> code &nbsp; <kbd>?</kbd> help</span><span>170 &times; 50 cells</span></p>
</div>
<a class="more" href="studio/">Open the Studio in the whole window</a>
</section>

<section id="languages" aria-labelledby="languages-h">
<p class="eyebrow"><b>04</b> Languages</p>
<h2 id="languages-h">One document. Only the feed is <em>yours to write</em>.</h2>
<p class="lede">An exhibit is a scene document, plain JSON, and a feed that keeps it supplied with data. The document is the same file in every language; the feed is a few lines of whichever one you work in. This is Signal Desk&rsquo;s feed, and beside it the C version of it running.</p>
<div class="split">
<div>
<div class="tabs" role="tablist" aria-label="Feed language">${tabs}</div>
${panels}
</div>
<div>
${stage('play', `data-args='["signal"]' data-keys="none" data-wheel="never" data-columns="76" data-rows="26"`, 'Signal Desk: a throughput plot, a latency readout and channel bars, updating.', 'Signal Desk')}
<p class="caption"><span>apps/exhibits/signal: scene.json and feed.c, compiled to WebAssembly</span></p>
</div>
</div>
<a class="more" href="docs/bindings/">The language bindings</a>
</section>

<section id="use" aria-labelledby="use-h">
<p class="eyebrow"><b>05</b> In use</p>
<h2 id="use-h">Whole applications, <em>running here</em>.</h2>
<p class="lede">These two are complete screens, each a scene document and a feed, running on this page as WebAssembly. Tidewatch is a machine monitor: in a terminal it reads the machine it runs on, and here its readings are made up. Night Radio is a player with a sequencer behind it. Click one and it takes your keys.</p>
<div class="pair">
<figure>
${stage('play', `data-args='["tidewatch"]' data-keys="focus" data-wheel="never" data-columns="100" data-rows="30"`, 'Tidewatch: processor load in large digits over a chart of each core, with memory, load averages, network and disk panels, updating twice a second.', 'Tidewatch')}
<figcaption><strong>Tidewatch.</strong> Processor, memory, load, network and disk, read twice a second. <kbd>space</kbd> holds, <kbd>&larr;</kbd> <kbd>&rarr;</kbd> look back through what it read.</figcaption>
</figure>
<figure>
${stage('play', `data-args='["radio"]' data-keys="focus" data-wheel="never" data-columns="100" data-rows="30"`, 'Night Radio: elapsed time in large digits, the title of the piece, a spectrum of bars and a list of eight tracks over a moving background.', 'Night Radio')}
<figcaption><strong>Night Radio.</strong> Eight pieces from a sequencer, with a spectrum and a track list. <kbd>space</kbd> plays and pauses, <kbd>&larr;</kbd> <kbd>&rarr;</kbd> change the track, <kbd>+</kbd> <kbd>&minus;</kbd> the volume.</figcaption>
</figure>
</div>
<p class="lede">Outside this page, <a href="https://github.com/arf-io/switchyard">Switchyard</a> uses a single Nocturne component tree for its terminal and its GTK window.</p>
<a class="more" href="gallery/">Every exhibit, in the Gallery</a>
</section>

<section id="look" aria-labelledby="look-h">
<p class="eyebrow"><b>06</b> Looks</p>
<h2 id="look-h">A look is <em>data</em> you pass in.</h2>
<p class="lede">No stock component draws in a house style. Glyph sets, palettes, colour formulas and presets are values you pass in: options, skins, paint hooks and callbacks. The example programs build complete looks that way, from landscapes and weather to window transitions, and the catalogue plays them live.</p>
<div class="media">
<figure><img src="${media('docs/gallery/look-landscape.png')}" alt="Copper Causeway, a landscape of braille dots: world-space art projected into the SDK depth canvas" loading="lazy"><figcaption>Copper Causeway from <code>examples/scenic-art</code>: the art is a sampler and a projection; the SDK depth-tests, blends and reduces it to braille.</figcaption></figure>
<figure><img src="${media('docs/gallery/look-samplings.png')}" alt="The same donut chart three times: in whole cells, in half blocks and in braille dots" loading="lazy"><figcaption>One donut from <code>examples/widget-sheet</code> with <code>--sampling cell</code>, <code>half</code> and <code>braille</code>: the same component, three options.</figcaption></figure>
</div>
<p class="lede">Lettering works the same way. The SDK reads TheDraw <code>.tdf</code> fonts and draws them as cell art; to look through a font collection first, <a href="https://github.com/arf-io/tdfiglet">tdfiglet</a> prints any of them in the terminal.</p>
<a class="more" href="docs/areas/">The reference by area, with every example</a>
</section>

<section id="start" aria-labelledby="start-h">
<p class="eyebrow"><b>07</b> Start</p>
<h2 id="start-h">A C99 compiler and CMake. <em>That is the list.</em></h2>
<div class="split">
<div>
<pre><code><span class="tok-c"># build, test, and run the motion example</span>
git clone ${SOURCE}
cd nocturne-sdk
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/nocturne_motion --animate</code></pre>
</div>
<div>
<p class="lede" style="margin-top:0">The <a href="docs/quickstart/">quickstart</a> builds Field Log, a small note-taking application, against an installed SDK. The <a href="docs/scene/">scene guide</a> does the same from JSON.</p>
<p class="lede">The catalogue and the Workshop are two more pages that run the SDK here: one plays all ${entries} entries with every field exposed, the other composes scenes and exports programs.</p>
</div>
</div>
<nav class="doors" aria-label="Where next">
<a href="docs/"><b>Docs</b><span>Guides, the component catalog, contracts and the ABI.</span></a>
<a href="catalogue/"><b>Catalogue</b><span>Every catalogue entry, live, with its parameters.</span></a>
<a href="workshop/"><b>Workshop</b><span>Compose a scene from the catalogue and export a program.</span></a>
<a href="${SOURCE}"><b>Source</b><span>The repository on GitHub. MIT licensed.</span></a>
</nav>
</section>
</main>
${footer('')}`;
    return shell({title: 'Nocturne — terminal interfaces with depth, motion and light',
                  description: 'Nocturne is a C99 component SDK for dynamic terminal interfaces, with bindings for Rust, Go, Python and TypeScript. This page runs it as WebAssembly: the Gallery and the Studio are live.',
                  root: '', path: '', body});
}

// ---- a full-window application -------------------------------------------

const APPS = {
    gallery: {
        title: 'Nocturne Gallery', where: 'Gallery',
        description: 'The Nocturne Gallery: a hall of terminal applications, every one running in your browser as WebAssembly.',
        label: 'The Nocturne Gallery. Arrow keys walk between exhibits, Enter steps into one, Escape steps back, C shows its code, Q leaves.',
        attrs: 'data-keys="page" data-wheel="always" data-tab data-hash-exhibit data-quit="./" data-min-columns="96" data-min-rows="34"',
        poster: 'Opening the Gallery',
        notes: ({exhibits}) => `<p>The Gallery is a terminal application drawn by the Nocturne SDK. It hangs ${exhibits.length} exhibits: ${exhibits.join(', ')}. Use the arrow keys to walk, Enter to step into a piece, Escape to step back, C to read its code and Q to return to the site.</p>`,
    },
    studio: {
        title: 'Nocturne Studio', where: 'Studio',
        description: 'The Nocturne Studio: compose a terminal screen by hand, key its values on a timeline and export the program, in your browser.',
        label: 'The Nocturne Studio: a shelf of materials, a stage to place them on, a desk of values and a timeline. Press question mark for help.',
        attrs: 'data-keys="page" data-wheel="always" data-tab data-tray="tray" data-models="model-file" data-min-columns="80" data-min-rows="24"',
        poster: 'Opening the Studio',
        notes: () => '<p>The Studio is a terminal application drawn by the Nocturne SDK. Click a material on the shelf to place it in the middle of the screen. Save keeps the screen in this browser&rsquo;s library, and Export writes the scene document and a program in each of C, Rust, Go, Python and TypeScript; exports arrive as downloads at the bottom right of this page. Open <strong>samples</strong> for six complete screens. To show a 3D model of your own, choose <strong>open a model or a program</strong> at the bottom right, or drop a Wavefront OBJ file (up to 6 MiB) on the Studio: it becomes a Model on the screen. The file is kept in this browser, the page shows it again when it is reloaded, and a screen you save to the library carries it. A program in C, Rust, Go, Python or TypeScript (up to 16 MiB) opens the same way: the Studio reads the scene commands in it without running it, and its import sheet (press I) lists what it read and each line it could not. A program the Studio exported opens as the project it was made from. Files never leave your browser.</p>',
    },
};

export function appPage(name, data) {
    const app = APPS[name];
    const body = `<main id="content">
${stage(name, app.attrs, app.label, app.poster)}
<div class="sr-only"><h1>${app.title}</h1>${app.notes(data)}<p><a href="../">Back to Nocturne</a></p></div>
</main>
<a class="way-out" href="../">&larr; nocturne</a>
${name === 'studio' ? '<div class="tray" id="tray" aria-label="Files the Studio wrote" aria-live="polite"></div>\n<label class="models">open a model or a program<input type="file" id="model-file" accept=".obj,.c,.h,.rs,.go,.py,.ts,.mts,.tsx" hidden></label>' : ''}`;
    // The Studio fetches a TheDraw font a visitor picks from GitHub's raw file host; no other page reaches any host.
    return shell({title: app.title, description: app.description, root: '../', path: `${name}/`, body, bodyClass: 'app',
                  connect: name === 'studio' ? 'https://raw.githubusercontent.com' : ''});
}

// ---- documentation -------------------------------------------------------

function docsNav(root, current) {
    return `<nav aria-label="Documentation">${DOCS.map(group => `<h2>${group.name}</h2>${group.pages.map(page =>
        `<a href="${root}docs/${page.slug}/"${page.slug === current ? ' aria-current="page"' : ''}>${e(page.title)}</a>`).join('')}`).join('')}</nav>`;
}

export function docPage(page, html) {
    const body = `${topbar('../../', 'Docs', 'docs/')}
<div class="docs">
${docsNav('../../', page.slug)}
<article class="prose" id="content">
${html}
<p class="source">This page is <a href="${SOURCE}/blob/main/${page.source}">${e(page.source)}</a> in the repository, rendered as it is.</p>
</article>
</div>
${footer('../../')}`;
    return shell({title: `${page.heading} — Nocturne`, description: page.line, root: '../../', path: `docs/${page.slug}/`, body, script: false});
}

export function docsIndex() {
    const body = `${topbar('../', 'Docs', 'docs/')}
<div class="docs">
${docsNav('../', '')}
<article class="prose" id="content">
<h1>Documentation</h1>
<p>Every page here is a Markdown file in the repository, rendered as it is. If a page and the code disagree, the code is right and the page has a bug.</p>
${DOCS.map(group => `<h2>${group.name}</h2>
<div class="table"><table><tbody>${group.pages.map(page => `<tr><td><a href="${page.slug}/">${e(page.title)}</a></td><td>${e(page.line)}</td></tr>`).join('')}</tbody></table></div>`).join('\n')}
</article>
</div>
${footer('../')}`;
    return shell({title: 'Documentation — Nocturne', description: 'Guides, the component catalog, contracts and the C ABI of the Nocturne SDK.', root: '../', path: 'docs/', body, script: false});
}

export function notFound() {
    const body = `${topbar('/nocturne-sdk/', 'Not found', '')}
<main id="content"><section><p class="eyebrow"><b>404</b> Nothing hangs here</p>
<h2>That address is not part of the site.</h2>
<p class="lede"><a href="/nocturne-sdk/">Back to the front</a>, or the <a href="/nocturne-sdk/docs/">documentation</a>.</p></section></main>`;
    return shell({title: 'Not found — Nocturne', description: 'That address is not part of the Nocturne site.', root: '/nocturne-sdk/', path: '404.html', body, script: false});
}

// The catalogue and the Workshop are the single-file pages tools/gallery
// builds, complete in themselves. On the site they wear the site's colours
// and type, the page tools/gallery calls Gallery is the Catalogue (the
// Gallery here is the hall), and their header leads back to the rest.
const CATALOGUE_STYLE = `<style>
:root { --base: #0c0d16; --base-2: #11121d; --panel: #11121d; --panel-2: #191a2a; --line: #2a2b42; --line-2: #3c3e5a;
        --ink: #eeedf8; --muted: #b7b8d2; --faint: #6d6f90; --accent: #69a9a5; --teal: #69a9a5; --violet: #af88bb; --warn: #e07a86;
        --sans: ui-monospace, "SF Mono", "Cascadia Mono", Menlo, Consolas, "DejaVu Sans Mono", monospace; }
body { background: var(--base); font-size: 13px; }
.topbar { background: var(--base); backdrop-filter: none; }
.eyebrow { letter-spacing: .5em; font-weight: 400; background: linear-gradient(90deg, #69a9a5, #af88bb); -webkit-background-clip: text; background-clip: text; color: transparent; }
.brand-title { font-size: 13px; font-weight: 400; letter-spacing: .5em; text-transform: uppercase; }
.pages a, .pages .nav-current { border-radius: 0; }
* { border-radius: 0 !important; }
</style>`;
const CATALOGUE_SCRIPT = `<script type="module">
const names = {Gallery: 'Catalogue'};
const site = [['../', 'Nocturne'], ['../gallery/', 'Gallery'], ['../studio/', 'Studio'], ['../docs/', 'Docs']];
const dress = () => {
    const bar = document.querySelector('header.topbar');
    if (!bar || bar.dataset.site) return !!bar;
    bar.dataset.site = '1';
    const eyebrow = bar.querySelector('.eyebrow');
    if (eyebrow) { const a = document.createElement('a'); a.href = '../'; a.className = 'eyebrow'; a.textContent = 'NOCTURNE'; a.style.textDecoration = 'none'; eyebrow.replaceWith(a); }
    for (const el of bar.querySelectorAll('.brand-title, .pages a, .pages .nav-current')) if (names[el.textContent]) el.textContent = names[el.textContent];
    const nav = bar.querySelector('.pages');
    if (nav) for (const [href, name] of site.slice(1).reverse()) { const a = document.createElement('a'); a.href = href; a.textContent = name; nav.prepend(a); }
    document.title = document.title.replace('Nocturne Gallery', 'Nocturne Catalogue');
    return true;
};
if (!dress()) new MutationObserver((_, observer) => { if (dress()) observer.disconnect(); }).observe(document.body, {childList: true, subtree: true});
</script>`;

export function cataloguePatch(html) {
    return html.replaceAll("'Nocturne-Gallery.html'", "'../catalogue/'").replaceAll("'Nocturne-Workshop.html'", "'../workshop/'")
        .replaceAll('"Nocturne-Gallery.html"', '"../catalogue/"').replaceAll('"Nocturne-Workshop.html"', '"../workshop/"')
        .replace('<title>Nocturne Gallery</title>', '<title>Nocturne Catalogue</title>')
        .replace('</head>', () => `${CATALOGUE_STYLE}\n</head>`)
        .replace('</body>', () => `${CATALOGUE_SCRIPT}\n</body>`);
}
