// The top of the front page as a visitor uses it, in headless Chrome against the built site: the exhibit in the middle
// runs beside the page and the others rest, a click steps into it, a name or an arrow key brings another to the
// middle, a finger that scrolls presses nothing, and a lost graphics context comes back.
//   node site/test/front-page.mjs DIST_DIR [--pictures DIR]
// It serves DIST_DIR itself on a free local port. Exits 1 with the reasons when a check fails.
import {readFileSync, statSync} from 'node:fs';
import {createServer} from 'node:http';
import {extname, join, normalize} from 'node:path';
import {launch, patience} from '../../tools/gallery/chrome.mjs';

const dist = process.argv[2] ?? 'dist-site', pictures = process.argv.indexOf('--pictures') < 0 ? null : process.argv[process.argv.indexOf('--pictures') + 1];
const types = {'.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.wasm': 'application/wasm',
               '.json': 'application/json', '.png': 'image/png', '.svg': 'image/svg+xml', '.woff2': 'font/woff2'};
const server = createServer((request, response) => {
    const path = decodeURIComponent(new URL(request.url, 'http://local').pathname);
    let file = join(dist, normalize(path).replace(/^(\.\.[\/\\])+/, ''));
    try {
        if (statSync(file).isDirectory()) file = join(file, 'index.html');
        response.writeHead(200, {'content-type': types[extname(file)] ?? 'application/octet-stream'});
        response.end(readFileSync(file));
    } catch { response.writeHead(404); response.end(); }
});
await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
const base = `http://127.0.0.1:${server.address().port}/`;
const wait = ms => new Promise(r => setTimeout(r, ms * patience()));
const failures = [];
const expect = (condition, message) => { console.log(`${condition ? 'ok  ' : 'FAIL'} ${message}`); if (!condition) failures.push(message); };
const browser = await launch({width: 1280, height: 1100, scale: 1});

const STAGE = `document.querySelector('.hero .stage')?.stage`;
// What hangs: the exhibit in the middle, and how many pictures each has sent.
const hung = page => page.evaluate(`(() => { const s = ${STAGE}, n = s.places, at = s.grid(), list = [];
    for (let i = 9; i + 9 <= n.length; i += 9) { const r = s.slots.get(n[i]); list.push({id: s.app.name(n[i + 1]), away: Math.abs(n[i + 2] - (at.columns - n[i + 4]) / 2) / n[i + 4],
        frames: r?.frames ?? 0, beside: !!r?.worker, failed: r?.failed ?? null,
        x: (at.x + (n[i + 2] + n[i + 4] / 2) * at.unit) / at.pixel, y: (n[i + 3] + n[i + 5] / 2) * at.unit * 2 / at.pixel}); }
    return list; })()`);
const middle = async page => (await hung(page)).find(s => s.away < 0.05);
// Which exhibit comes to rest in the middle, however long that takes a busy machine: the row has stood for a second.
const turned = async (page, from, reads = 5) => {
    let last = null, since = 0;
    for (let i = 0; i < 150; i++) {
        const there = await middle(page);
        if (there?.id !== last?.id) since = 0; else if (there && there.id !== from && ++since >= reads) return there;
        last = there;
        await wait(200);
    }
    return null;
};
// Where a piece of the front's own text stands on the page.
const text = (page, what) => page.evaluate(`(() => { const s = ${STAGE}, t = s.text, at = s.grid(), want = [...${JSON.stringify(what)}].map(c => c.codePointAt(0));
    for (let i = 0; i + want.length <= t.scalars.length; i++) if (want.every((c, k) => t.scalars[i + k] === c))
        return {x: (at.x + (i % t.columns + want.length / 2) * at.unit) / at.pixel, y: (Math.floor(i / t.columns) + 0.5) * at.unit * 2 / at.pixel};
    return null; })()`);
async function front({reduced = false, touch = false} = {}) {
    const page = await browser.page('about:blank', {width: 1280, height: 1100});
    if (reduced) await page.call('Emulation.setEmulatedMedia', {features: [{name: 'prefers-reduced-motion', value: 'reduce'}]});
    if (touch) await page.call('Emulation.setTouchEmulationEnabled', {enabled: true, maxTouchPoints: 1});
    await page.call('Page.navigate', {url: base});
    // With less motion an exhibit may have one picture to show until its numbers change.
    await page.waitFor(`${STAGE} && [...${STAGE}.slots.values()].some(r => r.frames > ${reduced ? 0 : 2})`, 90000);
    await page.waitFor(`${STAGE}.at > 4500`, 60000);          // the names and the line under the exhibit have come
    return page;
}
const click = async (page, {x, y}) => { await page.mouse('mouseMoved', x, y, {button: 'none'}); await page.mouse('mousePressed', x, y); await page.mouse('mouseReleased', x, y); };
const stepped = page => page.waitFor(`location.pathname.endsWith('/gallery/') && location.hash`, 30000).catch(() => page.evaluate('location.href'));

try {
    let page = await front();
    expect(await page.evaluate(`${STAGE}.painter`) === 'LayerCanvas', 'the front is drawn with WebGL2');
    let there = await middle(page);
    expect(there?.beside && !there.failed, `the exhibit in the middle (${there?.id}) runs in a thread of its own`);
    await page.waitFor(`[...${STAGE}.slots.values()].every(r => r.clock >= 3000)`, 60000).catch(() => {});
    await wait(500);
    const before = await hung(page);
    await wait(2500);
    const after = await hung(page);
    for (const s of after) {
        const sent = s.frames - (before.find(b => b.id === s.id)?.frames ?? 0);
        if (s.away < 0.05) expect(sent > 0, `${s.id}, in the middle, runs: ${sent} pictures`);
        else expect(sent <= 1, `${s.id}, at the side, rests: ${sent} pictures`);
    }

    // A name brings its exhibit to the middle and the page stays where it is.
    const name = await text(page, 'SIGNAL DESK');
    expect(!!name, 'the exhibits are named');
    if (name) await click(page, name);
    there = await turned(page, there.id);
    expect(there?.id === 'signal', `its name brings an exhibit to the middle: ${there?.id}`);
    expect(await page.evaluate('location.pathname') === '/', 'and the page stays');

    // The graphics card's context is lost and comes back: everything is made again, and the page goes on.
    const drawn = await page.evaluate(`(async () => { const s = ${STAGE}, lose = s.layers.gl.getExtension('WEBGL_lose_context');
        lose.loseContext(); await new Promise(r => setTimeout(r, 300)); lose.restoreContext(); await new Promise(r => setTimeout(r, 1500));
        const a = s.pictures; await new Promise(r => setTimeout(r, 1500)); return [a, s.pictures, s.layers.gl.getError(), s.dead ?? false, s.layers.lost]; })()`);
    expect(drawn[1] > drawn[0] && drawn[2] === 0 && !drawn[3] && !drawn[4], `after a lost context the page is drawn again: ${JSON.stringify(drawn)}`);
    if (pictures) await page.screenshot(join(pictures, 'after-a-lost-context.png'));

    // A click on the exhibit steps into it.
    await click(page, there);
    expect(await stepped(page) === '#signal', `a click steps into it: ${await page.evaluate('location.href')}`);
    const errors = page.logs.filter(line => /^(exception|error)/.test(line));
    expect(!errors.length, `no error is logged${errors.length ? `: ${errors.slice(0, 3).join(' | ')}` : ''}`);
    await page.close();

    // The same with the keyboard.
    page = await front();
    const first = (await middle(page)).id;
    await page.evaluate(`document.querySelector('.hero canvas').focus({preventScroll: true})`);
    for (const type of ['rawKeyDown', 'keyUp']) await page.key(type, {key: 'ArrowRight', code: 'ArrowRight', windowsVirtualKeyCode: 39});
    const second = (await turned(page, first))?.id;
    expect(second && second !== first, `the right arrow brings the next one: ${first}, then ${second}`);
    for (const type of ['rawKeyDown', 'keyUp']) await page.key(type, {key: 'Enter', code: 'Enter', windowsVirtualKeyCode: 13});
    expect(await stepped(page) === `#${second}`, `Enter steps into it: ${await page.evaluate('location.href')}`);
    await page.close();

    // A finger: scrolling past the exhibit opens nothing, a tap on it does.
    page = await front({touch: true});
    there = await middle(page);
    const finger = (type, y) => page.call('Input.dispatchTouchEvent', {type, touchPoints: type === 'touchEnd' ? [] : [{x: there.x, y}]});
    await finger('touchStart', there.y);
    for (let i = 1; i <= 10; i++) await finger('touchMove', there.y - i * 20);
    await finger('touchEnd');
    await wait(800);
    expect(await page.evaluate('location.pathname') === '/', 'a finger that scrolls past the exhibit opens nothing');
    const scrolled = await page.evaluate('scrollY');
    expect(scrolled > 0, `and the page scrolls: ${scrolled} pixels`);
    await page.evaluate('scrollTo(0, 0)');
    await wait(500);
    // The next one comes by itself while nobody has chosen, so the tap is on one that has only just come.
    there = await turned(page, (await middle(page))?.id ?? null, 2);
    await finger('touchStart', there.y);
    await finger('touchEnd');
    expect(await stepped(page) === `#${there.id}`, `a tap steps into it: ${there.id}, then ${await page.evaluate('location.href')}`);
    await page.close();

    // A machine that needs 600 ms for a picture shows fewer pictures of the same motion. Out of sight the clock stands.
    page = await front();
    const [own, passed, shown] = await page.evaluate(`(async () => { const s = ${STAGE}, wait = ms => new Promise(r => setTimeout(r, ms));
        s.picture = t => { for (const from = performance.now(); performance.now() - from < 600;); return Object.getPrototypeOf(s).picture.call(s, t); };
        await wait(2000);
        const at = s.at, from = performance.now(), n = s.pictures;
        while (performance.now() - from < 6000 || s.pictures - n < 4) await wait(50);
        const result = [s.at - at, performance.now() - from, s.pictures - n];
        delete s.picture;
        return result; })()`);
    expect(Math.abs(own / passed - 1) < 0.3, `a slow machine keeps the pace: ${Math.round(own)} ms of the program's time in ${Math.round(passed)} ms, with ${shown} pictures`);
    await page.evaluate(`scrollTo({top: 6000, behavior: 'instant'})`);
    await page.waitFor(`${STAGE}.visible === false`, 10000);
    const left = await page.evaluate(`${STAGE}.at`);
    await wait(3000);
    await page.evaluate(`scrollTo({top: 0, behavior: 'instant'})`);
    await page.waitFor(`${STAGE}.visible && ${STAGE}.at > ${left}`, 20000);
    const back = await page.evaluate(`${STAGE}.at`);
    expect(back - left < 2000, `and out of sight its clock stands: ${Math.round(back - left)} ms passed for it in three seconds and more`);
    await page.close();

    // Less motion: the sky, the word and the row stand, and what is drawn again is only what an exhibit changes.
    page = await front({reduced: true});
    await wait(2000);
    const still = await page.evaluate(`(async () => { const s = ${STAGE}, sky = s.layers.parts[0].slice(), n = s.places.slice(), a = s.pictures; await new Promise(r => setTimeout(r, 3000));
        return [sky.every((v, i) => v === s.layers.parts[0][i]), n.every((v, i) => v === s.places[i]), s.pictures - a, [...s.slots.values()].map(r => r.frames)]; })()`);
    expect(still[0] && still[1], `with less motion the sky and the row stand still; ${still[2]} pictures in three seconds for what the exhibits change`);
    await page.close();
} finally {
    await browser.close();
    server.close();
}
if (failures.length) { console.log(`${failures.length} failed`); process.exit(1); }
console.log('front page: ok');
