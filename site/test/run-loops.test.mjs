// A program of the kit links with one of two run loops: nk_app.c in a terminal or a window, nk_web.c in a page. What the
// first offers the second must offer too, or the page's program does not link, which a build shows only after minutes.
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

const defined = name => {
    const text = readFileSync(new URL(`../../apps/kit/${name}`, import.meta.url), 'utf8');
    return new Set([...text.matchAll(/^(?!static)[A-Za-z][\w *]*?\b(nk_\w+)\([^;{]*\)\s*\{/gm)].map(m => m[1]));
};

test('the page offers every function of the kit that a terminal program has', () => {
    const terminal = defined('nk_app.c'), page = defined('nk_web.c');
    assert.ok(terminal.size >= 8, `only ${terminal.size} functions found in nk_app.c`);
    assert.deepEqual([...terminal].filter(name => !page.has(name)), []);
});
