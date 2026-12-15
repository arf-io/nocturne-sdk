// What the front page's hero takes from the applications, checked against their sources: the exhibits it names
// (apps/front/page.c), and the layout of the numbers the page is handed (apps/kit/nk.h, nk_sky.h).
import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

const read = path => readFileSync(new URL(`../../${path}`, import.meta.url), 'utf8');

test('each exhibit of the front has the title and the line it has in the Gallery', () => {
    const table = read('apps/front/page.c').match(/static const Piece pieces\[\] = \{([\s\S]*?)\n\};/)[1];
    const pieces = [...table.matchAll(/\{"([a-z]+)", "([^"]+)", "([^"]+)"\}/g)];
    assert.ok(pieces.length >= 3, 'the front names its exhibits');
    const order = read('apps/exhibits/ORDER').split('\n').map(s => s.trim());
    for (const [, id, title, line] of pieces) {
        assert.ok(order.includes(id), `${id} is an exhibit`);
        const spec = read(`apps/exhibits/${id}/feed.c`);
        assert.equal(spec.match(/\.title = "([^"]+)"/)[1], title);
        assert.equal(spec.match(/\.line = "([^"]+)"/)[1], line);
    }
});

test('the page reads a part where the kit writes it', () => {
    const kit = read('apps/kit/nk.h'), sky = read('apps/kit/nk_sky.h'), layers = read('site/src/js/layers.mjs'), front = read('site/src/js/front.mjs');
    const parts = kit.match(/typedef enum NkPart \{([^}]*)\}/)[1].replace(/\/\*[\s\S]*?\*\//g, '').split(',').map(s => s.trim()).filter(Boolean);
    const named = Object.fromEntries([...layers.match(/export const PART = \{([^}]*)\}/)[1].matchAll(/(\w+): (\d+)/g)].map(m => [m[1], Number(m[2])]));
    assert.deepEqual(Object.keys(named).map(name => parts.indexOf(`NK_PART_${name}`)), Object.values(named));
    const number = (text, name) => Number(text.match(new RegExp(`\\b${name} = (\\d+)`))[1]);
    assert.equal(number(layers, 'LIGHT'), number(kit, 'NK_LIGHT_NUMBERS'));
    assert.equal(number(layers, 'STAR'), number(sky, 'NK_STAR_NUMBERS'));
    assert.equal(number(layers, 'STROKE'), number(read('apps/front/page.c'), 'STROKE_NUMBERS'));
    assert.equal(number(front, 'SCREEN'), number(kit, 'NK_SCREEN_NUMBERS'));
    assert.equal(number(sky, 'NK_SKY_NUMBERS'), 31);
});
