import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync, existsSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {DOCS, docPage, docsIndex} from '../pages.mjs';
import {renderMarkdown} from '../markdown.mjs';
import {decorateCode, searchIndex} from '../docs-html.mjs';
import {search, words, snippet} from '../src/js/docs-search.mjs';

const repo = fileURLToPath(new URL('../../', import.meta.url));
const pages = DOCS.flatMap(g => g.pages.map(p => ({...p, group: g.name})));
const render = page => {
    const r = renderMarkdown(readFileSync(repo + page.source, 'utf8'));
    page.heading = r.title ?? page.title;
    return {html: r.html, page: docPage(page, decorateCode(r.html), r.headings), headings: r.headings};
};
const count = (s, re) => (s.match(re) ?? []).length;

test('every documentation page has the landmarks, one h1 and an id on each outline heading', () => {
    for (const p of pages) {
        if (!existsSync(repo + p.source)) continue;
        const {page, headings} = render(p);
        assert.equal(count(page, /<h1[ >]/g), 1, `${p.slug}: one h1`);
        assert.equal(count(page, /<main class="dx-main" id="content"/g), 1, p.slug);
        assert.equal(count(page, /<header class="topbar"/g), 1);
        assert.equal(count(page, /<footer class="site"/g), 1);
        assert.ok(page.includes('<a class="skip" href="#content">'), p.slug);
        for (const label of ['Site', 'Documentation', 'Footer', 'Previous and next pages']) assert.ok(page.includes(`aria-label="${label}"`), `${p.slug}: ${label}`);
        for (const h of headings) {
            assert.ok(page.includes(`id="${h.id}"`), `${p.slug}: id ${h.id}`);
            if (headings.length >= 2) assert.ok(page.includes(`<a href="#${h.id}">`), `${p.slug}: outline ${h.id}`);
        }
        assert.equal(page.includes('class="dx-toc"'), headings.length >= 2, p.slug);
    }
});

test('the policy allows no inline script or style, so the pages carry none', () => {
    for (const html of [docsIndex(), ...pages.slice(0, 6).map(p => render(p).page)]) {
        assert.ok(!/<script(?![^>]*\ssrc=)/.test(html), 'inline script');
        assert.ok(!/<style/.test(html), 'style element');
        assert.ok(!/\sstyle="/.test(html), 'style attribute');
        assert.ok(!/\son[a-z]+="/i.test(html), 'event handler attribute');
    }
});

test('previous and next follow the DOCS order, with none before the first or after the last', () => {
    const first = render(pages[0]).page, last = render(pages.at(-1)).page, mid = render(pages[1]).page;
    assert.ok(!first.includes('class="dx-prev"'));
    assert.ok(first.includes(`href="../../docs/${pages[1].slug}/" rel="next"`));
    assert.ok(!last.includes('class="dx-next"'));
    assert.ok(last.includes(`href="../../docs/${pages.at(-2).slug}/" rel="prev"`));
    assert.ok(mid.includes(`href="../../docs/${pages[0].slug}/" rel="prev"`) && mid.includes(`href="../../docs/${pages[2].slug}/" rel="next"`));
});

test('the docs index is a card grid, one card per page, and no table', () => {
    const html = docsIndex();
    assert.equal(count(html, /class="dx-card"/g), pages.length);
    assert.equal(count(html, /<section class="dx-section"/g), DOCS.length);
    assert.ok(!html.includes('<table'));
    assert.ok(!html.includes('class="dx-toc"'));
});

test('exactly one page is marked current in the sidebar', () => {
    const html = render(pages[3]).page;
    const nav = html.slice(html.indexOf('id="dx-nav"'), html.indexOf('</nav>', html.indexOf('id="dx-nav"')));
    assert.equal(count(nav, /aria-current="page"/g), 1);
    assert.ok(nav.includes(`href="../../docs/${pages[3].slug}/" aria-current="page"`));
});

test('search finds a page by title, a section by heading and a paragraph by its words', () => {
    const index = searchIndex(pages.filter(p => existsSync(repo + p.source)).map(p => ({slug: p.slug, title: p.title, group: p.group, html: render(p).html})));
    assert.equal(search(index, 'quickstart')[0].page.p, 'quickstart');
    const scene = search(index, 'scene documents');
    assert.equal(scene[0].page.p, 'scene');
    const deep = search(index, 'triggers schedules');
    assert.ok(deep.length > 0 && deep.every(h => h.score > 0));
    assert.deepEqual(search(index, ''), []);
    assert.deepEqual(search(index, 'zzzqqqxxnotaword'), []);
    // A hit with a heading links to a real id on its page.
    for (const hit of search(index, 'install')) {
        if (!hit.id) continue;
        const html = render(pages.find(p => p.slug === hit.page.p)).page;
        assert.ok(html.includes(`id="${hit.id}"`), `${hit.page.p}#${hit.id}`);
    }
    assert.ok(search(index, 'a', 5).length <= 5);
});

test('search helpers: words split on punctuation, snippet centres on the first hit', () => {
    assert.deepEqual(words('nt_tree, API!'), ['nt_tree', 'api']);
    const text = 'x'.repeat(300) + ' needle ' + 'y'.repeat(300);
    assert.ok(snippet(text, ['needle']).includes('needle'));
    assert.ok(snippet(text, ['needle']).startsWith('… '));
});
