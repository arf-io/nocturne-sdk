// A frame on a canvas: every cell's background, then its glyph, at a whole
// number of device pixels per cell so edges stay crisp at any device pixel
// ratio. Braille, blocks and box drawing are cell geometry (glyphs.mjs);
// other glyphs use the monospace font stack, centred in their cells.
import {paintGeometric} from './glyphs.mjs?v=9bba4b0192f1';

export const FONT = 'ui-monospace, "SF Mono", "Cascadia Mono", Menlo, Consolas, "DejaVu Sans Mono", monospace';
const hex = new Map();
const css = rgb => {
    let s = hex.get(rgb);
    if (!s) { s = '#' + rgb.toString(16).padStart(6, '0'); if (hex.size < 65536) hex.set(rgb, s); }
    return s;
};

export class CellCanvas {
    constructor(canvas, {cellWidth = 8} = {}) {
        this.canvas = canvas;
        this.ctx = canvas.getContext('2d', {alpha: false});
        this.cellWidth = cellWidth;
        this.previous = null;
        this.frame = null;
    }

    // CSS pixels per cell column; rows are twice as tall.
    setCellWidth(css) {
        if (css !== this.cellWidth) { this.cellWidth = css; this.previous = null; if (this.frame) this.draw(this.frame); }
    }

    layout(columns, rows) {
        const dpr = window.devicePixelRatio || 1;
        const w = Math.max(2, Math.round(this.cellWidth * dpr)), h = w * 2;
        const width = columns * w, height = rows * h;
        if (this.canvas.width !== width || this.canvas.height !== height || this.w !== w || this.dpr !== dpr) {
            this.canvas.width = width;
            this.canvas.height = height;
            this.canvas.style.width = `${width / dpr}px`;
            this.canvas.style.height = `${height / dpr}px`;
            this.previous = null;
        }
        this.w = w; this.h = h; this.dpr = dpr;
    }

    draw(frame) {
        this.frame = frame;
        this.layout(frame.columns, frame.rows);
        const {ctx, w, h} = this, c = frame.cells, p = this.previous;
        const n = frame.columns * frame.rows;
        let changed = 0;
        if (p && p.length === c.length) for (let i = 0; i < c.length; i += 4)
            if (c[i] !== p[i] || c[i + 1] !== p[i + 1] || c[i + 2] !== p[i + 2] || c[i + 3] !== p[i + 3]) changed++;
        const full = !p || p.length !== c.length || changed > n * 0.35;
        ctx.font = `${Math.round(h * 0.7)}px ${FONT}`;
        ctx.textAlign = 'center';
        ctx.textBaseline = 'middle';
        if (full) {
            for (let y = 0; y < frame.rows; y++) {
                let x = 0;
                while (x < frame.columns) {
                    const bg = c[(y * frame.columns + x) * 4 + 2];
                    let end = x + 1;
                    while (end < frame.columns && c[(y * frame.columns + end) * 4 + 2] === bg) end++;
                    ctx.fillStyle = css(bg);
                    ctx.fillRect(x * w, y * h, (end - x) * w, h);
                    x = end;
                }
            }
            for (let i = 0; i < n; i++) this.glyph(frame, i);
        } else if (changed) {
            for (let i = 0; i < n; i++) {
                const k = i * 4;
                if (c[k] === p[k] && c[k + 1] === p[k + 1] && c[k + 2] === p[k + 2] && c[k + 3] === p[k + 3]) continue;
                const x = (i % frame.columns) * w, y = Math.floor(i / frame.columns) * h;
                ctx.save();
                ctx.beginPath();
                ctx.rect(x, y, w, h);
                ctx.clip();
                ctx.fillStyle = css(c[k + 2]);
                ctx.fillRect(x, y, w, h);
                this.glyph(frame, i);
                ctx.restore();
            }
        }
        this.previous = c;
    }

    glyph(frame, i) {
        const c = frame.cells, k = i * 4, flags = c[k + 3];
        if (!(flags & 1) || (flags & 2) || c[k] === 32) return;
        const {ctx, w, h} = this;
        const x = (i % frame.columns) * w, y = Math.floor(i / frame.columns) * h;
        ctx.fillStyle = css(c[k + 1]);
        if (!(flags & 4) && paintGeometric(ctx, c[k], x, y, w, h)) return;
        const columns = Math.max(1, (flags >> 8) & 255);
        const text = flags & 4 ? frame.clusters.get(i) ?? String.fromCodePoint(c[k]) : String.fromCodePoint(c[k]);
        ctx.fillText(text, x + (w * columns) / 2, y + h / 2 + h * 0.03);
    }

    // The cell under a client point (CSS pixels), clamped to the frame.
    cellAt(clientX, clientY) {
        const r = this.canvas.getBoundingClientRect();
        const columns = this.frame?.columns ?? 1, rows = this.frame?.rows ?? 1;
        const x = Math.floor(((clientX - r.left) * columns) / r.width), y = Math.floor(((clientY - r.top) * rows) / r.height);
        return {x: Math.min(columns - 1, Math.max(0, x)), y: Math.min(rows - 1, Math.max(0, y)),
                inside: clientX >= r.left && clientX < r.right && clientY >= r.top && clientY < r.bottom};
    }
}
