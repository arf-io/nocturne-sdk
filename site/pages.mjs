// The site's pages: what each says, and the shell they share.
import {readFileSync} from 'node:fs';

// Nocturne ends with this release: every page says where its successor is.
const SUCCESSOR = '<p class="successor">This is the last release of Nocturne. <a href="https://github.com/arf-io/argand">Argand</a> is ARF&rsquo;s SDK for user interfaces from now on.</p>';
const SOURCE = 'https://github.com/arf-io/nocturne-sdk';
// The SDK's version where it is set, so every page names the release it was built from.
const VERSION = /^project\(Nocturne VERSION (\d+\.\d+\.\d+)/m.exec(readFileSync(new URL('../CMakeLists.txt', import.meta.url), 'utf8'))[1];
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
        {slug: 'exhibits', source: 'apps/exhibits/README.md', title: 'Writing an exhibit', line: 'A scene document and the code that supplies its data: how a Gallery piece is made.'},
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
        {slug: 'license', source: 'LICENSE.md', title: 'Licence', line: 'Apache License 2.0.'},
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
let ASSET = {script: '', css: '', docsCss: '', docsScript: '', theme: '', ahead: {}};
export function setAssetVersions({script = '', css = '', docsCss = '', docsScript = '', theme = '', ahead = {}} = {}) {
    const q = v => (v ? `?v=${v}` : '');
    ASSET = {script: q(script), css: q(css), docsCss: q(docsCss), docsScript: q(docsScript), theme: q(theme),
             ahead: Object.fromEntries(Object.entries(ahead).map(([file, version]) => [file, q(version)]))};
}

// connect names the hosts a page may reach besides the site itself: none, except where a page asks.
// docs: the documentation's extra stylesheet, the theme script that runs before the first paint
// (a file, not inline: the policy has no inline script) and the docs script.
function shell({title, description, root, path, body, bodyClass = '', script = true, connect = '', docs = false, ahead = false}) {
    return `<!doctype html>
<html lang="en"${docs ? ' class="dx"' : ''}>
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; style-src 'self'; img-src 'self' data: blob:; connect-src 'self'${connect ? ` ${connect}` : ''}; base-uri 'self'; form-action 'none'">
${docs ? `<meta name="color-scheme" content="dark light">
<meta name="theme-color" content="#0c0d16" media="(prefers-color-scheme: dark)">
<meta name="theme-color" content="#fcfcfe" media="(prefers-color-scheme: light)">
<script src="${root}js/theme.js${ASSET.theme}"></script>` : `<meta name="color-scheme" content="dark">
<meta name="theme-color" content="#0c0d16">`}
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
${ahead ? Object.entries(ASSET.ahead).map(([file, version]) => (file.endsWith('.wasm')
        ? `<link rel="preload" as="fetch" type="application/wasm" crossorigin href="${root}${file}${version}">`
        : `<link rel="modulepreload" href="${root}${file}${version}">`) + '\n').join('') : ''}${docs ? `<link rel="stylesheet" href="${root}docs.css${ASSET.docsCss}">
` : ''}</head>
<body${bodyClass ? ` class="${bodyClass}"` : ''}>
${SUCCESSOR}
<a class="skip" href="#content">Skip to the content</a>
${body}
${script ? `<script type="module" src="${root}js/site.mjs${ASSET.script}"></script>` : ''}
${docs ? `<script type="module" src="${root}js/docs.mjs${ASSET.docsScript}"></script>
` : ''}</body>
</html>
`;
}

const NAV = [['gallery/', 'Gallery'], ['studio/', 'Studio'], ['docs/', 'Docs'], ['catalogue/', 'Catalogue'], ['workshop/', 'Workshop']];
function topbar(root, where, current, {lead = '', extra = ''} = {}) {
    return `<header class="topbar"><div class="inner">
${lead}<a class="mark" href="${root}">NOCTURNE</a><span class="where">${e(where)}</span>
<nav aria-label="Site">${NAV.map(([href, name]) => `<a href="${root}${href}"${href === current ? ' aria-current="page"' : ''}>${name}</a>`).join('')}<a href="${SOURCE}">Source</a></nav>${extra}
</div></header>`;
}

function footer(root) {
    return `<footer class="site">
<p><a href="${SOURCE}/releases/tag/Nocturne-v${VERSION}">Nocturne SDK ${VERSION}</a> &middot; Apache License 2.0 &middot; &copy; 2025&ndash;2026 Damien Heiser<br>Every moving picture on this site is the SDK running in your browser.</p>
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
${stage('front', '', 'The word Nocturne drawn in points of light over drifting stars, above a running exhibit from the Gallery. Left and right change the exhibit, Enter steps into it.', 'N O C T U R N E')}
<div class="words">
<h1>Nocturne, a toolkit for designing and building terminal applications</h1>
<p>A C library with bindings for Rust, Go, Python and TypeScript.</p>
<nav aria-label="Main"><a href="gallery/">Gallery</a> <a href="studio/">Studio</a> <a href="docs/">Documentation</a> <a href="${SOURCE}">Source on GitHub</a></nav>
</div>
<a class="down" href="#content" aria-label="Continue to the page">&darr;</a>
</header>
<noscript><p class="plain">The moving pictures on this page are programs and need JavaScript. The text does not.</p></noscript>
<main id="content">

<section id="what" aria-labelledby="what-h">
<h2 id="what-h">Nocturne draws terminal applications</h2>
<p class="lede">You describe a screen as a tree of parts: panels, a list, an editor, a chart, a model you can turn, a night sky behind it all. Nocturne works out where each one goes, moves what should move, and gives you back a grid of characters and colours. In a terminal that grid is written out as escape codes. Here it is painted on a canvas. The program at the top of this page runs in your terminal too.</p>
<div class="cols">
<div><h3>Layout and text</h3><p>Rows, columns, stacks, panels and scrolling views. Emoji, accents, double-width characters and right-to-left text take the cells they should, by the rules of Unicode 17.</p></div>
<div><h3>Parts</h3><p>Buttons, lists, editors, plots, large digits, progress bars, graphs and 3D models. A part of your own has the same standing as the ones that ship: it measures itself, paints itself and answers events.</p></div>
<div><h3>Motion</h3><p>Springs, tweens, keyframes and paths. Your program keeps the clock, so any moment can be drawn again exactly. A person who has asked for less motion gets it, from every part.</p></div>
</div>
<p class="lede">It is written in C99 and needs the C and math libraries, nothing more. Rust, Go, Python and TypeScript each have a binding.</p>
</section>

<section id="gallery" aria-labelledby="gallery-h">
<h2 id="gallery-h">The Gallery</h2>
<p class="lede">${exhibits.length} screens made with Nocturne, hung in a hall you can walk through. <kbd>enter</kbd> steps into one, and from then on it has your keyboard. <kbd>c</kbd> shows its source. The hall is a terminal application like the rest of them.</p>
<div class="live">
${stage('gallery', 'data-keys="focus" data-wheel="focus" data-min-columns="132" data-min-rows="40"', 'The Nocturne Gallery: a hall with running exhibits. Arrow keys walk, Enter steps into a piece.', 'Opening the Gallery')}
<p class="caption"><span>click first &nbsp; <kbd>&larr;</kbd> <kbd>&rarr;</kbd> walk &nbsp; <kbd>enter</kbd> step in &nbsp; <kbd>c</kbd> source &nbsp; <kbd>1</kbd>&ndash;<kbd>8</kbd> change the colours &nbsp; <kbd>0</kbd> put them back &nbsp; <kbd>esc</kbd> back</span></p>
</div>
<div class="media">
<figure><img src="${media('docs/gallery/prompts.png')}" alt="Prompt Materials: a list of sixteen prompt materials beside a live prompt drawn in the chosen one" loading="lazy"><figcaption><strong>Prompt Materials.</strong> Sixteen prompts. Pick one and type in it.</figcaption></figure>
<figure><img src="${media('docs/gallery/oblique.png')}" alt="Oblique Sky: stars streaking at a slant over a haze of deep colours, with a panel of nine settings" loading="lazy"><figcaption><strong>Oblique Sky.</strong> A field of stars and the nine settings that shape it.</figcaption></figure>
<figure><img src="${media('docs/gallery/palettes.png')}" alt="Page Palettes: the sixteen roles of a palette as swatches, a small screen drawn in it, and all eight palettes side by side" loading="lazy"><figcaption><strong>Page Palettes.</strong> One small screen in eight sets of colours.</figcaption></figure>
<figure><img src="${media('docs/gallery/radio.png')}" alt="Night Radio: elapsed time in large digits, a piece title, a spectrum of bars and a track list over a moving background" loading="lazy"><figcaption><strong>Night Radio.</strong> Eight pieces, written by a sequencer while they play.</figcaption></figure>
<figure><img src="${media('docs/gallery/writing.png')}" alt="Writing Room: a draft in coloured ink beside the same text set in type" loading="lazy"><figcaption><strong>Writing Room.</strong> Write a draft on one side and set it in type on the other.</figcaption></figure>
<figure><img src="${media('docs/gallery/tidewatch.png')}" alt="Tidewatch: processor load in large digits and a chart, memory, load averages, network and disk panels" loading="lazy"><figcaption><strong>Tidewatch.</strong> Watches the machine it runs on. A web page cannot see yours, so here the numbers are made up, and the screen says so.</figcaption></figure>
</div>
<a class="more" href="gallery/">Open the Gallery</a>
</section>

<section id="studio" aria-labelledby="studio-h">
<h2 id="studio-h">The Studio</h2>
<p class="lede">You can also draw a screen by hand. The Studio has a shelf of parts, a canvas to put them on, a field for every setting and a timeline for anything that should change over time. When the screen is right, export it as a program in C, Rust, Go, Python or TypeScript. Whichever you choose, it draws what you saw in the Studio, cell for cell.</p>
<div class="live wide">
<div class="opens">
${stage('studio', 'data-keys="none" data-wheel="never" data-columns="170" data-rows="50" data-demo="studio"', 'The Nocturne Studio demonstrating itself: a shelf of materials, a stage, a desk of values and a timeline.', 'The Studio, demonstrating itself')}
<a class="open" href="studio/" aria-label="Open the Studio in the whole window"><span>Open the Studio</span></a>
</div>
<p class="caption"><span>This is a demonstration. Click it to open the Studio. There is nothing to install.</span></p>
</div>
</section>

<section id="languages" aria-labelledby="languages-h">
<h2 id="languages-h">The screen is a file. The data is yours.</h2>
<p class="lede">A screen can be kept as JSON, whether you wrote it or the Studio did, and the same file works from every language. What is left for your program is to supply the data. Below is the code that does that for Signal Desk, in each language, next to the C version running.</p>
<div class="split">
<div>
<div class="tabs" role="tablist" aria-label="Language">${tabs}</div>
${panels}
</div>
<div>
${stage('play', `data-args='["signal"]' data-keys="none" data-wheel="never" data-columns="76" data-rows="26"`, 'Signal Desk: a throughput plot, a latency readout and channel bars, updating.', 'Signal Desk')}
<p class="caption"><span>apps/exhibits/signal in the repository</span></p>
</div>
</div>
<a class="more" href="docs/bindings/">Using the bindings</a>
</section>

<section id="use" aria-labelledby="use-h">
<h2 id="use-h">Two to try</h2>
<p class="lede">Click either one to give it your keyboard.</p>
<div class="pair">
<figure>
${stage('play', `data-args='["tidewatch"]' data-keys="focus" data-wheel="never" data-columns="100" data-rows="30"`, 'Tidewatch: processor load in large digits over a chart of each core, with memory, load averages, network and disk panels, updating twice a second.', 'Tidewatch')}
<figcaption><strong>Tidewatch.</strong> <kbd>space</kbd> holds the readings still. <kbd>&larr;</kbd> <kbd>&rarr;</kbd> go back through them.</figcaption>
</figure>
<figure>
${stage('play', `data-args='["radio"]' data-keys="focus" data-wheel="never" data-columns="100" data-rows="30"`, 'Night Radio: elapsed time in large digits, the title of the piece, a spectrum of bars and a list of eight tracks over a moving background.', 'Night Radio')}
<figcaption><strong>Night Radio.</strong> <kbd>space</kbd> plays and pauses. <kbd>&larr;</kbd> <kbd>&rarr;</kbd> change the track, <kbd>+</kbd> <kbd>&minus;</kbd> the volume.</figcaption>
</figure>
</div>
</section>

<section id="look" aria-labelledby="look-h">
<h2 id="look-h">It has no look of its own</h2>
<p class="lede">Colours, line characters, easing and shading are all values you pass in. The landscape below is drawn in braille dots through a depth buffer. The chart is one component at three resolutions: whole cells, half cells and dots.</p>
<div class="media">
<figure><img src="${media('docs/gallery/look-landscape.png')}" alt="Copper Causeway, a landscape of braille dots: world-space art projected into the SDK depth canvas" loading="lazy"><figcaption>Copper Causeway, from <code>examples/scenic-art</code>.</figcaption></figure>
<figure><img src="${media('docs/gallery/look-samplings.png')}" alt="The same donut chart three times: in whole cells, in half blocks and in braille dots" loading="lazy"><figcaption>One chart, from <code>examples/widget-sheet</code>.</figcaption></figure>
</div>
<p class="lede">It also reads TheDraw fonts, the block lettering of the bulletin board years. <a href="https://github.com/arf-io/tdfiglet">tdfiglet</a> will print a collection of them in your terminal if you want to choose one.</p>
<a class="more" href="docs/areas/">The reference, area by area</a>
</section>

<section id="start" aria-labelledby="start-h">
<h2 id="start-h">Build it</h2>
<div class="split">
<div>
<pre><code>git clone ${SOURCE}
cd nocturne-sdk
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/nocturne_motion --animate</code></pre>
</div>
<div>
<p class="lede" style="margin-top:0">You need a C99 compiler and CMake. The last line runs an example in your terminal.</p>
<p class="lede">From there, the <a href="docs/quickstart/">quickstart</a> builds a small note-taking application, and the <a href="docs/scene/">scene guide</a> builds it again from JSON.</p>
</div>
</div>
<nav class="doors" aria-label="Where next">
<a href="docs/"><b>Docs</b><span>Guides and the full reference.</span></a>
<a href="catalogue/"><b>Catalogue</b><span>${entries} components and effects, running, with their settings.</span></a>
<a href="workshop/"><b>Workshop</b><span>Put catalogue entries together and take the code.</span></a>
<a href="${SOURCE}"><b>Source</b><span>On GitHub, under the Apache License 2.0.</span></a>
</nav>
</section>
</main>
${footer('')}`;
    return shell({title: 'Nocturne: a toolkit for terminal applications',
                  description: 'Nocturne is a C library for designing and building terminal applications, with bindings for Rust, Go, Python and TypeScript. Its Gallery and its Studio run on this page.',
                  root: '', path: '', body, ahead: true});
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
        notes: () => '<p>The Studio is a terminal application drawn by the Nocturne SDK. Click a material on the shelf to place it in the middle of the screen. Save keeps the screen in this browser&rsquo;s library, and Export downloads one zip file holding the scene document and a program in each of C, Rust, Go, Python and TypeScript. A saved screen can be downloaded too, from the bottom right of this page. Open <strong>samples</strong> for six complete screens. To bring in a file of your own, choose <strong>open a file</strong> at the bottom right, or drop it on the Studio. A Wavefront OBJ file (up to 6 MiB) becomes a Model on the screen. The model is kept in this browser, the page shows it again when it is reloaded, and a screen you save to the library carries it. A program in C, Rust, Go, Python or TypeScript (up to 16 MiB) opens the same way: the Studio reads the scene commands in it without running it, and its import sheet (press I) lists what it read and each line it could not. A program the Studio exported opens as the project it was made from, and so does a screen saved as a .json file. A TheDraw font (.tdf) becomes a font of the screen, and a row that asks for a file takes the one you choose while it is selected. Files never leave your browser.</p>',
    },
};

export function appPage(name, data) {
    const app = APPS[name];
    const body = `<main id="content">
${stage(name, app.attrs, app.label, app.poster)}
<div class="sr-only"><h1>${app.title}</h1>${app.notes(data)}<p><a href="../">Back to Nocturne</a></p></div>
</main>
<a class="way-out" href="../">&larr; nocturne</a>
${name === 'studio' ? '<div class="tray" id="tray" aria-label="Files the Studio wrote" aria-live="polite"></div>\n<label class="models">open a file<input type="file" id="model-file" hidden></label>' : ''}`;
    // The Studio fetches a TheDraw font a visitor picks from GitHub's raw file host; no other page reaches any host.
    return shell({title: app.title, description: app.description, root: '../', path: `${name}/`, body, bodyClass: 'app',
                  connect: name === 'studio' ? 'https://raw.githubusercontent.com' : ''});
}

// ---- documentation -------------------------------------------------------

const ICONS = {
    menu: '<path d="M3 5h14M3 10h14M3 15h14"/>',
    search: '<circle cx="9" cy="9" r="5.5"/><path d="m13.2 13.2 3.8 3.8"/>',
    sun: '<circle cx="10" cy="10" r="3.6"/><path d="M10 2.2v2M10 15.8v2M2.2 10h2M15.8 10h2M4.5 4.5l1.4 1.4M14.1 14.1l1.4 1.4M4.5 15.5l1.4-1.4M14.1 5.9l1.4-1.4"/>',
    moon: '<path d="M16.2 11.6A6.4 6.4 0 0 1 8.4 3.8a6.4 6.4 0 1 0 7.8 7.8z"/>',
    left: '<path d="M12 4 6 10l6 6"/>',
    right: '<path d="m8 4 6 6-6 6"/>',
};
const icon = name => `<svg class="ico" viewBox="0 0 20 20" width="18" height="18" aria-hidden="true" focusable="false" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round">${ICONS[name]}</svg>`;

// The controls need the docs script, so they start hidden and the script shows them.
const DOCS_LEAD = `<button type="button" class="dx-btn dx-menu" data-docs-menu aria-controls="dx-nav" aria-expanded="false" hidden>${icon('menu')}<span class="sr-only">Documentation menu</span></button>`;
const DOCS_EXTRA = `<button type="button" class="dx-btn dx-find" data-docs-search aria-haspopup="dialog" hidden>${icon('search')}<span class="dx-find-label">Search</span><kbd data-docs-key>Ctrl K</kbd></button>`
    + `<button type="button" class="dx-btn dx-theme" data-docs-theme aria-label="Switch between dark and light theme" hidden>${icon('sun')}${icon('moon')}</button>`;

function docsNav(root, current) {
    return `<nav class="dx-nav" id="dx-nav" aria-label="Documentation">${DOCS.map(group => `<p class="dx-group">${group.name}</p><ul>${group.pages.map(page =>
        `<li><a href="${root}docs/${page.slug}/"${page.slug === current ? ' aria-current="page"' : ''}>${e(page.title)}</a></li>`).join('')}</ul>`).join('')}<div class="dx-site"><p class="dx-group">The site</p><ul>${NAV.map(([href, name]) =>
        `<li><a href="${root}${href}">${name}</a></li>`).join('')}<li><a href="${SOURCE}">Source</a></li></ul></div></nav>`;
}

const ORDER = DOCS.flatMap(group => group.pages.map(page => ({...page, group: group.name})));

function pager(root, slug) {
    const at = ORDER.findIndex(page => page.slug === slug);
    const side = (page, rel) => (page
        ? `<a class="dx-${rel}" href="${root}docs/${page.slug}/" rel="${rel}"><span class="dx-pager-label">${rel === 'prev' ? icon('left') : ''}${rel === 'prev' ? 'Previous' : 'Next'}${rel === 'next' ? icon('right') : ''}</span><span class="dx-pager-title">${e(page.title)}</span></a>`
        : '');
    return `<nav class="dx-pager" aria-label="Previous and next pages">${side(ORDER[at - 1], 'prev')}${side(ORDER[at + 1], 'next')}</nav>`;
}

function outline(headings) {
    if (!headings || headings.length < 2) return '';
    return `<nav class="dx-toc" aria-label="On this page"><p class="dx-toc-title">On this page</p><ul>${headings.map(h =>
        `<li class="l${h.level}"><a href="#${e(h.id)}">${e(h.text)}</a></li>`).join('')}</ul></nav>`;
}

function docsPageShell({title, description, root, path, content, current, headings, home = false, tail = ''}) {
    // root: where the site's root is from this page. The docs script finds the search index from data-docs.
    const body = `${topbar(root, 'Docs', 'docs/', {lead: DOCS_LEAD, extra: DOCS_EXTRA})}
<div class="dx-layout${headings.length >= 2 ? ' has-toc' : ''}${home ? ' dx-home' : ''}" data-docs="${current ? '../' : './'}">
${docsNav(root, current)}
<main class="dx-main" id="content" tabindex="-1">
${content}
${tail}</main>
${outline(headings)}</div>
${footer(root)}`;
    return shell({title, description, root, path, body, bodyClass: 'dx-body', script: false, docs: true});
}

export function docPage(page, html, headings = []) {
    const root = '../../';
    const content = `<p class="dx-eyebrow">${e(ORDER.find(p => p.slug === page.slug)?.group ?? 'Docs')}</p>
<article class="prose">
${html}
</article>
<p class="dx-source"><a class="dx-edit" href="${SOURCE}/blob/main/${page.source}">${icon('right')}Edit this page</a><span>This page is <code>${e(page.source)}</code> in the repository, rendered as it is.</span></p>
${pager(root, page.slug)}`;
    return docsPageShell({title: `${page.heading} — Nocturne`, description: page.line, root, path: `docs/${page.slug}/`, content, current: page.slug, headings});
}

export function docsIndex() {
    const root = '../';
    const content = `<header class="dx-hero">
<p class="dx-eyebrow">Nocturne SDK</p>
<h1>Documentation</h1>
<p class="dx-lead">Guides, references and worked examples for the Nocturne SDK, from a first terminal application to the C ABI. Every page here is a Markdown file in the repository, rendered as it is. If a page and the code disagree, the code is right and the page has a bug.</p>
<p class="dx-actions"><a class="dx-cta" href="quickstart/">Start with the quickstart</a><a class="dx-ghost" href="overview/">Read the overview</a></p>
</header>
${DOCS.map((group, n) => `<section class="dx-section" aria-labelledby="g${n}">
<h2 id="g${n}">${group.name}</h2>
<ul class="dx-cards">${group.pages.map(page => `<li><a class="dx-card" href="${page.slug}/"><b>${e(page.title)}</b><span>${e(page.line)}</span></a></li>`).join('')}</ul>
</section>`).join('\n')}`;
    return docsPageShell({title: 'Documentation — Nocturne', description: 'Guides, the component catalog, contracts and the C ABI of the Nocturne SDK.', root, path: 'docs/', content, current: '', headings: [], home: true});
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
