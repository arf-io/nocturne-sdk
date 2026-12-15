// The front's own program, run outside a browser with the site's host module: that the page is handed only what
// changed, and what is handed over in a second of the hero standing still.
//
//   node site/test/front-program.mjs DIST-SITE
//
// DIST-SITE is a built site (node site/build.mjs).
import {readFileSync} from 'node:fs';
import {resolve} from 'node:path';
import {pathToFileURL} from 'node:url';

const site = resolve(process.argv[2] ?? 'dist-site');
globalThis.fetch = async url => new Response(readFileSync(String(url).split('?')[0]), {headers: {'content-type': 'application/wasm'}});
const {App} = await import(pathToFileURL(`${site}/js/host.mjs`).href);
const PART = {SKY: 0, STARS: 1, HAZE: 2, WORD: 3, STROKES: 4, LIGHTS: 5, SCREENS: 6};
let failed = 0;
const check = (what, right, found = '') => { console.log(`${right ? 'ok  ' : 'FAIL'} ${what}${right && found === '' ? '' : `: ${found}`}`); if (!right) failed++; };
const start = (name, args, env, clear) => App.start(`${site}/wasm/${name}.wasm`, {args, env}).then(app => { app.clear = clear; return app; });

// Departures shows the time of day, and two programs that read the machine's clock one after the other can read two
// seconds. Here it is a clock of the test's own, the same for both.
const day = {ms: 0};
Date.now = () => 1767225600000 + day.ms;

// Applying only the changes gives the grid that painting and reading every cell gives, at every picture, also while
// somebody points, turns and changes the colours.
async function same(name, args, env, clear, columns, rows) {
    const part = await start(name, args, env, clear), whole = await start(name, args, env, clear);
    whole.x.nw_every_frame(1);
    const acts = {80: app => app.pointer(0, columns - 12, 1), 110: app => app.pointer(0, columns >> 1, rows >> 1), 150: app => app.key(0x11000d),
                  180: app => app.pointer(0, 2, rows - 1), 200: app => app.key(0x32, 0, '2')};
    const grid = new Uint32Array(columns * rows * 4), texts = new Map();
    let wrong = 0, sent = 0, pictures = 0;
    for (let i = 0; i < 240; i++) {
        for (const app of [part, whole]) if (name === 'front') acts[i]?.(app);
        const t = i * 1e6 / 60;
        day.ms = t / 1000;
        const change = part.change(t, columns, rows), frame = whole.frame(t, columns, rows);
        if (change) {
            let from = 0;
            for (let r = 0; r < change.runs.length; r += 3)
                for (let x = change.runs[r + 1]; x < change.runs[r + 2]; x++, from++) {
                    const k = change.runs[r] * columns + x;
                    grid.set(change.words.subarray(from * 4, from * 4 + 4), k * 4);
                    if (change.texts.has(k)) texts.set(k, change.texts.get(k)); else texts.delete(k);
                }
            sent += from; pictures++;
        }
        if (frame.cells.some((v, k) => v !== grid[k])) wrong++;
        for (const [k, text] of frame.clusters) if (texts.get(k) !== text) { wrong++; break; }
    }
    check(`${name} ${args.join(' ')}: the changes alone make the same ${columns} by ${rows} cells in 240 pictures`, !wrong, wrong ? `${wrong} differ` : `${pictures} changed, ${sent} cells sent of ${240 * columns * rows}`);
}
const HOSTED = {NK_DRAWS: 'sky word screens'};
await same('front', [], HOSTED, true, 144, 62);
for (const id of ['orrery', 'prompts', 'signal', 'oblique', 'departures', 'radio']) await same('play', [id], {}, false, 154, 43);

// The hero once its text has arrived: the sky and the word move in every picture, and no cell is painted for them.
for (const [columns, rows] of [[144, 62], [256, 88], [55, 62]]) {
    const app = await start('front', [], HOSTED, true);
    const of = {}, told = {cells: 0, pictures: 0};
    let t = 0;
    const run = (seconds, count) => {
        for (const end = t + seconds * 1e6; t < end; t += 1e6 / 60) {
            const change = app.change(t, columns, rows);
            if (count && change) { told.pictures++; told.cells += change.words.length / 4; }
            for (const [name, part] of Object.entries(PART)) {
                const numbers = app.part(part);
                if (!numbers) continue;
                of[name] ??= {times: 0, bytes: 0};
                of[name].last = numbers;
                if (count) { of[name].times++; of[name].bytes += numbers.byteLength; }
            }
        }
    };
    run(4.5, false);
    const before = process.cpuUsage();
    run(1, true);              // the changing line arrives here
    run(2, false);
    const arriving = {...told};
    told.cells = told.pictures = 0;
    for (const part of Object.values(of)) part.times = part.bytes = 0;
    run(1, true);              // and stands here
    const spent = process.cpuUsage(before), size = `${columns} by ${rows}`;
    const bytes = Object.values(of).reduce((n, p) => n + p.bytes, 0);
    check(`${size}: no cell is painted while the line stands`, told.cells === 0, `${told.cells} cells in ${told.pictures} of 60 pictures`);
    check(`${size}: the numbers of the sky, the word, the lights and the screens come to less than 1 KiB a picture`, bytes / 60 < 1024, `${Math.round(bytes / 60)} bytes`);
    check(`${size}: the stars, the haze's colours and the strokes are handed over once`, !of.STARS.times && !of.HAZE.times && !of.STROKES.times,
          `${of.STARS.last.byteLength}, ${of.HAZE.last.byteLength} and ${of.STROKES.last.byteLength} bytes`);
    check(`${size}: while the line arrives only its own rows change`, arriving.cells <= 60 * columns * 2, `${Math.round(arriving.cells / 60)} cells a picture`);
    console.log(`     ${((spent.user + spent.system) / 1000 / 240).toFixed(3)} processor milliseconds a picture`);
    const screens = of.SCREENS.last.subarray(9), names = [];
    for (let i = 0; i < screens.length; i += 9) names.push(`${app.name(screens[i + 1])} at ${screens[i + 2]},${screens[i + 3].toFixed(1)} of ${screens[i + 4]}x${screens[i + 5]}`);
    check(`${size}: the middle screen and the one at either side are named`, names.length >= 3, names.join('; '));

    // Less motion: one still sky, a finished word, and nothing asked for again.
    const still = await start('front', [], HOSTED, true);
    still.reduced = true;
    still.change(0, columns, rows);
    for (const part of Object.values(PART)) still.part(part);
    let again = 0;
    for (let i = 1; i < 120; i++) { if (still.change(i * 1e6 / 60 + 5e6, columns, rows)) again++; for (const part of Object.values(PART)) if (still.part(part)) again++; }
    check(`${size}: less motion draws one picture and rests`, again <= 2, `${again} changes after the first`);
}

// How many stars of the numbers handed over are in view (apps/kit/nk_sky.h has their order).
function inView(sky, stars, columns, rows) {
    const dot = (p, at) => p[0] * sky[at] + p[1] * sky[at + 1] + p[2] * sky[at + 2];
    let seen = 0;
    for (let i = 0; i < stars.length; i += 7) {
        const p = [0, 1, 2].map(k => stars[i + k] + sky[11 + k]), z = dot(p, 6);
        if (z >= 1.2 && Math.hypot(...p) <= sky[17] && Math.abs(dot(p, 0)) <= z * sky[9] && Math.abs(dot(p, 3)) <= z * sky[9] * 2 * rows / columns) seen++;
    }
    return seen;
}

// The stars drift past the camera and never run out, and are told from near the camera, so that an hour later their
// places are as exact as at the start.
{
    const [columns, rows] = [144, 62], app = await start('front', [], HOSTED, true), counts = [];
    let sky, stars, far = 0, off = 0;
    for (const seconds of [1, 5, 10, 15, 20, 25, 35, 3600, 3610]) {
        for (const before of [2, 1, 0]) {
            app.change((seconds - before / 60) * 1e6, columns, rows);
            sky = app.part(PART.SKY) ?? sky;
            stars = app.part(PART.STARS) ?? stars;
        }
        counts.push(inView(sky, stars, columns, rows));
        for (let i = 0; i < stars.length; i++) if (i % 7 < 3) far = Math.max(far, Math.abs(stars[i]));
        off = Math.max(off, ...sky.subarray(11, 14).map(Math.abs));
    }
    check('as many stars are in view after 5 to 35 seconds and an hour as at the start', counts[0] > 60 && Math.min(...counts) > counts[0] * 0.75 && Math.max(...counts) < counts[0] * 1.35, counts.join(', '));
    check('their places are told from near the camera, an hour later too', off < 60 && far < sky[17] + 60, `${off.toFixed(1)}, and as far as ${far.toFixed(0)} units`);
}

// Less motion: an exhibit that only moves stands still. What shows something arriving goes on showing it.
for (const id of ['orrery', 'prompts', 'signal', 'oblique', 'departures', 'radio']) {
    const app = await start('play', [id], {NK_PACE: 'display'}, false);
    app.reduced = true;
    let again = 0;
    for (let i = 0; i < 300; i++) { day.ms = i * 1e3 / 60; if (app.change(i * 1e6 / 60, 154, 43) && i >= 120) again++; }
    if (id === 'orrery') check(`${id}: with less motion the model stands`, again === 0, `${again} changes in three seconds`);
    else console.log(`     ${id}, with less motion: ${again} changes in three seconds`);
}

// The doors are all there from the narrowest phone up.
for (const columns of [45, 48, 55, 90, 144]) {
    const app = await start('front', [], HOSTED, false), {cells} = app.frame(2e6, columns, 62);
    const row = String.fromCodePoint(...Array.from({length: columns}, (_, x) => cells[(columns + x) * 4] || 32));
    check(`${columns} columns: the name and the four doors are on the top line`, /N ?O ?C ?T ?U ?R ?N ?E.*gallery.*studio.*docs.*source/.test(row), row.trim());
}

// What a picture of each exhibit costs at the size it hangs, at its own pace and at the display's.
for (const id of ['orrery', 'prompts', 'signal', 'oblique', 'departures', 'radio']) for (const pace of ['its own', 'display']) {
    const app = await start('play', [id], pace === 'display' ? {NK_PACE: 'display'} : {}, false);
    let t = 0, pictures = 0, cells = 0;
    for (let i = 0; i < 60; i++, t += 1e6 / 60) { day.ms = t / 1e3; app.change(t, 154, 43); }
    const before = process.cpuUsage();
    for (let i = 0; i < 120; i++, t += 1e6 / 60) { day.ms = t / 1e3; const change = app.change(t, 154, 43); if (change) { pictures++; cells += change.words.length / 4; } }
    const spent = process.cpuUsage(before), ms = (spent.user + spent.system) / 1000;
    console.log(`     ${id}, at ${pace === 'display' ? "the display's" : 'its own'} pace: ${pictures / 2} of 60 pictures a second, ${Math.round(cells / Math.max(1, pictures))} of ${154 * 43} cells in each, ${(ms / Math.max(1, pictures)).toFixed(1)} processor milliseconds each`);
}
process.exit(failed ? 1 : 0);
