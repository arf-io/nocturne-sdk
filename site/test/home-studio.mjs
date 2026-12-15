// The Studio on the front page is a demonstration: a click anywhere on it, or Enter on its link, opens the
// Studio page, and no click reaches the Studio under the link. In headless Chrome against the built site.
//   node site/test/home-studio.mjs DIST_DIR
// It serves DIST_DIR itself on a free local port. Exits 1 with the reasons when a check fails.
import {readFileSync, statSync} from 'node:fs';
import {createServer} from 'node:http';
import {extname, join, normalize} from 'node:path';
import {launch, patience} from '../../tools/gallery/chrome.mjs';

const dist = process.argv[2] ?? 'dist-site';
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
const expect = (condition, message) => { if (!condition) failures.push(message); };

const browser = await launch({width: 1500, height: 900, scale: 1});

// The front page, scrolled to its Studio and with that stage running.
async function front(still = false) {
    const page = await browser.page('about:blank', {width: 1500, height: 900});
    if (still) await page.call('Emulation.setEmulatedMedia', {features: [{name: 'prefers-reduced-motion', value: 'reduce'}]});
    await page.call('Page.navigate', {url: base});
    await page.waitFor(`document.querySelector('#studio .stage')`, 30000);
    // A stage starts when it comes into view, and the page above it goes on taking its size after the first
    // scroll, the later the busier the machine: so scroll to it again until it runs, not once and hope.
    let running = false;
    for (let attempt = 0; attempt < 24 && !running; attempt++) {
        await page.evaluate(`document.querySelector('#studio .opens').scrollIntoView({block: 'center'})`);
        running = await page.waitFor(`document.querySelector('#studio .stage')?.dataset.state === 'running'`, 5000).then(() => true, () => false);
    }
    if (!running) throw new Error(`the front page's Studio stage did not start: ${await page.evaluate(`document.querySelector('#studio .stage')?.dataset.state`)}`);
    await wait(500);
    // Again, now that the page above it has taken its size: the whole stage is to be in the window.
    await page.evaluate(`document.querySelector('#studio .opens').scrollIntoView({block: 'center'})`);
    await wait(200);
    return page;
}
const where = page => page.evaluate(`location.pathname`);
// The Studio page has arrived and its own stage, the whole window, is running.
const arrived = async page => {
    await page.waitFor(`location.pathname.endsWith('/studio/') && document.querySelector('.stage')?.dataset.state === 'running'`, 60000).catch(() => {});
    return page.evaluate(`({path: location.pathname, app: document.querySelector('.stage')?.dataset.app, state: document.querySelector('.stage')?.dataset.state,
                            whole: document.body.classList.contains('app'), tray: !!document.getElementById('tray')})`);
};

try {
    // 1. What lies where: the link covers the whole stage, and a point anywhere on the stage is the link's.
    let page = await front();
    const laid = await page.evaluate(`(() => {
        const stage = document.querySelector('#studio .stage').getBoundingClientRect(), link = document.querySelector('#studio .opens a.open');
        const box = link.getBoundingClientRect();
        const at = (fx, fy) => { const el = document.elementFromPoint(stage.left + stage.width * fx, stage.top + stage.height * fy); return !!el && !!el.closest('#studio .opens a.open'); };
        const label = link.querySelector('span').getBoundingClientRect();
        return {stage: [stage.left, stage.top, stage.width, stage.height].map(Math.round), link: [box.left, box.top, box.width, box.height].map(Math.round),
                hits: [[0.5, 0.5], [0.05, 0.1], [0.95, 0.1], [0.05, 0.9], [0.95, 0.9], [0.25, 0.4]].map(([x, y]) => at(x, y)),
                seen: stage.top >= 0 && stage.bottom <= innerHeight && stage.left >= 0 && stage.right <= innerWidth, window: [innerWidth, innerHeight],
                label: label.width > 0 && label.height > 0 && label.top >= stage.top && label.bottom <= stage.bottom, text: link.textContent.trim(),
                keys: document.querySelector('#studio .stage').dataset.keys, tab: document.querySelector('#studio .stage canvas').tabIndex,
                cx: Math.round(stage.left + stage.width / 2), cy: Math.round(stage.top + stage.height / 2)};
    })()`);
    expect(laid.stage[2] > 400 && laid.stage[3] > 200, `home: the Studio's stage has no size to speak of: ${laid.stage}`);
    expect(laid.link.every((v, i) => Math.abs(v - laid.stage[i]) <= 2), `home: the link does not cover the stage: link ${laid.link}, stage ${laid.stage}`);
    expect(laid.seen, `home: the whole stage is not in the window, so its points cannot be asked about: stage ${laid.stage}, window ${laid.window}`);
    expect(laid.hits.every(Boolean), `home: a point on the stage is not the link's (centre, four corners, the shelf): ${laid.hits}`);
    expect(laid.label && laid.text === 'Open the Studio', `home: the words on the link are not shown inside the stage, or are not "Open the Studio": ${JSON.stringify(laid.text)}`);
    expect(laid.keys === 'none' && laid.tab === -1, `home: the stage under the link still takes keys or the tab stop: keys ${laid.keys}, tabindex ${laid.tab}`);

    // 2. A click on the shelf of the demonstration, where a click used to place a material, opens the Studio page.
    const frames = `document.querySelector('#studio .stage').stage.app`;
    const x = laid.stage[0] + Math.round(laid.stage[2] * 0.05), y = laid.stage[1] + Math.round(laid.stage[3] * 0.2);
    await page.mouse('mouseMoved', x, y);
    await page.mouse('mousePressed', x, y);
    await page.mouse('mouseReleased', x, y);
    let there = await arrived(page);
    expect(there.path.endsWith('/studio/'), `click: a click on the demonstration did not open the Studio page: now at ${there.path}`);
    expect(there.app === 'studio' && there.state === 'running' && there.whole && there.tray,
           `click: the page it opened is not the running whole-window Studio with its tray: ${JSON.stringify(there)}`);
    await page.close();

    // 3. The keyboard: the link takes the focus, and Enter opens the Studio page.
    page = await front();
    const focused = await page.evaluate(`(() => { const link = document.querySelector('#studio .opens a.open'); link.focus(); return document.activeElement === link; })()`);
    expect(focused, 'keys: the link over the demonstration cannot take the focus');
    await page.key('rawKeyDown', {key: 'Enter', code: 'Enter', windowsVirtualKeyCode: 13});
    await page.key('char', {key: 'Enter', code: 'Enter', text: '\r'});
    await page.key('keyUp', {key: 'Enter', code: 'Enter', windowsVirtualKeyCode: 13});
    there = await arrived(page);
    expect(there.path.endsWith('/studio/'), `keys: Enter on the focused link did not open the Studio page: now at ${there.path}`);
    await page.close();

    // 4. Refused: a key typed with the pointer over the demonstration, and its canvas given the focus by script
    // (a visitor cannot give it: it is no tab stop and the link takes every click), does not reach the Studio.
    page = await front();
    await page.evaluate(`(() => { const app = ${frames}; app.typed = 0; const key = app.key.bind(app); app.key = (...a) => { if (a[2] === 'z') app.typed++; return key(...a); };
                                  document.querySelector('#studio .stage canvas').focus(); return true; })()`);
    await page.mouse('mouseMoved', laid.cx, laid.cy);
    for (const type of ['rawKeyDown', 'char', 'keyUp']) await page.key(type, {key: 'z', code: 'KeyZ', text: type === 'char' ? 'z' : undefined, windowsVirtualKeyCode: 90});
    await wait(300);
    const typed = await page.evaluate(`${frames}.typed`);
    expect(typed === 0, `refuse: a key typed at the front page reached the demonstration (${typed} times)`);
    expect((await where(page)) === '/', `refuse: typing at the front page left it: ${await where(page)}`);
    await page.close();

    // 5. A visitor who has asked for reduced motion sees the finished screen, standing still: the steps are taken out
    // of sight, and the playing and the code view that end the demonstration are left out.
    page = await front(true);
    const made = await page.waitFor(`document.querySelector('#studio .stage').dataset.made === 'true'`, 30000).then(() => true, () => false);
    expect(made, 'still: with reduced motion the demonstration never finishes its screen');
    await wait(400);
    const rows = () => page.evaluate(`(() => {
        const f = document.querySelector('#studio .stage').stage.app.shown, out = [];
        for (let y = 0; y < f.rows; y++) {
            let line = '';
            for (let x = 0; x < f.columns; x++) { const c = f.cells[(y * f.columns + x) * 4]; line += c >= 32 ? String.fromCodePoint(c) : ' '; }
            out.push(line);
        }
        return out;
    })()`);
    const first = await rows();
    expect(first.some(line => /value\W+96\b/.test(line)), `still: the finished screen does not hold the bar's value of 96:\n${first.join('\n')}`);
    expect(await page.evaluate(`getComputedStyle(document.querySelector('#studio .stage canvas')).visibility === 'visible'`), 'still: the finished screen is not shown');
    // What the last step said leaves the bottom line after a few seconds, once. After that nothing changes any more.
    let before = first, moved = [];
    for (let look = 0; look < 12; look++) {
        await wait(1500);
        const now = await rows();
        moved = now.flatMap((line, y) => line === before[y] ? [] : [`${y}: ${before[y].trim()} -> ${line.trim()}`]);
        if (!moved.length) break;
        before = now;
    }
    expect(!moved.length, `still: the screen went on moving for a visitor who has asked for reduced motion:\n${moved.join('\n')}`);
    await page.close();
} catch (error) {
    failures.push(`the run stopped: ${error.message}`);
} finally {
    await browser.close();
    server.close();
}
if (failures.length) { console.log(failures.join('\n')); process.exit(1); }
console.log('home studio: the demonstration is one link; a click and Enter open the Studio page; keys do not reach it');
