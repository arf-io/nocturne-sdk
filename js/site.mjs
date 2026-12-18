// What the pages do: start the Nocturne applications on their stages,
// switch code tabs, and hand a full-window application its files.
import {App, Stage, Files, keptDirectories} from './host.mjs?v=4b8704cdcb09';
import {Front} from './front.mjs?v=64afc951217f';
import {Console} from './console.mjs?v=dbdd9aa0feff';
import {tray} from './downloads.mjs?v=da0d529235c0';

// Before any stage starts, so that what starting says is heard too. The
// Gallery's Logbook reads it; nothing of it is stored or sent.
const heard = new Console().listen(window);

const here = new URL('.', import.meta.url);          // .../js/
const root = new URL('..', here);                    // the site's root
const VERSIONS = {"front":"551c18ebf318","gallery":"5354b8a67424","studio":"b294ad676347","play":"f6ab15b3b7f3"};                     // filled by the build: a hash of each program's content
const wasm = name => new URL(`wasm/${name}.wasm${VERSIONS[name] ? `?v=${VERSIONS[name]}` : ''}`, root).href;

const number = (el, name, fallback) => (el.dataset[name] === undefined ? fallback : Number(el.dataset[name]));

// A stage element:
//   <div class="stage" data-app="gallery" data-args='["--exhibit","orrery"]'
//        data-keys="focus|page|none" data-wheel="focus|always|never" data-tab
//        data-cell="9" data-columns="170" data-rows="50" data-min-columns="132"
//        data-demo="studio"><canvas></canvas><p class="poster">…</p></div>
// It starts when it nears the viewport and runs while it is on screen.
// A stage that only demonstrates (the Studio on the front page) takes no keys
// and no wheel, and the page lays a link over it that opens the application
// in the whole window, so no click reaches the application either.
async function start(el) {
    if (el.dataset.state) return;
    el.dataset.state = 'starting';
    const canvas = el.querySelector('canvas');
    const poster = el.querySelector('.poster');
    try {
        let args = el.dataset.args ? JSON.parse(el.dataset.args) : [];
        if (el.dataset.hashExhibit !== undefined && location.hash.length > 1)
            args = [...args, '--exhibit', decodeURIComponent(location.hash.slice(1)).replace(/[^a-z0-9_]/g, ''), '--inside'];
        // Another site opens beside this one, so nothing in the application is lost.
        const open = href => {
            const url = new URL(href, root);
            if (url.origin !== location.origin) window.open(url.href, '_blank', 'noopener');
            else window.location.href = url.href;
        };
        if (el.dataset.app === 'front') {
            el.stage = await Front.start(el, {front: wasm('front'), play: wasm('play')}, {open, log: (fd, line) => console.debug(`[front] ${line}`)});
            el.dataset.state = 'running';
            return;
        }
        const files = new Files();
        // The Studio's library lives in this browser, and so do the models dropped on its page.
        // The Gallery's journal (Starwrite) is kept here too: nothing a person writes leaves the browser.
        const kept = keptDirectories(el.dataset.app, el.dataset);
        if (kept.length) await files.persist(...kept);
        heard.attach(files);
        let fonts = null;
        const app = await App.start(wasm(el.dataset.app), {
            args, files,
            log: (fd, line) => {
                if (fonts && line.startsWith('nocturne:fetch-tdf ')) fonts(line.slice(19).trim());
                else console.debug(`[${el.dataset.app}] ${line}`);
            },
            open,
        });
        const stage = new Stage(canvas, app, {
            cell: number(el, 'cell', 9),
            columns: number(el, 'columns', 0), rows: number(el, 'rows', 0),
            minColumns: number(el, 'minColumns', 40), minRows: number(el, 'minRows', 12),
            keys: el.dataset.keys ?? 'focus', wheel: el.dataset.wheel ?? 'focus', tab: el.dataset.tab !== undefined,
            onquit: el.dataset.quit ? () => { window.location.href = new URL(el.dataset.quit, root).href; } : null,
        });
        el.stage = stage;
        if (el.dataset.app === 'studio') fonts = tdfiglet(app, files);
        el.dataset.state = 'running';
        if (el.dataset.tray) tray(document.getElementById(el.dataset.tray), files, {back: () => canvas.focus({preventScroll: true})});
        if (el.dataset.models) models(el, app, files, document.getElementById(el.dataset.models));
        if (el.dataset.demo) demo(stage, el);
    } catch (error) {
        console.error(error);
        el.dataset.state = 'failed';
        if (poster) poster.textContent = `This stage could not start: ${error.message}`;
    }
}

function stages() {
    const observer = new IntersectionObserver(entries => {
        for (const entry of entries)
            if (entry.isIntersecting) { observer.unobserve(entry.target); start(entry.target); }
    }, {rootMargin: '400px'});
    for (const el of document.querySelectorAll('.stage[data-app]')) {
        if (el.dataset.columns && el.dataset.rows) el.style.aspectRatio = `${el.dataset.columns} / ${el.dataset.rows * 2}`;
        observer.observe(el);
    }
}

// TheDraw fonts of the tdfiglet collection, by their path in its repository:
// the Studio asks on its output ("nocturne:fetch-tdf fonts/NAME.tdf"), the
// page fetches the file from GitHub's raw file host (the only address the
// page's Content-Security-Policy lets it reach besides itself), writes it to
// /tdfiglet/PATH, keeps it in this browser and pastes that path back, which
// loads it. A failed fetch pastes the path anyway and the Studio says why.
// ?tdfiglet=/PATH/ reads them from this site instead (a test's mirror).
const TDFIGLET = 'https://raw.githubusercontent.com/arf-io/tdfiglet/master/';

function tdfiglet(app, files) {
    const asked = new URLSearchParams(location.search).get('tdfiglet');
    const base = asked && asked.startsWith('/') && !asked.startsWith('//') ? asked : TDFIGLET;
    return async path => {
        if (!/^(fonts|unused-fonts)\/[A-Za-z0-9][A-Za-z0-9._!#-]{0,79}\.tdf$/.test(path) || path.includes('..')) return;
        const at = `/tdfiglet/${path}`;
        try {
            const response = await fetch(base + path.replaceAll('#', '%23'), {credentials: 'omit'});
            const data = response.ok ? new Uint8Array(await response.arrayBuffer()) : null;
            if (data && data.length <= 6 << 20) {
                files.dirs.add(at.slice(0, at.lastIndexOf('/')));
                files.set(at, data);
                files.keep?.(at, data);
            } else console.warn(`tdfiglet: ${path}: ${response.status}`);
        } catch (error) { console.warn(`tdfiglet: ${path}: ${error.message}`); }
        app.text(at, true);
    };
}

// Resolves when the stage has drawn this many more frames.
export function drawn(stage, frames) {
    return new Promise(resolve => {
        const before = stage.options.onframe;
        stage.options.onframe = frame => {
            before?.(frame);
            if (--frames > 0) return;
            stage.options.onframe = before;
            resolve();
        };
    });
}

// Files of one's own: a file picked, or dropped on the stage, is written into
// the application's files and its path pasted into the Studio, as a terminal
// pastes the path of a file dragged onto it. A Wavefront OBJ file goes under
// /models and the Studio reads it into a Model; it is kept in this browser
// (IndexedDB), and after a reload the page hands the last one to the Studio
// again; a screen saved to the library carries its model with it. A program
// in C, Rust, Go, Python or TypeScript, or a design (.json), goes under
// /imports and the Studio opens it as a project, reading it without running
// it. Any other file goes under /files: the row of the desk that asks for one
// takes it, or the Studio says that nothing does. Nothing leaves the browser.
const LAST = 'nocturne-studio-last-model';
const PROGRAM = /\.(c|h|rs|go|py|ts|mts|tsx|json)$/i;
// The Studio says how large a file may be; more than this is not read for it to say so.
const MOST = 64 * 1024 * 1024;

function models(el, app, files, input) {
    const take = async file => {
        if (!file) return;
        const model = /\.obj$/i.test(file.name), folder = model ? '/models' : PROGRAM.test(file.name) ? '/imports' : '/files';
        const name = file.name.replace(/[^A-Za-z0-9._-]+/g, '-').slice(-80);
        const path = `${folder}/${name}`;
        const data = new Uint8Array(await file.slice(0, MOST).arrayBuffer());
        files.dirs.add(folder);
        files.set(path, data);
        if (model) {
            files.keep?.(path, data);
            try { localStorage.setItem(LAST, path); } catch { /* it is still read now */ }
        }
        app.text(path, true);
        el.querySelector('canvas')?.focus();
    };
    let last = null;
    try { last = localStorage.getItem(LAST); } catch { /* no storage: nothing to show again */ }
    // Once the Studio has drawn itself: a path it is given before that goes nowhere, and on a busy machine the first
    // frames come later than any fixed pause.
    if (last && files.get(last)) drawn(el.stage, 3).then(() => app.text(last, true));
    el.addEventListener('dragover', event => {
        if ([...(event.dataTransfer?.types ?? [])].includes('Files')) event.preventDefault();
    });
    el.addEventListener('drop', event => {
        if (!event.dataTransfer?.files?.length) return;
        event.preventDefault();
        take(event.dataTransfer.files[0]);
    });
    input?.addEventListener('change', () => { take(input.files?.[0]); input.value = ''; });
}

// A demonstration: input sent to an application as a visitor would send
// it, until the visitor touches the stage. Steps:
//   ['wait', ms] ['click', x, y] ['drag', x0, y0, x1, y1, ms] ['key', name, mods] ['text', string] ['made']
// 'made' is where the screen is finished and only playing it is left. For a visitor who has asked for reduced motion
// the steps up to there are taken at once, out of sight, and the finished screen stands still.
const KEYS = {escape: 0x110000, enter: 0x110001, tab: 0x110002, backspace: 0x110003, home: 0x110006, end: 0x110007,
              up: 0x11000a, down: 0x11000b, left: 0x11000c, right: 0x11000d, space: 32};
const DEMOS = {
    // The Studio at 170 x 50: place a title and a progress bar from the
    // shelf (each lands at the centre), move the bar under the title, make
    // the timeline 4 s, key the bar's value at the start, move the playhead
    // to 3 s and type 96, play it, then show the code. The cells are those
    // of that layout (the shelf and the configurator share the bar on the
    // left: each placement goes to the shelf tab first);
    // apps/studio/test/demo.script runs the same steps, and NK_SCRIPT_TRACE=1
    // prints the cells its text-anchored steps land on.
    studio: [
        ['wait', 1400], ['key', 'space'], ['key', 'home'],
        ['click', 3, 4], ['wait', 300], ['click', 8, 9], ['wait', 400], ['click', 3, 4], ['wait', 300], ['click', 8, 35], ['wait', 400],
        ['drag', 113, 22, 113, 26, 500], ['wait', 900],
        ['click', 81, 43], ['wait', 100], ['click', 81, 43], ['text', '4'], ['key', 'enter'], ['wait', 600],
        ['click', 3, 24], ['wait', 600], ['key', 'k'], ['wait', 700],
        ['click', 143, 44], ['wait', 700],
        ['click', 3, 24], ['wait', 700], ['text', '96'], ['key', 'enter'], ['wait', 700],
        ['made'], ['key', 'home'], ['key', 'space'], ['wait', 7000],
        ['key', 'c'], ['wait', 5000], ['key', 'c'], ['wait', 1500],
    ],
};

async function demo(stage, el) {
    const steps = DEMOS[el.dataset.demo];
    if (!steps) return;
    const still = matchMedia('(prefers-reduced-motion: reduce)').matches;
    el.classList.toggle('preparing', still);
    try { await play(stage, el, steps, still); }
    finally { el.classList.remove('preparing'); }
}

async function play(stage, el, steps, still) {
    let taken = false;
    const take = () => { taken = true; el.classList.add('taken'); };
    for (const type of ['pointerdown', 'keydown']) el.addEventListener(type, take, {once: true, capture: true});
    const app = stage.app;
    // Shorter than this and two clicks on one field are taken for a double click.
    const wait = ms => new Promise(resolve => setTimeout(resolve, still ? Math.min(ms, 180) : ms));
    // Only while the stage is on screen: its clock stops when it is not.
    const shown = async () => { while (!stage.visible || document.hidden) await wait(300); };
    for (const [verb, ...a] of steps) {
        await shown();
        if (taken) return;
        if (verb === 'wait') await wait(a[0]);
        else if (verb === 'made') {
            el.dataset.made = 'true';
            if (still) return;
        } else if (verb === 'click') {
            app.pointer(0, a[0], a[1]); app.pointer(1, a[0], a[1], 1, 1);
            await wait(60);
            app.pointer(2, a[0], a[1], 1, 0);
        } else if (verb === 'drag') {
            const n = Math.max(2, Math.round(a[4] / 33));
            app.pointer(0, a[0], a[1]); app.pointer(1, a[0], a[1], 1, 1);
            for (let i = 1; i <= n && !taken; i++) {
                const t = i / n, e = t * t * (3 - 2 * t);
                app.pointer(0, Math.round(a[0] + (a[2] - a[0]) * e), Math.round(a[1] + (a[3] - a[1]) * e), 0, 1);
                await wait(33);
            }
            app.pointer(2, a[2], a[3], 1, 0);
        } else if (verb === 'key') {
            const code = KEYS[a[0]] ?? a[0].codePointAt(0);
            app.key(code, a[1] ?? 0, a[0].length === 1 ? a[0] : a[0] === 'space' ? ' ' : '');
            await wait(60);
        } else if (verb === 'text') {
            for (const ch of a[0]) { app.key(ch.codePointAt(0), 0, ch); await wait(120); }
        }
    }
}

function tabs() {
    for (const list of document.querySelectorAll('[role="tablist"]')) {
        const buttons = [...list.querySelectorAll('[role="tab"]')];
        const select = button => {
            for (const b of buttons) {
                const on = b === button;
                b.setAttribute('aria-selected', on);
                b.tabIndex = on ? 0 : -1;
                document.getElementById(b.getAttribute('aria-controls')).hidden = !on;
            }
        };
        list.addEventListener('click', e => { const b = e.target.closest('[role="tab"]'); if (b) select(b); });
        list.addEventListener('keydown', e => {
            const i = buttons.indexOf(document.activeElement);
            const next = e.key === 'ArrowRight' ? i + 1 : e.key === 'ArrowLeft' ? i - 1 : -1;
            if (i < 0 || next < 0 || next >= buttons.length) return;
            e.preventDefault();
            select(buttons[next]);
            buttons[next].focus();
        });
    }
}

stages();
tabs();
