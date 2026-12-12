// The web Studio's files, in headless Chrome against the built site.
//   node site/test/studio-files.mjs DIST_DIR [OUT_DIR]
// It serves DIST_DIR itself on a free local port, with /mirror/ standing in
// for GitHub's raw file host, so no check reaches the network.
//
// export: Ctrl+E writes the scene document and a program in each of C, Rust,
// Go, Python and TypeScript; each file arrives in the page's tray.
import {mkdirSync, readFileSync, statSync} from 'node:fs';
import {createServer} from 'node:http';
import {extname, join, normalize} from 'node:path';
import {launch, patience} from '../../tools/gallery/chrome.mjs';

const dist = process.argv[2] ?? 'dist-site';
const out = process.argv[3] ?? 'studio-files';

// A TheDraw font made here: a colour font drawing A and B (tests/consumer/tdf.c's format).
function tdfFont(name) {
    const glyphs = [['A', [2, 2, 0xDB, 0x1E, 0xDF, 0x1E, 13, 0xDB, 0x1B, 0xDB, 0x1B, 0]], ['B', [2, 2, 0xDB, 0x1C, 0xDC, 0x1C, 13, 0xDB, 0x1D, 0xDF, 0x1D, 0]]];
    const offsets = new Array(94).fill(0xFFFF), block = [];
    for (const [ch, stream] of glyphs) { offsets[ch.charCodeAt(0) - 33] = block.length; block.push(...stream); }
    const head = [0x55, 0xAA, 0x00, 0xFF, name.length, ...[...name.padEnd(12, '\0')].map(c => c.charCodeAt(0)), 0, 0, 0, 0, 2, 1, block.length & 255, block.length >> 8];
    return Uint8Array.from([0x13, ...[...'TheDraw FONTS file'].map(c => c.charCodeAt(0)), 0x1A, ...head,
        ...offsets.flatMap(o => [o & 255, o >> 8]), ...block]);
}
const mirrored = {'/mirror/fonts/fraktur.tdf': tdfFont('Fraktur')};
const requests = [];
const types = {'.html': 'text/html', '.js': 'text/javascript', '.mjs': 'text/javascript', '.css': 'text/css', '.wasm': 'application/wasm',
               '.json': 'application/json', '.png': 'image/png', '.svg': 'image/svg+xml', '.woff2': 'font/woff2'};
const server = createServer((request, response) => {
    const path = decodeURIComponent(new URL(request.url, 'http://local').pathname);
    requests.push(path);
    if (mirrored[path]) { response.writeHead(200, {'content-type': 'application/octet-stream'}); response.end(mirrored[path]); return; }
    if (path.startsWith('/mirror/')) { response.writeHead(404); response.end(); return; }
    let file = join(dist, normalize(path).replace(/^(\.\.[\/\\])+/, ''));
    try { if (statSync(file).isDirectory()) file = join(file, 'index.html'); response.writeHead(200, {'content-type': types[extname(file)] ?? 'application/octet-stream'}); response.end(readFileSync(file)); }
    catch { response.writeHead(404); response.end(); }
});
await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
const base = `http://127.0.0.1:${server.address().port}/`;
mkdirSync(out, {recursive: true});
// The pauses are for a free machine; on an overcommitted one the page needs that much longer (see patience()).
const wait = ms => new Promise(r => setTimeout(r, ms * patience()));
const failures = [];
const expect = (condition, message) => { if (!condition) failures.push(message); };

// Keep the frames the page draws, to read the Studio's text, and every line its bottom row has shown. What the
// Studio says there about the last thing it did stays six seconds; a pause stretched for a loaded machine
// outlasts that, so a check of those words reads what the row has said and not only what it says now.
const watch = `(() => { const app = document.querySelector('.stage').stage.app;
    if (!app.kept) { const frame = app.frame.bind(app); app.said = [];
        app.frame = (...a) => { const f = app.kept = frame(...a);
            if (f) { let line = ''; const y = f.rows - 1;
                for (let x = 0; x < f.columns; x++) { const c = f.cells[(y * f.columns + x) * 4]; line += c >= 32 ? String.fromCodePoint(c) : ' '; }
                line = line.trimEnd();
                if (line && app.said[app.said.length - 1] !== line) app.said.push(line); }
            return f; }; }
    return true; })()`;
const said = `(document.querySelector('.stage').stage.app.said ?? []).join('\\n')`;
// Whether the Studio shows these words, or has said them on its bottom row since the page opened.
const told = async (page, pattern, shown) => pattern.test(shown) || pattern.test(await page.evaluate(said));

const browser = await launch({width: 1500, height: 900, scale: 1});

async function studio(query = '') {
    const page = await browser.page('about:blank', {width: 1500, height: 900});
    await page.call('Page.navigate', {url: base + 'studio/' + query});
    await page.waitFor(`document.querySelector('.stage')?.dataset.state === 'running'`, 30000);
    // From its first frames: a reloaded page says what it opened before the pauses below are over.
    await page.evaluate(watch);
    await wait(1500);
    // Focus the stage.
    await page.mouse('mousePressed', 700, 450);
    await page.mouse('mouseReleased', 700, 450);
    await wait(300);
    return page;
}

async function control(page, letter) {
    const code = letter.toUpperCase().charCodeAt(0);
    await page.key('keyDown', {key: letter, code: `Key${letter.toUpperCase()}`, modifiers: 2, windowsVirtualKeyCode: code});
    await page.key('keyUp', {key: letter, code: `Key${letter.toUpperCase()}`, modifiers: 2, windowsVirtualKeyCode: code});
}

const pageErrors = page => page.logs.filter(l => /^(exception|error)/.test(l) || / 404 /.test(l));

{
    const page = await studio();
    await control(page, 'e');
    await wait(1500);
    const names = await page.evaluate(`JSON.stringify([...document.querySelectorAll('#tray a')].map(a => a.textContent))`);
    const files = JSON.parse(names ?? '[]');
    for (const want of ['c/main.c', 'rust/src/main.rs', 'rust/Cargo.toml', 'go/main.go', 'go/go.mod', 'python/main.py',
                        'python/nocturne_app.py', 'typescript/main.ts', 'typescript/package.json', 'README.md', 'scene.json',
                        // Each program as one file with its runtime, to pass on and import again.
                        'single/untitled.c', 'single/untitled.rs', 'single/untitled.go', 'single/untitled.py', 'single/untitled.ts'])
        expect(files.some(f => f.endsWith(want)), `export: no ${want} in the tray (${files.length} files)`);
    await page.screenshot(join(out, 'export.png'));
    expect(!pageErrors(page).length, `export: page errors ${pageErrors(page).join(' | ')}`);
    console.log(`export: ${files.length} files in the tray`);
    await page.close();
}

// models: a Wavefront OBJ file dropped on the stage, or chosen with the
// picker, becomes a Model; the screen is kept in the page's storage and the
// page opens on it again after a reload; a bad file is refused with its line;
// the page connects nowhere (its Content-Security-Policy is unchanged).
const cube = ['# a cube', 'mtllib cube.mtl', 'o Cube',
    ...[[-1, -1, -1], [-1, -1, 1], [-1, 1, -1], [-1, 1, 1], [1, -1, -1], [1, -1, 1], [1, 1, -1], [1, 1, 1]]
        .map(([x, y, z]) => `v ${x} ${y} ${z} ${(x + 1) / 2} ${(y + 1) / 2} ${(z + 1) / 2}`),
    'vt 0 0', 'vn 0 0 1', 'f -8/1/1 -7/1/1 -5/1/1 -6/1/1', 'f -4 -2 -1 -3', 'f -8 -4 -3 -7', 'f -6 -5 -1 -2', 'f -8 -6 -2 -4', 'f -7 -3 -1 -5',
].join('\r\n') + '\r\n';
const broken = 'v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\nf 1 2 9\n';

const screenText = `(() => { const f = document.querySelector('.stage').stage.app.kept; if (!f) return '';
    const rows = []; for (let y = 0; y < f.rows; y++) { let line = '';
        for (let x = 0; x < f.columns; x++) { const c = f.cells[(y * f.columns + x) * 4]; line += c >= 32 ? String.fromCodePoint(c) : ' '; }
        rows.push(line); } return rows.join('\\n'); })()`;
const drop = (name, text) => `(() => { const dt = new DataTransfer(); dt.items.add(new File([${JSON.stringify(text)}], ${JSON.stringify(name)}));
    document.querySelector('.stage').dispatchEvent(new DragEvent('drop', {dataTransfer: dt, bubbles: true, cancelable: true})); return true; })()`;
const pick = (name, text) => `(() => { const dt = new DataTransfer(); dt.items.add(new File([${JSON.stringify(text)}], ${JSON.stringify(name)}));
    const input = document.getElementById('model-file'); input.files = dt.files; input.dispatchEvent(new Event('change')); return true; })()`;

{
    const page = await studio();
    await page.evaluate(`(async () => { localStorage.clear(); const r = indexedDB.deleteDatabase('nocturne-files'); return true; })()`);
    await page.close();
}
{
    const page = await studio();
    await page.evaluate(watch);
    const csp = await page.evaluate(`document.querySelector('meta[http-equiv="Content-Security-Policy"]').content`);
    expect(/connect-src 'self'/.test(csp ?? ''), `models: the page's policy is ${csp}`);
    await wait(500);
    const before = await page.evaluate(screenText);
    // A bad file first: refused with its line, and nothing is placed for it.
    await page.evaluate(pick('broken.obj', broken));
    await wait(1500);
    let shown = await page.evaluate(screenText);
    expect(await told(page, /broken\.obj: OBJ line 5: a face names a vertex/, shown), 'models: the broken file was not refused with its line');
    expect(!/modelview1/.test(shown), 'models: a Model was left for the refused file');
    await page.screenshot(join(out, 'model-refused.png'));
    await page.evaluate(drop('cube.obj', cube));
    await wait(2500);
    shown = await page.evaluate(screenText);
    expect(await told(page, /cube\.obj: 8 vertices, 6 faces/, shown), 'models: the dropped cube was not read');
    expect(/modelview1/.test(shown), 'models: no Model on the screen after the drop');
    expect(shown !== before, 'models: the stage did not change');
    await page.screenshot(join(out, 'model-dropped.png'));
    const last = await page.evaluate(`localStorage.getItem('nocturne-studio-last-model')`);
    expect(last === '/models/cube.obj', `models: the file was not remembered (${last})`);
    const kept = await page.evaluate(`new Promise(resolve => { const r = indexedDB.open('nocturne-files', 1);
        r.onsuccess = () => { const g = r.result.transaction('files').objectStore('files').get('/models/cube.obj');
            g.onsuccess = () => resolve(g.result ? g.result.length : 0); g.onerror = () => resolve(-1); }; r.onerror = () => resolve(-2); })`);
    expect(kept === cube.length, `models: the page's storage holds ${kept} bytes of cube.obj, not ${cube.length}`);
    // Saved, the screen goes to the library in IndexedDB with its model, too large for localStorage or not.
    await control(page, 's');
    await wait(800);
    await page.key('keyDown', {key: 'Escape', code: 'Escape', windowsVirtualKeyCode: 27});
    await page.key('keyUp', {key: 'Escape', code: 'Escape', windowsVirtualKeyCode: 27});
    await wait(800);
    const saved = await page.evaluate(`new Promise(resolve => { const r = indexedDB.open('nocturne-files', 1);
        r.onsuccess = () => { const g = r.result.transaction('files').objectStore('files').get('/library/untitled.nocturne.json');
            g.onsuccess = () => resolve(g.result ? new TextDecoder().decode(g.result).includes('objBase64') : false); }; })`);
    expect(saved === true, 'models: the saved screen is not in the library with its model');
    const requests = page.logs.filter(l => l.startsWith('request:') && !l.includes('127.0.0.1'));
    expect(!requests.length, `models: requests left the page: ${requests.join(' | ')}`);
    expect(!pageErrors(page).length, `models: page errors ${pageErrors(page).join(' | ')}`);
    await page.close();
}
{
    // A reload opens the screen again, model and all.
    const page = await studio();
    await page.evaluate(watch);
    await wait(1500);
    const shown = await page.evaluate(screenText);
    expect(/modelview1/.test(shown) && await told(page, /cube\.obj: 8 vertices/, shown), 'models: after a reload the model is not shown again');
    await page.screenshot(join(out, 'model-reloaded.png'));
    expect(!pageErrors(page).length, `reload: page errors ${pageErrors(page).join(' | ')}`);
    console.log('models: dropped, picked, refused and reopened');
    await page.close();
}

// programs: a program in C, Rust, Go, Python or TypeScript dropped on the
// stage, or chosen with the same picker, opens as a project, read without
// running it; a refused one says why and leaves the screen as it was; the
// page connects nowhere for it and its policy is the one it had.
{
    const fixture = name => readFileSync(new URL(`../../tests/fixtures/import/${name}`, import.meta.url), 'utf8');
    const page = await studio();
    await page.evaluate(watch);
    const csp = await page.evaluate(`document.querySelector('meta[http-equiv="Content-Security-Policy"]').content`);
    const connect = /connect-src ([^;]*)/.exec(csp ?? '')?.[1];
    expect(connect === "'self' https://raw.githubusercontent.com", `programs: connect-src is ${connect}`);
    const accept = await page.evaluate(`document.getElementById('model-file').accept`);
    expect(accept === '.obj,.c,.h,.rs,.go,.py,.ts,.mts,.tsx', `programs: the picker takes ${accept}`);
    await page.evaluate(drop('hello.py', fixture('hello.py')));
    await wait(2500);
    let shown = await page.evaluate(screenText);
    expect(await told(page, /hello\.py \(Python\): 7 scene commands read; 1 piece\./, shown), 'programs: the dropped program was not read');
    expect(/tide · 12 m/.test(shown) && /Harbour/.test(shown), 'programs: the dropped program is not on the stage');
    await page.screenshot(join(out, 'program-dropped.png'));
    await page.evaluate(pick('bad.rs', 'fn main() {}\nconst S: &str = r#"{"op":"label","id":"a",}"#;\n'));
    await wait(1500);
    shown = await page.evaluate(screenText);
    expect(await told(page, /bad\.rs: line 2: a scene command that is not valid JSON/, shown), 'programs: the bad program was not refused with its line');
    expect(/Harbour/.test(shown), 'programs: a refused program changed the open screen');
    await page.screenshot(join(out, 'program-refused.png'));
    await page.evaluate(pick('hello.go', fixture('hello.go')));
    await wait(2500);
    shown = await page.evaluate(screenText);
    expect(await told(page, /hello\.go \(Go\): 5 scene commands read; 1 piece\./, shown), 'programs: the picked program was not read');
    // The import sheet lists what it read, by line.
    await page.key('keyDown', {key: 'i', code: 'KeyI', windowsVirtualKeyCode: 73, text: 'i'});
    await page.key('keyUp', {key: 'i', code: 'KeyI', windowsVirtualKeyCode: 73});
    await wait(800);
    shown = await page.evaluate(screenText);
    expect(/W H A T   I T   R E A D/.test(shown) && /line 24: the text of label `level` is computed/.test(shown), 'programs: the import sheet does not list what it read');
    await page.screenshot(join(out, 'program-sheet.png'));
    const outside = page.logs.filter(l => l.startsWith('request:') && !l.includes('127.0.0.1'));
    expect(!outside.length, `programs: requests left the page: ${outside.join(' | ')}`);
    expect(!pageErrors(page).length, `programs: page errors ${pageErrors(page).join(' | ')}`);
    console.log('programs: dropped, picked, refused, and listed in the import sheet');
    await page.close();
}

// fonts: a font of the tdfiglet collection by path, fetched by the page from
// its stand-in for GitHub (?tdfiglet=/mirror/), handed to the Studio and kept;
// one the collection does not have is refused; the policy names one host.
{
    const page = await studio('?tdfiglet=/mirror/');
    await page.evaluate(watch);
    const csp = await page.evaluate(`document.querySelector('meta[http-equiv="Content-Security-Policy"]').content`);
    const connect = /connect-src ([^;]*)/.exec(csp ?? '')?.[1];
    expect(connect === "'self' https://raw.githubusercontent.com", `fonts: connect-src is ${connect}`);
    await page.evaluate(`document.querySelector('.stage').stage.app.text('fonts/fraktur.tdf', true), true`);
    await wait(2000);
    let shown = await page.evaluate(screenText);
    expect(await told(page, /fonts\/fraktur\.tdf read into tdffont1, from the tdfiglet collection/, shown), 'fonts: the fetched font was not read');
    expect(requests.includes('/mirror/fonts/fraktur.tdf'), 'fonts: the page did not fetch from its stand-in');
    const kept = await page.evaluate(`new Promise(resolve => { const r = indexedDB.open('nocturne-files', 1);
        r.onsuccess = () => { const g = r.result.transaction('files').objectStore('files').get('/tdfiglet/fonts/fraktur.tdf');
            g.onsuccess = () => resolve(g.result ? g.result.length : 0); }; })`);
    expect(kept === mirrored['/mirror/fonts/fraktur.tdf'].length, `fonts: the page's storage holds ${kept} bytes of the font`);
    await page.screenshot(join(out, 'font-fetched.png'));
    await page.evaluate(`document.querySelector('.stage').stage.app.key(0x110000, 0, ''), true`);
    await page.evaluate(`document.querySelector('.stage').stage.app.text('fonts/no-such-font.tdf', true), true`);
    await wait(1500);
    shown = await page.evaluate(screenText);
    expect(await told(page, /Could not fetch fonts\/no-such-font\.tdf from GitHub/, shown), 'fonts: a missing font was not refused');
    const outside = page.logs.filter(l => l.startsWith('request:') && !l.includes('127.0.0.1'));
    expect(!outside.length, `fonts: requests left the page: ${outside.join(' | ')}`);
    expect(!pageErrors(page).length, `fonts: page errors ${pageErrors(page).join(' | ')}`);
    console.log('fonts: fetched from the stand-in, kept, a missing one refused');
    await page.close();
}

await browser.close();
server.close();
if (failures.length) {
    console.log(failures.join('\n'));
    process.exitCode = 1;
} else console.log('studio files: ok');
