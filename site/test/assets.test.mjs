// The pages ask for the script and the stylesheet by a hash of their content.
import test from 'node:test';
import assert from 'node:assert/strict';
import {appPage, notFound, setAssetVersions} from '../pages.mjs';

test('a page names its script and stylesheet by the versions the build gives', () => {
    setAssetVersions({script: 'abc123', css: 'def456'});
    const studio = appPage('studio', {});
    assert.match(studio, /js\/site\.mjs\?v=abc123"/);
    assert.match(studio, /site\.css\?v=def456"/);
    assert.match(notFound(), /site\.css\?v=def456"/);
    setAssetVersions({script: 'zzz999', css: 'def456'});
    assert.match(appPage('studio', {}), /js\/site\.mjs\?v=zzz999"/);
    setAssetVersions();
    assert.match(appPage('studio', {}), /js\/site\.mjs"/);
    assert.match(notFound(), /site\.css"/);
});

test('every page names the whole version it was built from', async () => {
    const {readFileSync} = await import('node:fs');
    const {home} = await import('../pages.mjs');
    const version = /project\(Nocturne VERSION ([\d.]+)/.exec(readFileSync(new URL('../../CMakeLists.txt', import.meta.url), 'utf8'))[1];
    for (const html of [home({feeds: [], exhibits: [], entries: 0, media: path => path}), appPage('studio', {}), appPage('gallery', {exhibits: []}), notFound()]) {
        const footer = /<footer class="site">[\s\S]*?<\/footer>/.exec(html);
        if (footer) assert.ok(footer[0].includes(`/releases/tag/Nocturne-v${version}">Nocturne SDK ${version}</a>`), footer[0]);
    }
    assert.match(home({feeds: [], exhibits: [], entries: 0, media: path => path}), /<footer class="site">/);
});

test('only the Studio page may reach the font host; every other page reaches the site alone', () => {
    const policy = html => /http-equiv="Content-Security-Policy" content="([^"]*)"/.exec(html)[1];
    const connect = html => /connect-src ([^;]*)/.exec(policy(html))[1];
    assert.equal(connect(appPage('studio', {})), "'self' https://raw.githubusercontent.com");
    assert.equal(connect(appPage('gallery', {exhibits: []})), "'self'");
    assert.equal(connect(notFound()), "'self'");
    // Nothing else in any policy names a host.
    for (const html of [appPage('studio', {}), appPage('gallery', {exhibits: []}), notFound()])
        assert.equal(policy(html).replace('https://raw.githubusercontent.com', '').includes('http'), false);
});

test("the front page's Studio is a demonstration that opens the Studio page, and takes no input itself", async () => {
    const {home} = await import('../pages.mjs');
    const html = home({feeds: [], exhibits: [], entries: 0, media: path => `assets/${path}`});
    const section = /<section id="studio"[\s\S]*?<\/section>/.exec(html)[0];
    const stage = /<div class="stage[^>]*data-app="studio"[^>]*>/.exec(section)[0];
    // No keys, no wheel, and not marked as something to click into.
    assert.match(stage, /data-keys="none"/);
    assert.match(stage, /data-wheel="never"/);
    assert.doesNotMatch(stage, /data-tab/);
    assert.doesNotMatch(stage, /class="stage interactive"/);
    assert.match(section, /<canvas tabindex="-1"/);
    // It still demonstrates itself.
    assert.match(stage, /data-demo="studio"/);
    // One link lies over the stage, in the same box, and goes to the Studio page.
    const box = /<div class="opens">([\s\S]*?)<\/div>\s*<p class="caption">/.exec(section)[1];
    assert.match(box, /<div class="stage[^>]*data-app="studio"/);
    const links = [...box.matchAll(/<a class="open" href="([^"]*)" aria-label="([^"]*)">/g)];
    assert.equal(links.length, 1);
    assert.equal(links[0][1], 'studio/');
    assert.equal(links[0][2], 'Open the Studio in the whole window');
    // The page no longer tells a visitor to work in the small one, or lists its keys there.
    assert.doesNotMatch(section, /it is yours/);
    assert.doesNotMatch(section, /<kbd>/);
    assert.match(section, /Click it to open the Studio\./);
    // The other stages of the front page are as they were: none of them sits under an opening link.
    assert.equal([...html.matchAll(/class="opens"/g)].length, 1);
});

test('the stylesheet lays the opening link over the whole of its stage', async () => {
    const {readFileSync} = await import('node:fs');
    const css = readFileSync(new URL('../src/site.css', import.meta.url), 'utf8');
    assert.match(css, /\.opens \{ position: relative; \}/);
    assert.match(css, /\.opens \.open \{ position: absolute; inset: 0;/);
});
