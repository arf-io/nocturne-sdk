// The sky the page draws from the front's numbers (site/src/js/layers.mjs) is the sky the program draws in cells in a
// terminal: the same haze in the same place, and a star where the cells have a star. Runs the front twice in headless
// Chrome, once with the page drawing its sky and once with the program drawing it, and compares them at three moments.
//   node site/test/sky.mjs DIST-SITE [--tolerance 6] [--pictures DIR]
// The haze: the middle value of the pixels of a cell's upper and lower half against the cell's own two colours, out of
// 255, where no star is. The stars: something brighter than the haze within a cell of where the cells have one, at least
// twice as often as chance puts it there. How many of the stars themselves and of the cells of their streaks are found is
// printed: the page draws a streak as a thin line that fades out, the cells as dots of one brightness, so the two differ
// where a streak ends. CHROME names the browser.
import {createServer} from 'node:http';
import {mkdirSync, readFileSync, writeFileSync} from 'node:fs';
import {extname, join, normalize, resolve} from 'node:path';
import {launch} from '../../tools/gallery/chrome.mjs';

const argv = process.argv.slice(2);
const option = (name, fallback) => { const i = argv.indexOf('--' + name); return i < 0 ? fallback : argv[i + 1]; };
const dist = resolve(argv[0] ?? 'dist-site'), tolerance = Number(option('tolerance', 6)), pictures = option('pictures', null);

const PAGE = `<!doctype html><meta charset="utf-8"><body style="margin:0;background:#000"><canvas id="page"></canvas>
<script type="module">
import {App} from './js/host.mjs';
import {LayerCanvas, CellLayer, PART} from './js/layers.mjs';
const SEEN = 64, columns = 140, rows = 50, unit = 10, report = [];
const canvas = document.getElementById('page'), layers = LayerCanvas.create(canvas);
const numbers = await App.start('wasm/front.wasm', {env: {NK_DRAWS: 'sky word screens'}});
const cells = await App.start('wasm/front.wasm', {env: {NK_DRAWS: 'word screens'}});
layers.resize(columns * unit, rows * unit * 2);
const text = new CellLayer(layers, {solid: false});
text.setCell(unit);
// Two seconds in, before any text but the top line has come, the program's clock jumps on: only the sky depends on it.
for (const seconds of [0.1, 1.1, 2.1]) {
    numbers.change(seconds * 1e6, columns, rows);
    for (const part of [PART.SKY, PART.STARS, PART.HAZE]) { const n = numbers.part(part); if (n) layers.take(part, n); }
    layers.draw({x: 0, y: 0, unit, pixel: 1, text, screens: [], frame: {}});
    const gl = layers.gl, data = new Uint8Array(canvas.width * canvas.height * 4);
    gl.readPixels(0, 0, canvas.width, canvas.height, gl.RGBA, gl.UNSIGNED_BYTE, data);
    const frame = cells.frame(seconds * 1e6, columns, rows);
    const at = (px, py, c) => data[((canvas.height - 1 - py) * canvas.width + px) * 4 + c];
    const middle = (x, y, c, half) => {
        const v = [];
        for (let py = half * unit; py < (half + 1) * unit; py += 2) for (let px = 0; px < unit; px += 2) v.push(at(x * unit + px, y * unit * 2 + py, c));
        return v.sort((a, b) => a - b)[v.length >> 1];
    };
    const off = [], stars = {all: 0, cells: 0, found: 0, elsewhere: 0, faint: 0, points: 0, pointsFound: 0};
    // How much brighter than the haze of a cell the page is at its brightest, in and next to the cell at x, y.
    const peak = (x, y, rgb) => {
        let most = 0;
        for (let py = -unit; py < unit * 3; py++) for (let px = -unit; px < unit * 2; px++)
            for (let c = 0; c < 3; c++) most = Math.max(most, at(x * unit + px, y * unit * 2 + py, c) - rgb[c]);
        return most;
    };
    for (let y = 4; y < rows - 8; y++) for (let x = 1; x < columns - 1; x++) {
        const k = (y * columns + x) * 4, paper = frame.cells[k + 2], scalar = frame.cells[k + 3] & 1 ? frame.cells[k] : 32;
        // The cells have the haze in halves, ink over paper. Any other glyph is a star or its streak.
        const glyph = scalar !== 32 && scalar !== 0x2580, rgb = [paper >> 16, paper >> 8 & 255, paper & 255];
        if (!glyph) for (const [half, v] of [scalar === 32 ? paper : frame.cells[k + 1], paper].entries())
            off.push(Math.max(...[v >> 16 & 255, v >> 8 & 255, v & 255].map((want, c) => Math.abs(want - middle(x, y, c, half)))));
        if (!glyph) continue;
        // A star one sees stands out of its own cell. The page is to have one there, and not merely anywhere: the same
        // place seen from the other end of the row is what chance gives.
        const ink = frame.cells[k + 1], light = Math.max((ink >> 16 & 255) - rgb[0], (ink >> 8 & 255) - rgb[1], (ink & 255) - rgb[2]);
        stars.all++;
        if (light < SEEN) { if (peak(x, y, rgb) > SEEN / 4) stars.faint++; continue; }
        stars.cells++;
        const here = peak(x, y, rgb) > SEEN / 2, point = scalar < 0x2800 || scalar > 0x28ff;
        if (here) stars.found++;
        if (point) { stars.points++; if (here) stars.pointsFound++; }
        const other = columns - 1 - x, far = [0, 1, 2].map(c => middle(other, y, c, 1));
        if (peak(other, y, far) > SEEN / 2) stars.elsewhere++;
    }
    off.sort((a, b) => a - b);
    report.push({seconds, haze: {cells: off.length, middle: off[off.length >> 1], most: off[Math.floor(off.length * 0.99)]}, stars,
                 colours: new Set(frame.cells.filter((v, i) => i % 4 === 2)).size});
}
window.__report = JSON.stringify(report);
document.body.dataset.ready = '1';
</script>`;

const types = {'.mjs': 'text/javascript', '.wasm': 'application/wasm'};
const server = createServer((request, response) => {
    const path = new URL(request.url, 'http://local').pathname;
    if (path === '/') { response.writeHead(200, {'content-type': 'text/html'}); response.end(PAGE); return; }
    try {
        const data = readFileSync(join(dist, normalize(path).replace(/^(\.\.[\/\\])+/, '')));
        response.writeHead(200, {'content-type': types[extname(path)] ?? 'application/octet-stream'});
        response.end(data);
    } catch { response.writeHead(404); response.end(); }
});
await new Promise(done => server.listen(0, '127.0.0.1', done));
let failed = false;
const browser = await launch({width: 1400, height: 1000, scale: 1});
try {
    const page = await browser.page('about:blank', {width: 1400, height: 1000});
    try { await page.goto(`http://127.0.0.1:${server.address().port}/`); } catch (error) { console.log(page.logs.join('\n')); throw error; }
    for (const {seconds, haze, stars, colours} of JSON.parse(await page.evaluate('window.__report'))) {
        const bad = haze.most > tolerance || stars.found < stars.elsewhere * 2 || stars.cells < 20 || colours < 10;
        failed ||= bad;
        console.log(`${bad ? 'FAIL' : 'ok  '} ${seconds} s: the haze differs by ${haze.middle}, and by ${haze.most} at the 99th of 100 (${haze.cells} halves of ${colours} colours); ` +
                    `of ${stars.cells} cells with a star or a streak one sees, the page has one there for ${stars.found}, and ${stars.elsewhere} at the other end of the row; ` +
                    `of ${stars.points} stars that have a glyph of their own it has ${stars.pointsFound}; of the ${stars.all - stars.cells} faint cells ${stars.faint}`);
    }
    if (pictures) {
        mkdirSync(pictures, {recursive: true});
        const {data} = await page.call('Page.captureScreenshot', {format: 'png'});
        writeFileSync(join(pictures, 'sky.png'), Buffer.from(data, 'base64'));
    }
} finally { await browser.close(); server.close(); }
process.exit(failed ? 1 : 0);
