// What the pages do: start the Nocturne applications on their stages,
// switch code tabs, and hand a full-window application its files.
import {App, Stage, Files} from './host.mjs?v=ff06a21af9e8';

const here = new URL('.', import.meta.url);          // .../js/
const root = new URL('..', here);                    // the site's root
const VERSIONS = {"front":"57ad331919ce","gallery":"eff1dcfccfc2","studio":"112a67f2417d","play":"39ef9beddf2b"};                     // filled by the build: a hash of each program's content
const wasm = name => new URL(`wasm/${name}.wasm${VERSIONS[name] ? `?v=${VERSIONS[name]}` : ''}`, root).href;

const number = (el, name, fallback) => (el.dataset[name] === undefined ? fallback : Number(el.dataset[name]));

// A stage element:
//   <div class="stage" data-app="gallery" data-args='["--exhibit","orrery"]'
//        data-keys="focus|page|none" data-wheel="focus|always|never" data-tab
//        data-cell="9" data-columns="170" data-rows="50" data-min-columns="132"
//        data-demo="studio"><canvas></canvas><p class="poster">…</p></div>
// It starts when it nears the viewport and runs while it is on screen.
async function start(el) {
    if (el.dataset.state) return;
    el.dataset.state = 'starting';
    const canvas = el.querySelector('canvas');
    const poster = el.querySelector('.poster');
    try {
        let args = el.dataset.args ? JSON.parse(el.dataset.args) : [];
        if (el.dataset.hashExhibit !== undefined && location.hash.length > 1)
            args = [...args, '--exhibit', decodeURIComponent(location.hash.slice(1)).replace(/[^a-z0-9_]/g, ''), '--inside'];
        const files = new Files();
        // The Studio's library lives in this browser.
        if (el.dataset.app === 'studio') files.persist('/library');
        const app = await App.start(wasm(el.dataset.app), {
            args, files,
            log: (fd, line) => console.debug(`[${el.dataset.app}] ${line}`),
            // Another site opens beside this one, so nothing in the application is lost.
            open: href => {
                const url = new URL(href, root);
                if (url.origin !== location.origin) window.open(url.href, '_blank', 'noopener');
                else window.location.href = url.href;
            },
        });
        const stage = new Stage(canvas, app, {
            cell: number(el, 'cell', 9),
            columns: number(el, 'columns', 0), rows: number(el, 'rows', 0),
            minColumns: number(el, 'minColumns', 40), minRows: number(el, 'minRows', 12),
            keys: el.dataset.keys ?? 'focus', wheel: el.dataset.wheel ?? 'focus', tab: el.dataset.tab !== undefined,
            onquit: el.dataset.quit ? () => { window.location.href = new URL(el.dataset.quit, root).href; } : null,
        });
        el.stage = stage;
        el.dataset.state = 'running';
        if (el.dataset.tray) tray(document.getElementById(el.dataset.tray), files);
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

// Files an application writes (a saved project, an exported program)
// become downloads.
function tray(el, files) {
    const links = new Map();
    files.onwrite = (path, data) => {
        const name = path.replace(/^\/+/, '');
        let a = links.get(path);
        if (!a) {
            a = document.createElement('a');
            links.set(path, a);
            el.append(a);
        } else URL.revokeObjectURL(a.href);
        a.href = URL.createObjectURL(new Blob([data], {type: 'application/octet-stream'}));
        a.download = name.replaceAll('/', '-');
        a.textContent = name;
    };
}

// A demonstration: input sent to an application as a visitor would send
// it, until the visitor touches the stage. Steps:
//   ['wait', ms] ['click', x, y] ['drag', x0, y0, x1, y1, ms] ['key', name, mods] ['text', string] ['loop']
const KEYS = {escape: 0x110000, enter: 0x110001, tab: 0x110002, backspace: 0x110003, home: 0x110006, end: 0x110007,
              up: 0x11000a, down: 0x11000b, left: 0x11000c, right: 0x11000d, space: 32};
const DEMOS = {
    // The Studio at 170 x 50: place a title and a progress bar from the
    // shelf (each lands at the centre), move the bar under the title, make
    // the timeline 4 s, key the bar's value at the start, move the playhead
    // to 3 s and type 96, play it, then show the code. The cells are those
    // of that layout (the shelf and the configurator share the bar on the
    // left: the second placement goes back to the shelf tab first);
    // apps/studio/test/demo.script runs the same steps, and NK_SCRIPT_TRACE=1
    // prints the cells its text-anchored steps land on.
    studio: [
        ['wait', 1400], ['key', 'space'], ['key', 'home'],
        ['click', 8, 9], ['wait', 400], ['click', 3, 4], ['wait', 300], ['click', 8, 35], ['wait', 400],
        ['drag', 113, 22, 113, 26, 500], ['wait', 900],
        ['click', 81, 43], ['wait', 100], ['click', 81, 43], ['text', '4'], ['key', 'enter'], ['wait', 600],
        ['click', 3, 20], ['wait', 600], ['key', 'k'], ['wait', 700],
        ['click', 143, 44], ['wait', 700],
        ['click', 3, 20], ['wait', 700], ['text', '96'], ['key', 'enter'], ['wait', 700],
        ['key', 'home'], ['key', 'space'], ['wait', 7000],
        ['key', 'c'], ['wait', 5000], ['key', 'c'], ['wait', 1500],
    ],
};

async function demo(stage, el) {
    const steps = DEMOS[el.dataset.demo];
    if (!steps || matchMedia('(prefers-reduced-motion: reduce)').matches) return;
    let taken = false;
    const take = () => { taken = true; el.classList.add('taken'); };
    for (const type of ['pointerdown', 'keydown']) el.addEventListener(type, take, {once: true, capture: true});
    const app = stage.app;
    const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
    // Only while the stage is on screen: its clock stops when it is not.
    const shown = async () => { while (!stage.visible || document.hidden) await wait(300); };
    for (const [verb, ...a] of steps) {
        await shown();
        if (taken) return;
        if (verb === 'wait') await wait(a[0]);
        else if (verb === 'click') {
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
