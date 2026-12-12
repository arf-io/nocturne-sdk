// A Nocturne application in a page.
//
// The applications under apps/ are C programs on the app kit. Built for
// wasm32-wasi they are the same programs with kit/nk_web.c as their run
// loop: main() builds its tree, calls nk_app_run, and nk_app_run parks.
// This file is the other half: a small WASI host (clock, arguments, an
// in-memory file system so fopen works), the frame loop, and the browser's
// input turned into the SDK's events. One module instance per application.
import {CellCanvas} from './canvas.mjs?v=8c79acfe8653';

const PARK = Symbol('park');
const E = {SUCCESS: 0, BADF: 8, EXIST: 20, INVAL: 28, NOENT: 44, NOSYS: 52, NOTDIR: 54, SPIPE: 70};

export const KEY = {
    Escape: 0x110000, Enter: 0x110001, Tab: 0x110002, Backspace: 0x110003, Insert: 0x110004, Delete: 0x110005,
    Home: 0x110006, End: 0x110007, PageUp: 0x110008, PageDown: 0x110009, ArrowUp: 0x11000a, ArrowDown: 0x11000b,
    ArrowLeft: 0x11000c, ArrowRight: 0x11000d, F1: 0x11000e, F2: 0x11000f, F3: 0x110010, F4: 0x110011,
    F5: 0x110012, F6: 0x110013, F7: 0x110014, F8: 0x110015, F9: 0x110016, F10: 0x110017, F11: 0x110018, F12: 0x110019,
};
const MOD = {SHIFT: 1, ALT: 2, CONTROL: 4, SUPER: 8};

// Files the application reads and writes, by absolute path.
export class Files {
    constructor() { this.files = new Map(); this.dirs = new Set(['/']); this.onwrite = null; this.keep = null; }
    // Keep the files under a directory in the browser's storage, so they are
    // there next time (the Studio's library). They live in IndexedDB, which
    // holds a screen carrying a model of several megabytes; a library an
    // earlier page kept in localStorage is read and moved there. Storage that
    // is full or refused only loses the keeping, never the write.
    async persist(...directories) {
        const prefix = 'nocturne-file:';
        const dirs = directories.map(Files.norm);
        const under = path => dirs.some(dir => path.startsWith(dir + '/'));
        const db = await Files.database().catch(error => { console.warn('this browser keeps no IndexedDB', error); return null; });
        const known = path => {
            for (let at = path.lastIndexOf('/'); at > 0; at = path.lastIndexOf('/', at - 1)) this.dirs.add(path.slice(0, at));
        };
        try {
            const moved = [];
            for (let i = 0; i < localStorage.length; i++) {
                const key = localStorage.key(i);
                if (!key?.startsWith(prefix) || !under(key.slice(prefix.length))) continue;
                const path = key.slice(prefix.length);
                this.set(path, localStorage.getItem(key));
                known(path);
                moved.push([key, path]);
            }
            if (db) for (const [key, path] of moved)
                await Files.put(db, path, this.get(path)).then(() => localStorage.removeItem(key)).catch(() => {});
        } catch (error) { console.warn('the library could not be read from this browser', error); }
        if (db) {
            for (const [path, data] of await Files.all(db).catch(() => []))
                if (under(path)) { this.set(path, data); known(path); }
        }
        this.keep = (path, data) => {
            if (!under(path)) return;
            if (db) Files.put(db, path, data).catch(error => console.warn('the library could not be kept in this browser', error));
            else try { localStorage.setItem(prefix + path, new TextDecoder().decode(data)); }
            catch (error) { console.warn('the library could not be kept in this browser', error); }
        };
    }
    static database() {
        return new Promise((resolve, reject) => {
            const request = indexedDB.open('nocturne-files', 1);
            request.onupgradeneeded = () => request.result.createObjectStore('files');
            request.onsuccess = () => resolve(request.result);
            request.onerror = () => reject(request.error);
        });
    }
    static put(db, path, data) {
        return new Promise((resolve, reject) => {
            const write = db.transaction('files', 'readwrite');
            write.objectStore('files').put(data.slice(), path);
            write.oncomplete = () => resolve();
            write.onerror = () => reject(write.error);
        });
    }
    static all(db) {
        return new Promise((resolve, reject) => {
            const store = db.transaction('files').objectStore('files');
            const keys = store.getAllKeys(), values = store.getAll();
            values.onsuccess = () => resolve(keys.result.map((key, i) => [key, values.result[i]]));
            values.onerror = () => reject(values.error);
        });
    }
    static norm(path) {
        const out = [];
        for (const part of path.split('/')) {
            if (!part || part === '.') continue;
            if (part === '..') out.pop(); else out.push(part);
        }
        return '/' + out.join('/');
    }
    set(path, data) { this.files.set(Files.norm(path), typeof data === 'string' ? new TextEncoder().encode(data) : data); }
    get(path) { return this.files.get(Files.norm(path)); }
    text(path) { const d = this.get(path); return d ? new TextDecoder().decode(d) : null; }
    list() { return [...this.files.keys()].sort(); }
}

function wasi(state) {
    const view = () => new DataView(state.memory.buffer);
    const bytes = (at, n) => new Uint8Array(state.memory.buffer, at, n);
    const decoder = new TextDecoder(), encoder = new TextEncoder();
    const lines = {1: '', 2: ''};
    const fds = new Map();          // fd -> {path, at, data, length, writing, dir}
    let next = 4;
    const strings = list => {
        const encoded = list.map(s => encoder.encode(s + '\0'));
        return {encoded, size: encoded.reduce((n, e) => n + e.length, 0)};
    };
    const put = (list, pointers, buffer) => {
        const v = view();
        for (const e of list.encoded) { v.setUint32(pointers, buffer, true); bytes(buffer, e.length).set(e); pointers += 4; buffer += e.length; }
        return E.SUCCESS;
    };
    const sizes = (list, count, size) => { const v = view(); v.setUint32(count, list.encoded.length, true); v.setUint32(size, list.size, true); return E.SUCCESS; };
    const args = strings(state.args), env = strings(state.env);
    const stat = (out, type, size) => {
        const v = view();
        for (let i = 0; i < 64; i += 4) v.setUint32(out + i, 0, true);
        v.setUint8(out + 16, type);
        v.setUint32(out + 24, 1, true);
        v.setUint32(out + 32, size, true);
        return E.SUCCESS;
    };
    const resolve = (dirfd, at, n) => {
        const name = decoder.decode(bytes(at, n));
        const base = dirfd === 3 ? '/' : fds.get(dirfd)?.path;
        return base === undefined ? null : Files.norm(base + '/' + name);
    };
    const known = {
        args_sizes_get: (count, size) => sizes(args, count, size),
        args_get: (pointers, buffer) => put(args, pointers, buffer),
        environ_sizes_get: (count, size) => sizes(env, count, size),
        environ_get: (pointers, buffer) => put(env, pointers, buffer),
        clock_res_get(id, out) { view().setBigUint64(out, 1000n, true); return E.SUCCESS; },
        // The module has no zone database, so its local time is UTC: the
        // wall clock it is given is already the visitor's local time, and
        // NK_ZONE (below) names the zone.
        clock_time_get(id, precision, out) {
            const ms = id === 0 ? Date.now() - new Date().getTimezoneOffset() * 60000 : performance.now();
            view().setBigUint64(out, BigInt(Math.round(ms * 1e6)), true);
            return E.SUCCESS;
        },
        random_get(at, n) { crypto.getRandomValues(bytes(at, n)); return E.SUCCESS; },
        fd_prestat_get(fd, out) {
            if (fd !== 3) return E.BADF;
            const v = view();
            v.setUint32(out, 0, true);
            v.setUint32(out + 4, 1, true);
            return E.SUCCESS;
        },
        fd_prestat_dir_name(fd, at, n) {
            if (fd !== 3) return E.BADF;
            bytes(at, 1)[0] = 0x2f;
            return E.SUCCESS;
        },
        fd_fdstat_get(fd, out) {
            const v = view(), file = fds.get(fd);
            if (fd > 3 && !file) return E.BADF;
            for (let i = 0; i < 24; i += 4) v.setUint32(out + i, 0, true);
            v.setUint8(out, fd < 3 ? 2 : fd === 3 || file.dir ? 3 : 4);
            v.setBigUint64(out + 8, 0xffffffffffffffffn, true);
            v.setBigUint64(out + 16, 0xffffffffffffffffn, true);
            return E.SUCCESS;
        },
        fd_fdstat_set_flags: () => E.SUCCESS,
        fd_filestat_get(fd, out) {
            const file = fds.get(fd);
            if (fd <= 3) return stat(out, fd === 3 ? 3 : 2, 0);
            return file ? stat(out, file.dir ? 3 : 4, file.length) : E.BADF;
        },
        path_filestat_get(dirfd, flags, at, n, out) {
            const path = resolve(dirfd, at, n);
            if (path === null) return E.BADF;
            if (state.files.dirs.has(path)) return stat(out, 3, 0);
            const data = state.files.files.get(path);
            return data ? stat(out, 4, data.length) : E.NOENT;
        },
        path_create_directory(dirfd, at, n) {
            const path = resolve(dirfd, at, n);
            if (path === null) return E.BADF;
            if (state.files.dirs.has(path) || state.files.files.has(path)) return E.EXIST;
            state.files.dirs.add(path);
            return E.SUCCESS;
        },
        path_open(dirfd, dirflags, at, n, oflags, rightsBase, rightsInheriting, fdflags, out) {
            const path = resolve(dirfd, at, n);
            if (path === null) return E.BADF;
            const CREAT = 1, DIRECTORY = 2, EXCL = 4, TRUNC = 8, APPEND = 1;
            let entry;
            if (state.files.dirs.has(path)) entry = {path, dir: true, at: 0, length: 0};
            else {
                if (oflags & DIRECTORY) return E.NOTDIR;
                const existing = state.files.files.get(path);
                if (!existing && !(oflags & CREAT)) return E.NOENT;
                if (existing && (oflags & CREAT) && (oflags & EXCL)) return E.EXIST;
                const writing = !!(oflags & (CREAT | TRUNC)) || !!(fdflags & APPEND);
                const data = existing && !(oflags & TRUNC) ? existing.slice() : new Uint8Array(0);
                entry = {path, data, length: data.length, at: fdflags & APPEND ? data.length : 0, writing};
            }
            fds.set(next, entry);
            view().setUint32(out, next++, true);
            return E.SUCCESS;
        },
        fd_close(fd) {
            const file = fds.get(fd);
            if (!file) return fd <= 3 ? E.SUCCESS : E.BADF;
            fds.delete(fd);
            if (file.writing) {
                const data = file.data.slice(0, file.length);
                state.files.files.set(file.path, data);
                state.files.keep?.(file.path, data);
                state.files.onwrite?.(file.path, data);
            }
            return E.SUCCESS;
        },
        fd_seek(fd, offset, whence, out) {
            const file = fds.get(fd);
            if (!file || file.dir) return fd < 3 ? E.SPIPE : E.BADF;
            const base = whence === 0 ? 0 : whence === 1 ? file.at : file.length;
            const to = base + Number(offset);
            if (to < 0) return E.INVAL;
            file.at = to;
            view().setBigUint64(out, BigInt(to), true);
            return E.SUCCESS;
        },
        fd_tell(fd, out) {
            const file = fds.get(fd);
            if (!file) return E.BADF;
            view().setBigUint64(out, BigInt(file.at), true);
            return E.SUCCESS;
        },
        fd_read(fd, iovs, count, read) {
            const file = fds.get(fd);
            if (!file || file.dir) return E.BADF;
            const v = view();
            let total = 0;
            for (let i = 0; i < count; i++) {
                const at = v.getUint32(iovs + i * 8, true), n = v.getUint32(iovs + i * 8 + 4, true);
                const take = Math.max(0, Math.min(n, file.length - file.at));
                bytes(at, take).set(file.data.subarray(file.at, file.at + take));
                file.at += take;
                total += take;
                if (take < n) break;
            }
            v.setUint32(read, total, true);
            return E.SUCCESS;
        },
        fd_write(fd, iovs, count, written) {
            const v = view(), file = fds.get(fd);
            if (fd !== 1 && fd !== 2 && (!file || file.dir)) return E.BADF;
            let total = 0;
            for (let i = 0; i < count; i++) {
                const at = v.getUint32(iovs + i * 8, true), n = v.getUint32(iovs + i * 8 + 4, true);
                if (file) {
                    const end = file.at + n;
                    if (end > file.data.length) {
                        const grown = new Uint8Array(Math.max(end, file.data.length * 2, 1024));
                        grown.set(file.data.subarray(0, file.length));
                        file.data = grown;
                    }
                    file.data.set(bytes(at, n), file.at);
                    file.at = end;
                    file.length = Math.max(file.length, end);
                    file.writing = true;
                } else lines[fd] += decoder.decode(bytes(at, n).slice());
                total += n;
            }
            v.setUint32(written, total, true);
            for (const k of [1, 2]) {
                let nl;
                while ((nl = lines[k].indexOf('\n')) >= 0) { state.log(k, lines[k].slice(0, nl)); lines[k] = lines[k].slice(nl + 1); }
            }
            return E.SUCCESS;
        },
        fd_sync: () => E.SUCCESS,
        fd_datasync: () => E.SUCCESS,
        sched_yield: () => E.SUCCESS,
        proc_exit(code) { throw new Error(`the application exited with status ${code}`); },
    };
    return new Proxy(known, {get: (target, name) => target[name] ?? (() => E.NOSYS)});
}

const compiled = new Map();
export function compile(url) {
    let module = compiled.get(url);
    if (!module) {
        module = (WebAssembly.compileStreaming
            ? WebAssembly.compileStreaming(fetch(url)).catch(() => fetch(url).then(r => r.arrayBuffer()).then(b => WebAssembly.compile(b)))
            : fetch(url).then(r => r.arrayBuffer()).then(b => WebAssembly.compile(b)));
        compiled.set(url, module);
    }
    return module;
}

// One running application.
export class App {
    // options: args (after the program name), files (a Files), log(fd, line),
    // open(url) for nk_app_open.
    static async start(url, {args = [], files = new Files(), log = () => {}, open = () => {}} = {}) {
        const module = await compile(url);
        const zone = new Intl.DateTimeFormat('en', {timeZoneName: 'short'}).formatToParts(new Date()).find(p => p.type === 'timeZoneName')?.value ?? '';
        const state = {memory: null, args: ['nocturne', ...args], env: /^[A-Za-z0-9+: -]{1,15}$/.test(zone) ? [`NK_ZONE=${zone}`] : [], files, log};
        const decoder = new TextDecoder();
        const instance = await WebAssembly.instantiate(module, {
            wasi_snapshot_preview1: wasi(state),
            nocturne: {
                park() { throw PARK; },
                open(at, n) { open(decoder.decode(new Uint8Array(state.memory.buffer, at, n).slice())); },
            },
        });
        state.memory = instance.exports.memory;
        try {
            instance.exports._start();
        } catch (error) {
            if (error !== PARK) throw error;
        }
        if (!instance.exports.nw_running()) throw new Error('the application did not start');
        return new App(instance.exports, files);
    }

    constructor(exports, files) {
        this.x = exports; this.files = files; this.encoder = new TextEncoder(); this.decoder = new TextDecoder();
        this.columns = 0; this.rows = 0;
    }
    get running() { return !!this.x.nw_running(); }
    set reduced(value) { this.x.nw_reduced(value ? 1 : 0); }

    withText(text, call) {
        if (!text) return call(0, 0);
        const data = this.encoder.encode(text);
        const at = this.x.nw_alloc(data.length);
        new Uint8Array(this.x.memory.buffer, at, data.length).set(data);
        try { return call(at, data.length); } finally { this.x.nw_free(at); }
    }

    // Advance to timeUs and return the frame: {columns, rows, cells, clusters}.
    frame(timeUs, columns, rows) {
        const result = this.x.nw_frame(timeUs, columns, rows);
        columns = Math.max(8, columns); rows = Math.max(4, rows);
        // -1: nothing was asked to be drawn again, so the last frame stands (the presenter sees the same cells).
        if (result === -1 && this.shown && this.shown.columns === columns && this.shown.rows === rows) return this.shown;
        if (result) throw new Error(`nocturne: frame failed (${result})`);
        const cells = new Uint32Array(this.x.memory.buffer, this.x.nw_cells(), columns * rows * 4).slice();
        const clusters = new Map();
        for (let i = 0, n = columns * rows; i < n; i++)
            if (cells[i * 4 + 3] & 4) {
                const at = this.x.nw_glyph(i % columns, Math.floor(i / columns));
                clusters.set(i, this.decoder.decode(new Uint8Array(this.x.memory.buffer, at, this.x.nw_length()).slice()));
            }
        this.columns = columns; this.rows = rows;
        this.shown = {columns, rows, cells, clusters};
        return this.shown;
    }
    key(key, modifiers = 0, text = '') { return this.withText(text, (at, n) => this.x.nw_key(key, modifiers, 0, at, n)); }
    text(text, paste = false) { return this.withText(text, (at, n) => this.x.nw_text(at, n, paste ? 1 : 0)); }
    pointer(kind, x, y, button = 0, pressed = 0, modifiers = 0) { return this.x.nw_pointer(kind, x | 0, y | 0, button, pressed, modifiers); }
    wheel(x, y, dx, dy, modifiers = 0) { return this.x.nw_wheel(x | 0, y | 0, dx | 0, dy | 0, modifiers); }
}

const modifiers = e => (e.shiftKey ? MOD.SHIFT : 0) | (e.altKey ? MOD.ALT : 0) | (e.ctrlKey ? MOD.CONTROL : 0) | (e.metaKey ? MOD.SUPER : 0);
const buttons = mask => (mask & 1 ? 1 : 0) | (mask & 4 ? 2 : 0) | (mask & 2 ? 4 : 0);
const button = index => (index === 0 ? 1 : index === 1 ? 2 : index === 2 ? 4 : 0);

// A stage: a canvas that an application fills. The grid follows the
// element's size; the application runs while the stage is on screen.
//   keys: 'focus' (the canvas takes keys while focused), 'page' (the whole
//         page's keys go to it) or 'none'
//   wheel: 'always', or 'focus' so a page still scrolls past an unfocused stage
//   tab: whether Tab goes to the application (else it moves focus as usual)
//   fps: 0 (the default) draws every frame the display shows; a number caps it
export class Stage {
    constructor(canvas, app, {cell = 9, minColumns = 40, minRows = 12, maxColumns = 400, maxRows = 160, columns = 0, rows = 0,
                              keys = 'focus', wheel = 'focus', tab = false, onquit = null, onframe = null, fps = 0} = {}) {
        this.canvas = canvas; this.app = app; this.cells = new CellCanvas(canvas, {cellWidth: cell});
        this.options = {cell, minColumns, minRows, maxColumns, maxRows, columns, rows, keys, wheel, tab, onquit, onframe, fps};
        this.epoch = null; this.visible = true; this.raf = 0; this.last = -1e9; this.wheelRest = 0; this.cost = [0, 0];
        this.reduced = matchMedia('(prefers-reduced-motion: reduce)');
        app.reduced = this.reduced.matches;
        this.reduced.addEventListener?.('change', () => { app.reduced = this.reduced.matches; });
        this.tick = this.tick.bind(this);
        this.observe();
        this.listen();
        this.schedule();
    }

    // Whole cells that fit the canvas's box: fit the width, then let the
    // cell grow so the grid is never wider than maxColumns. A stage given
    // columns and rows keeps exactly that grid and sizes the cell to it.
    grid() {
        const box = this.canvas.parentElement.getBoundingClientRect();
        const o = this.options;
        if (o.columns && o.rows) {
            const dpr = window.devicePixelRatio || 1;
            const px = Math.max(2, Math.floor(Math.min(box.width / o.columns, box.height / (o.rows * 2)) * dpr + 0.01));
            return {cell: px / dpr, columns: o.columns, rows: o.rows};
        }
        let cell = o.cell;
        if (box.width / cell > o.maxColumns) cell = box.width / o.maxColumns;
        if (box.width / cell < o.minColumns) cell = box.width / o.minColumns;
        const dpr = window.devicePixelRatio || 1;
        cell = Math.max(2, Math.round(cell * dpr)) / dpr;
        const columns = Math.max(8, Math.floor(box.width / cell + 0.001));
        const rows = Math.min(o.maxRows, Math.max(o.minRows, Math.floor(box.height / (cell * 2) + 0.001)));
        return {cell, columns, rows};
    }

    observe() {
        new IntersectionObserver(entries => {
            this.visible = entries[entries.length - 1].isIntersecting;
            this.schedule();
        }, {rootMargin: '80px'}).observe(this.canvas);
        document.addEventListener('visibilitychange', () => this.schedule());
    }
    schedule() {
        if (this.raf || !this.visible || document.hidden || this.dead) return;
        this.raf = requestAnimationFrame(this.tick);
    }
    tick(at) {
        this.raf = 0;
        // Every frame the display shows (60, 120, 240 a second, as it refreshes), unless fps asks for fewer.
        if (!this.options.fps || at - this.last >= 1000 / this.options.fps - 2) {
            this.last = at;
            // The application's clock only runs while it is being shown.
            if (this.epoch === null) this.epoch = at; else if (at - this.shown > 400) this.epoch += at - this.shown - 16;
            this.shown = at;
            try {
                const {cell, columns, rows} = this.grid();
                this.cells.setCellWidth(cell);
                const before = performance.now();
                const frame = this.app.frame((at - this.epoch) * 1000, columns, rows);
                const between = performance.now();
                this.cells.draw(frame);
                // Milliseconds per frame, smoothed: [the application, the canvas].
                this.cost[0] += (between - before - this.cost[0]) * 0.1;
                this.cost[1] += (performance.now() - between - this.cost[1]) * 0.1;
                this.options.onframe?.(frame);
            } catch (error) {
                this.dead = true;
                console.error(error);
                this.canvas.dispatchEvent(new CustomEvent('nocturne-error', {detail: error, bubbles: true}));
                return;
            }
        }
        this.schedule();
    }

    cellAt(e) { return this.cells.cellAt(e.clientX, e.clientY); }
    afterInput() {
        if (!this.app.running && this.options.onquit) { const quit = this.options.onquit; this.options.onquit = null; quit(); }
    }

    listen() {
        const c = this.canvas, o = this.options;
        c.addEventListener('pointermove', e => { const p = this.cellAt(e); this.app.pointer(0, p.x, p.y, 0, buttons(e.buttons), modifiers(e)); });
        c.addEventListener('pointerdown', e => {
            if (o.keys === 'focus') c.focus({preventScroll: true});
            c.setPointerCapture?.(e.pointerId);
            const p = this.cellAt(e);
            this.app.pointer(0, p.x, p.y, 0, 0, modifiers(e));
            this.app.pointer(1, p.x, p.y, button(e.button), buttons(e.buttons), modifiers(e));
            this.afterInput();
            if (e.pointerType !== 'touch') e.preventDefault();
        });
        c.addEventListener('pointerup', e => { const p = this.cellAt(e); this.app.pointer(2, p.x, p.y, button(e.button), buttons(e.buttons), modifiers(e)); this.afterInput(); });
        c.addEventListener('pointercancel', () => this.app.pointer(3, 0, 0));
        c.addEventListener('contextmenu', e => e.preventDefault());
        c.addEventListener('wheel', e => {
            if (o.wheel === 'never' || (o.wheel === 'focus' && document.activeElement !== c)) return;
            e.preventDefault();
            this.wheelRest += e.deltaMode === 1 ? e.deltaY * 30 : e.deltaY;
            const steps = Math.trunc(this.wheelRest / 30);
            if (!steps) return;
            this.wheelRest -= steps * 30;
            const p = this.cellAt(e);
            this.app.wheel(p.x, p.y, 0, Math.max(-6, Math.min(6, steps)), modifiers(e));
        }, {passive: false});
        const target = o.keys === 'page' ? window : o.keys === 'focus' ? c : null;
        target?.addEventListener('keydown', e => {
            if (e.isComposing) return;
            if (e.metaKey && !e.ctrlKey) return;                       // the browser's own shortcuts
            if (e.key === 'Tab' && !o.tab) return;
            let key = KEY[e.key], text = '';
            if (key === undefined) {
                const points = [...e.key];
                if (points.length !== 1) return;                        // Shift, Dead, media keys
                key = points[0].codePointAt(0);
                if (!e.ctrlKey && !e.altKey) text = e.key;
                else key = e.key.toLowerCase().codePointAt(0);
            }
            e.preventDefault();
            this.app.key(key, modifiers(e) & ~(text ? MOD.SHIFT : 0), text);
            this.afterInput();
        });
        target?.addEventListener('paste', e => {
            const text = e.clipboardData?.getData('text');
            if (text) { e.preventDefault(); this.app.text(text, true); }
        });
    }
}

// Start an application on a canvas. Returns the stage.
export async function mount(canvas, url, {args = [], files, log, open, ...stage} = {}) {
    const app = await App.start(url, {args, files, log, open: open ?? (href => { window.location.href = href; })});
    return new Stage(canvas, app, stage);
}
