#!/usr/bin/env node
// Build the Nocturne web site into dist-site/.
//
//   node site/build.mjs [sdk] [apps] [catalogue] [pages]      (default: all four)
//
// sdk        the SDK for wasm32-wasi and the catalogue's module
//            (tools/gallery/build.mjs wasm)
// apps       apps/ for wasm32-wasi on that SDK: the front, the Gallery,
//            the Studio and the exhibit player as .wasm
// catalogue  the single-file catalogue and Workshop pages (tools/gallery)
// pages      everything a browser is served: the pages, the documentation
//            rendered from the repository's Markdown, scripts, styles
//
// The result is static files with relative addresses, so it can be served
// from any path: `python3 -m http.server -d dist-site`, or GitHub Pages.
import {execFileSync} from 'node:child_process';
import {copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, statSync, writeFileSync} from 'node:fs';
import {dirname, extname, join, posix, relative, resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
import {createHash} from 'node:crypto';
import {escapeHtml, renderMarkdown} from './markdown.mjs';
import {highlight} from './highlight.mjs';
import {DOCS, home, appPage, docPage, docsIndex, notFound, cataloguePatch, setAssetVersions} from './pages.mjs';

const repo = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const at = (...p) => join(repo, ...p);
const out = (...p) => join(repo, 'dist-site', ...p);
const SOURCE = 'https://github.com/arf-io/nocturne-sdk';
const run = (cmd, args) => {
    console.log(`$ ${cmd} ${args.map(a => (a.startsWith(repo) ? relative(repo, a) || '.' : a)).join(' ')}`);
    execFileSync(cmd, args, {stdio: 'inherit', cwd: repo});
};
const jobs = process.env.NOCTURNE_JOBS ?? String(Math.max(2, (await import('node:os')).availableParallelism?.() ?? 4));
const write = (path, text) => { mkdirSync(dirname(path), {recursive: true}); writeFileSync(path, text); };
const copy = (from, to) => { mkdirSync(dirname(to), {recursive: true}); copyFileSync(from, to); };

function buildApps() {
    const install = at('build-gallery', 'install-wasi');
    if (!existsSync(install)) throw new Error('no wasm32-wasi SDK: run `node site/build.mjs sdk` first');
    run('cmake', ['-S', at('apps'), '-B', at('build-site', 'apps'), `-DCMAKE_TOOLCHAIN_FILE=${at('tools', 'wasi', 'toolchain.cmake')}`,
                  `-DCMAKE_PREFIX_PATH=${install}`, '-DCMAKE_BUILD_TYPE=Release']);
    run('cmake', ['--build', at('build-site', 'apps'), '-j', jobs]);
}

// ---- documentation ------------------------------------------------------

const MEDIA = new Set(['.png', '.webp', '.apng', '.gif', '.jpg', '.jpeg', '.svg', '.mp4']);
const bySource = new Map(DOCS.flatMap(group => group.pages).map(page => [page.source, page]));

// Where a link written in `from` (a repository path) goes on the site,
// seen from a page `depth` directories below the site's root.
function resolveLink(href, from, depth, assets) {
    if (/^([a-z][a-z0-9+.-]*:|#|\/\/)/i.test(href)) return href;
    const [path, fragment = ''] = href.split('#');
    const target = posix.normalize(posix.join(posix.dirname(from), path)).replace(/\/$/, '');
    const up = '../'.repeat(depth);
    const hash = fragment ? `#${fragment}` : '';
    const doc = bySource.get(target) ?? bySource.get(posix.join(target, 'README.md'));
    if (doc) return `${up}docs/${doc.slug}/${hash}`;
    if (target.startsWith('..')) return href;
    const file = at(...target.split('/'));
    if (!existsSync(file)) return `${SOURCE}/blob/main/${target}${hash}`;
    if (statSync(file).isDirectory()) return `${SOURCE}/tree/main/${target}`;
    if (MEDIA.has(extname(target).toLowerCase())) {
        assets.add(target);
        return `${up}assets/${target}`;
    }
    return `${SOURCE}/blob/main/${target}${hash}`;
}

// Colour the code blocks the renderer left plain.
function colourCode(html) {
    return html.replace(/<pre><code class="language-([a-z0-9+#-]+)">([\s\S]*?)<\/code><\/pre>/g, (all, language, body) => {
        const text = body.replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"').replace(/&#39;/g, "'").replace(/&amp;/g, '&');
        return `<pre><code class="language-${language}">${highlight(text, language)}</code></pre>`;
    });
}

function buildDocs(assets) {
    for (const group of DOCS)
        for (const page of group.pages) {
            const text = readFileSync(at(...page.source.split('/')), 'utf8');
            const rendered = renderMarkdown(text, {link: href => resolveLink(href, page.source, 2, assets)});
            page.heading = rendered.title ?? page.title;
            write(out('docs', page.slug, 'index.html'), docPage(page, colourCode(rendered.html), rendered.headings));
        }
    write(out('docs', 'index.html'), docsIndex());
}

// ---- pages ---------------------------------------------------------------

function buildPages() {
    for (const name of ['front', 'gallery', 'studio', 'play'])
        if (!existsSync(at('build-site', 'apps', name === 'play' ? 'gallery' : name, `nocturne-${name}.wasm`)))
            throw new Error(`no nocturne-${name}.wasm: run \`node site/build.mjs apps\` first`);
    rmSync(out(), {recursive: true, force: true});
    for (const name of ['front', 'gallery', 'studio', 'play'])
        copy(at('build-site', 'apps', name === 'play' ? 'gallery' : name, `nocturne-${name}.wasm`), out('wasm', `${name}.wasm`));
    // Every program, script and the stylesheet is asked for by a hash of its
    // content, so a browser holding an earlier build asks again and never
    // runs one build's script against another build's program.
    const stamp = data => createHash('sha256').update(data).digest('hex').slice(0, 12);
    const programs = {};
    for (const name of ['front', 'gallery', 'studio', 'play']) programs[name] = stamp(readFileSync(out('wasm', `${name}.wasm`)));
    const script = (from, name, imports = {}, patch = text => text) => {
        let text = patch(readFileSync(from, 'utf8'));
        for (const [file, version] of Object.entries(imports)) {
            if (!text.includes(`'./${file}'`)) throw new Error(`${name} no longer imports './${file}'`);
            text = text.replaceAll(`'./${file}'`, `'./${file}?v=${version}'`);
        }
        write(out('js', name), text);
        return stamp(text);
    };
    const glyphs = script(at('gallery', 'web', 'glyphs.mjs'), 'glyphs.mjs');
    const canvas = script(at('gallery', 'web', 'canvas.mjs'), 'canvas.mjs', {'glyphs.mjs': glyphs});
    const host = script(at('site', 'src', 'js', 'host.mjs'), 'host.mjs', {'canvas.mjs': canvas});
    const downloads = script(at('site', 'src', 'js', 'downloads.mjs'), 'downloads.mjs');
    const site = script(at('site', 'src', 'js', 'site.mjs'), 'site.mjs', {'host.mjs': host, 'downloads.mjs': downloads}, text => {
        if (!text.includes('/*VERSIONS*/{}')) throw new Error('site.mjs has no /*VERSIONS*/{} for the build to fill');
        return text.replace('/*VERSIONS*/{}', JSON.stringify(programs));
    });
    copy(at('site', 'src', 'site.css'), out('site.css'));
    setAssetVersions({script: site, css: stamp(readFileSync(at('site', 'src', 'site.css')))});
    write(out('.nojekyll'), '');

    const assets = new Set();
    const exhibits = readFileSync(at('apps', 'exhibits', 'ORDER'), 'utf8').split('\n').filter(id => /^[a-z][a-z0-9_]*$/.test(id));
    const feeds = [['C', 'c'], ['Rust', 'rs'], ['Go', 'go'], ['Python', 'py'], ['TypeScript', 'ts']]
        .filter(([, ext]) => existsSync(at('apps', 'exhibits', 'signal', `feed.${ext}`)))
        .map(([name, ext]) => ({name, ext, html: highlight(readFileSync(at('apps', 'exhibits', 'signal', `feed.${ext}`), 'utf8'), ext)}));
    const catalogue = JSON.parse(readFileSync(at('gallery', 'catalogue.json'), 'utf8'));
    const media = path => { assets.add(path); return `assets/${path}`; };
    write(out('index.html'), home({feeds, exhibits, entries: catalogue.entries.length, media}));
    write(out('gallery', 'index.html'), appPage('gallery', {exhibits}));
    write(out('studio', 'index.html'), appPage('studio', {}));
    write(out('404.html'), notFound());
    buildDocs(assets);
    for (const path of assets) copy(at(...path.split('/')), out('assets', ...path.split('/')));

    for (const [page, slug] of [['Nocturne-Gallery.html', 'catalogue'], ['Nocturne-Workshop.html', 'workshop']]) {
        const file = at('dist', page);
        if (!existsSync(file)) { console.warn(`skipped ${slug}/: no dist/${page} (run \`node site/build.mjs catalogue\`)`); continue; }
        write(out(slug, 'index.html'), cataloguePatch(readFileSync(file, 'utf8')));
    }
    let bytes = 0, count = 0;
    const walk = dir => { for (const e of readdirSync(dir, {withFileTypes: true})) e.isDirectory() ? walk(join(dir, e.name)) : (bytes += statSync(join(dir, e.name)).size, count++); };
    walk(out());
    console.log(`dist-site: ${count} files, ${(bytes / 1024 / 1024).toFixed(1)} MiB`);
}

const steps = process.argv.slice(2);
for (const step of steps.length ? steps : ['sdk', 'apps', 'catalogue', 'pages']) {
    if (step === 'sdk') run('node', [at('tools', 'gallery', 'build.mjs'), 'wasm']);
    else if (step === 'apps') buildApps();
    else if (step === 'catalogue') run('node', [at('tools', 'gallery', 'build.mjs'), 'pages']);
    else if (step === 'pages') buildPages();
    else { console.error(`unknown step ${step}`); process.exit(2); }
}
export {escapeHtml};
