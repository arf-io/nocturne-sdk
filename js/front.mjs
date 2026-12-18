// The top of the front page.
//
// The front (apps/front) is a terminal program. Here the page draws the parts of it that are finer than cells, from
// the numbers the program hands over: the sky, the word, the lights, and the places where the exhibits hang. Each
// exhibit is a program of its own, in a thread of its own, at the size of a real screen. They all come together on
// one canvas (layers.mjs). Where the browser has no WebGL2, the front draws its sky and word in cells as in a terminal,
// and the exhibits lie over it on canvases of their own.
import {App, Stage, compile} from './host.mjs?v=4b8704cdcb09';
import {CellCanvas} from './canvas.mjs?v=8c79acfe8653';
import {CellLayer, LayerCanvas, PART, cellPixels} from './layers.mjs?v=31e78104214d';
import {player} from './player.mjs?v=2ae44e898b17';

const SCREEN = 9, COLOURS = 9;                      // apps/kit/nk.h: NK_SCREEN_NUMBERS; and the three colours before them
const MOST_COLUMNS = 240, MOST_ROWS = 70, FEWEST_COLUMNS = 72;
const RESTING = 2;                                  // programs kept, at rest, after their place has gone from view
const APPEAR_MS = 700;
const WAKE_MS = 3000;                               // how long one at the side runs before it rests: until it has drawn itself

// One exhibit, running: its thread, its clock, and the cells it last sent.
class Running {
    constructor(id, module, grid) {
        this.id = id; this.grid = grid; this.clock = 0; this.busy = true; this.frames = 0; this.appeared = null;
        const take = message => this.take(message);
        const begin = {start: {module, args: [id]}};
        try {
            this.worker = new Worker(new URL('./player.mjs?v=2ae44e898b17', import.meta.url), {type: 'module'});
            this.worker.addEventListener('message', event => take(event.data));
            // No module workers, or none allowed: the program runs in the page instead.
            this.worker.addEventListener('error', event => { event.preventDefault?.(); if (!this.frames) this.inline(take, begin); });
            // With a processor to itself it may move in every picture the display shows; in the page it keeps its own pace.
            this.worker.postMessage({start: {...begin.start, env: {NK_PACE: 'display'}}});
        } catch { this.inline(take, begin); }
    }
    inline(take, begin) {
        this.worker?.terminate();
        this.worker = null;
        this.here = player(take);
        this.here(begin);
    }
    take({ready, change, failed}) {
        if (failed) { this.failed = failed; console.warn(`nocturne: ${this.id}: ${failed}`); return; }
        this.busy = false;
        if (ready || !change) return;
        this.frames++;
        this.grid.apply(change);
        this.changed = true;
    }
    // Asked for its next picture only when it has answered for the last, so a slow one drops pictures and never falls
    // behind its clock.
    tick(ms, columns, rows, reduced) {
        this.clock += ms;
        if (this.busy || this.failed) return;
        this.busy = true;
        const message = {tick: {timeUs: this.clock * 1000, columns, rows, reduced}};
        if (this.worker) this.worker.postMessage(message); else this.here(message);
    }
    end() { this.worker?.terminate(); this.grid.remove(); }
}

// The cells of one exhibit on a canvas of its own, for a page without WebGL2: the same calls as CellLayer.
class CellSheet {
    constructor(host) {
        this.canvas = document.createElement('canvas');
        this.canvas.className = 'screen';
        this.canvas.setAttribute('aria-hidden', 'true');
        host.append(this.canvas);
        this.cells = new CellCanvas(this.canvas, {renderer: '2d'});
        this.columns = 0; this.rows = 0; this.width = 0;
    }
    setCell(width) { this.width = width; }
    apply({columns, rows, runs, words, texts}) {
        if (columns !== this.columns || rows !== this.rows) {
            this.columns = columns; this.rows = rows;
            this.frame = {columns, rows, cells: new Uint32Array(columns * rows * 4), clusters: new Map()};
        }
        // The canvas paints what differs between two arrays of cells, so it is given a new one.
        const cells = this.frame.cells.slice(), clusters = new Map(this.frame.clusters);
        let from = 0;
        for (let r = 0; r < runs.length; r += 3) {
            const first = runs[r] * columns + runs[r + 1], n = runs[r + 2] - runs[r + 1];
            cells.set(words.subarray(from * 4, (from + n) * 4), first * 4);
            for (let i = first; i < first + n; i++) if (texts.has(i)) clusters.set(i, texts.get(i)); else clusters.delete(i);
            from += n;
        }
        this.frame = {columns, rows, cells, clusters};
        this.cells.setCellWidth(this.width / (window.devicePixelRatio || 1));
        this.cells.draw(this.frame);
    }
    place({x, y, seen, shown}) {
        const dpr = window.devicePixelRatio || 1, s = this.canvas.style;
        s.transform = `translate(${x / dpr}px, ${y / dpr}px)`;
        s.opacity = String(seen * shown);
    }
    remove() { this.canvas.remove(); }
}

export class Front extends Stage {
    // Starts the front on el, a .stage with a canvas. urls: {front, play}, the two programs.
    static async start(el, urls, {open, log}) {
        const canvas = el.querySelector('canvas');
        // ?renderer=2d asks for the page as a browser without WebGL2 shows it.
        const flat = new URLSearchParams(location.search).get('renderer') === '2d';
        const layers = flat ? null : LayerCanvas.create(canvas);
        const app = await App.start(urls.front, {env: {NK_DRAWS: layers ? 'sky word screens' : 'screens'}, open, log});
        if (layers) app.clear = true;
        return new Front(el, canvas, app, layers, urls);
    }

    constructor(el, canvas, app, layers, urls) {
        super(canvas, app, {keys: 'focus', wheel: 'never', tap: true, cells: layers});
        this.el = el; this.layers = layers; this.urls = urls; this.slots = new Map(); this.resting = []; this.parts = {}; this.at = null;
        if (layers) {
            this.text = new CellLayer(layers, {solid: false});
            layers.onrestored = () => { this.dirty = true; };
        }
        // Where the pointer left is where it was last: under no exhibit, so they turn again by themselves.
        canvas.addEventListener('pointerleave', e => {
            const p = this.cellAt(e), {columns, rows} = this.grid();
            if (e.pointerType !== 'touch') app.pointer(0, Math.max(0, Math.min(columns - 1, p.x)), Math.max(0, Math.min(rows - 1, p.y)));
        });
        // The canvas's own size in device pixels, which no arithmetic on the page's pixels gives exactly at every zoom.
        this.box = null;
        const sized = new ResizeObserver(entries => {
            const {devicePixelContentBoxSize: device} = entries[entries.length - 1];
            this.box = device ? {width: device[0].inlineSize, height: device[0].blockSize} : null;
        });
        try { sized.observe(el, {box: 'device-pixel-content-box'}); } catch { sized.observe(el); }
    }
    get painter() { return this.layers ? 'LayerCanvas' : this.cells.constructor.name; }

    // The front's own grid: cells a little smaller than a page's text, in whole device pixels, and what is left of the
    // width shared out between the two sides.
    grid() {
        const pixel = window.devicePixelRatio || 1, box = this.el.getBoundingClientRect();
        const width = this.box?.width ?? Math.round(box.width * pixel), height = this.box?.height ?? Math.round(box.height * pixel);
        const css = box.width < 600 ? 7 : box.width < 900 ? 8 : 9.6, cell = cellPixels(css, pixel);
        const columns = Math.max(8, Math.floor(width / cell)), rows = Math.max(4, Math.min(160, Math.floor(height / (cell * 2))));
        return {pixel, width, height, unit: cell, cell: cell / pixel, columns, rows, x: this.layers ? Math.floor((width - columns * cell) / 2) : 0, y: 0};
    }
    cellAt(e) {
        if (!this.layers) return super.cellAt(e);
        const {pixel, unit, x, y} = this.grid(), box = this.canvas.getBoundingClientRect();
        return {x: Math.floor(((e.clientX - box.left) * pixel - x) / unit), y: Math.floor(((e.clientY - box.top) * pixel - y) / (unit * 2))};
    }

    // How a place of w by h cells of the front is filled with cells of an exhibit's own size.
    screenGrid(w, h, {pixel, unit}) {
        const width = w * unit, height = h * unit * 2;
        let cell = cellPixels(pixel < 1.75 ? 8 : 7, pixel);
        while (cell > 4 && width / cell < FEWEST_COLUMNS) cell -= 2;
        while (Math.floor(width / cell) > MOST_COLUMNS || Math.floor(height / cell / 2) > MOST_ROWS) cell += 2;
        return {cell, columns: Math.floor(width / cell), rows: Math.floor(height / cell / 2)};
    }

    picture(timeUs) {
        const at = this.grid(), before = performance.now();
        const ms = this.at === null ? 0 : Math.max(0, timeUs / 1000 - this.at);
        this.at = timeUs / 1000;
        if (this.layers) {
            const size = `${at.width} ${at.height} ${at.unit}`;
            if (size !== this.was) {
                this.was = size;
                this.dirty = true;
                this.layers.resize(at.width, at.height);
                this.text.setCell(at.unit);
            }
            const change = this.app.change(timeUs, at.columns, at.rows);
            if (change) { this.text.apply(change); this.dirty = true; }
            for (let part = 0; part < PART.SCREENS; part++) {
                const numbers = this.app.part(part);
                if (numbers) { this.layers.take(part, numbers); this.dirty = true; }
            }
        } else {
            this.cells.setCellWidth(at.cell);
            this.cells.draw(this.app.frame(timeUs, at.columns, at.rows));
        }
        const numbers = this.app.part(PART.SCREENS);
        if (numbers) { this.places = numbers; this.dirty = true; }
        const between = performance.now();
        const screens = this.placed ? this.hang(at, ms) : [];
        this.placed = true;                         // the exhibits are asked for once the front itself stands
        if (this.layers) {
            if (this.dirty) {
                const n = this.places ?? [];
                this.layers.draw({x: at.x, y: at.y, unit: at.unit, pixel: at.pixel, text: this.text, screens,
                                  frame: {line: n.slice(0, 3), far: n.slice(3, 6), bright: n.slice(6, 9)}});
                this.pictures = (this.pictures ?? 0) + 1;
            }
        } else for (const s of screens) s.grid.place(s);
        this.dirty = false;
        this.spent(between - before, performance.now() - between);
        this.options.onframe?.(null);
    }

    // The exhibits in view: started, moved, and asked for their next picture. Returns where each is.
    hang(at, ms) {
        const n = this.places, screens = [];
        if (!n) return screens;
        if (!this.module) { this.module = compile(this.urls.play).then(module => { this.play = module; }, error => console.warn('nocturne:', error)); }
        if (!this.play) return screens;
        const listed = new Set(), reduced = this.reduced.matches;
        for (let i = COLOURS; i + SCREEN <= n.length; i += SCREEN) {
            const [slot, piece, x, y, w, h, seen, lift, sheen] = n.subarray(i, i + SCREEN);
            listed.add(slot);
            const fit = this.screenGrid(w, h, at);
            let running = this.slots.get(slot);
            if (!running) {
                // The middle one first: the others wait until it has shown something.
                const middle = Math.abs(x - (at.columns - w) / 2) < w / 2;
                if (!middle && ![...this.slots.values()].some(r => r.frames)) continue;
                const id = this.app.name(piece), rest = this.resting.findIndex(r => r.id === id);
                running = rest >= 0 ? this.resting.splice(rest, 1)[0] : new Running(id, this.play, this.layers ? new CellLayer(this.layers) : new CellSheet(this.el));
                this.slots.set(slot, running);
            }
            const {grid} = running, left = at.x + x * at.unit, inView = left < at.width && left + w * at.unit > 0;
            grid.setCell(fit.cell);
            // The one in the middle runs, and one on its way there or away. What waits at the side has drawn itself and
            // rests, so that a visitor's machine runs one exhibit and not three.
            const away = Math.min(1, Math.abs(x - (at.columns - w) / 2) / w);
            if (away < 0.98 || (inView && running.clock < WAKE_MS) || !running.frames || grid.columns !== fit.columns || grid.rows !== fit.rows)
                running.tick(ms, fit.columns, fit.rows, reduced);
            if (running.changed) { running.changed = false; this.dirty = true; }
            if (!running.frames) continue;
            running.appeared ??= this.at;
            const appeared = reduced ? 1 : Math.min(1, (this.at - running.appeared) / APPEAR_MS);
            if (appeared < 1) this.dirty = true;
            const ground = this.layers?.parts[PART.SKY]?.subarray(28, 31) ?? [0, 0, 0];
            screens.push({grid, ground, seen, lift, sheen, shown: appeared * appeared * (3 - 2 * appeared) * (1 - 0.55 * away),
                          x: Math.round(left + (w * at.unit - grid.columns * grid.width) / 2), y: Math.round(at.y + y * at.unit * 2)});
        }
        for (const [slot, running] of this.slots) if (!listed.has(slot)) {
            this.slots.delete(slot);
            this.resting.push(running);
            if (this.resting.length > RESTING) this.resting.shift().end();
            this.layers?.tidy();
        }
        return screens;
    }

    // What is shown, for a test: the grids and their cells.
    describe() {
        const {unit, columns, rows} = this.grid();
        return [{name: 'front', cell: unit, columns, rows}, ...[...this.slots].map(([slot, r]) =>
            ({name: r.id, slot, cell: r.grid.width, columns: r.grid.columns, rows: r.grid.rows, frames: r.frames, beside: !!r.worker, failed: r.failed}))];
    }
}
