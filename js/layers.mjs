// One canvas, drawn in layers by WebGL2 at the screen's own pixels: grids of cells at any place and cell size, a sky
// drawn from a camera and a list of stars, a word drawn from its strokes, soft lights, and frames round the grids.
//
// Nothing here is made again for a picture that has not changed. A grid keeps its cells on the GPU and is sent only the
// runs of cells that differ; the sky and the word are a few dozen numbers a picture; the stars, the haze's colours and
// the word's outline are sent when they change, which is when the window or the colours do. What moves over the whole
// canvas (the sky) is moved by the GPU.
//
// The numbers come from the program (apps/kit/nk.h: NkPart; apps/kit/nk_sky.h says what each of the sky's is), and the
// sky's formulas are the SDK's own: src/sky.c for the haze, src/backdrop.c for the stars, src/twinkle.c.
import {paintGeometric} from './glyphs.mjs?v=9bba4b0192f1';

const FONT = 'ui-monospace, "SF Mono", "Cascadia Mono", Menlo, Consolas, "DejaVu Sans Mono", monospace';
export const PART = {SKY: 0, STARS: 1, HAZE: 2, WORD: 3, STROKES: 4, LIGHTS: 5, SCREENS: 6};
const STAR = 7, STROKE = 7, LIGHT = 7, MOST_LIGHTS = 9;

const HEAD = `#version 300 es
precision highp float;
precision highp int;
precision highp usampler2D;
`;
// A rectangle in device pixels from the canvas's top left, at a depth: z 0 is in front.
const PLACE = `
uniform vec2 canvas;
vec4 place(vec2 p, float z) { return vec4(p.x / canvas.x * 2.0 - 1.0, 1.0 - p.y / canvas.y * 2.0, z * 2.0 - 1.0, 1.0); }
`;
const QUAD = `${HEAD}${PLACE}
uniform vec4 rect;            // left, top, right, bottom
uniform float depth;
out vec2 at;
void main() {
    at = mix(rect.xy, rect.zw, vec2(gl_VertexID & 1, gl_VertexID >> 1));
    gl_Position = place(at, depth);
}`;
// The eighth of a level that keeps a slow dark gradient from showing steps: a fixed pattern, so nothing shimmers.
const DITHER = `
float grain(vec2 p) { return fract(52.9829189 * fract(dot(floor(p), vec2(0.06711056, 0.00583715)))) - 0.5; }
`;

const CELLS = `${HEAD}
uniform usampler2D cells;     // per cell: its glyph's place in the atlas plus one (the top bit marks a colour glyph), ink, paper, flags
uniform sampler2D atlas;      // each glyph two cells wide: coverage in alpha, and a colour glyph's own colours
uniform vec2 origin;          // where the grid's top left cell is
uniform vec2 cell;
uniform ivec2 grid;
uniform int across;
uniform float shown;          // 0 the ground, 1 the cells
uniform vec3 ground;
uniform float alpha;
in vec2 at;
out vec4 color;
vec4 paint(uint c) { return vec4(float((c >> 16) & 255u), float((c >> 8) & 255u), float(c & 255u), float(c >> 24)) / 255.0; }
void main() {
    vec2 px = at - origin;
    ivec2 here = clamp(ivec2(floor(px / cell)), ivec2(0), grid - 1);
    uvec4 c = texelFetch(cells, here, 0);
    vec2 local = px - vec2(here) * cell;
    uvec4 lead = c;
    if ((c.w & 2u) != 0u && here.x > 0) { lead = texelFetch(cells, here - ivec2(1, 0), 0); local.x += cell.x; }
    vec4 paper = paint(c.z), ink = paint(lead.y), glyph = vec4(0.0);
    uint slot = lead.x & 0x7fffffffu;
    if (slot != 0u) {
        int s = int(slot) - 1;
        glyph = texelFetch(atlas, ivec2(vec2(float(s % across) * 2.0 * cell.x, float(s / across) * cell.y) + floor(local)), 0);
        if ((lead.x & 0x80000000u) != 0u) ink.rgb = glyph.rgb;
    }
    // Ink over paper, premultiplied, so a cell with no paper shows what is under the layer.
    float over = glyph.a * ink.a, under = paper.a * (1.0 - over);
    vec4 cellColor = vec4(ink.rgb * over + paper.rgb * under, over + under);
    color = mix(vec4(ground, 1.0) * cellColor.a, cellColor, shown) * alpha;
}`;

// The haze, over a mesh fine enough that its straight lines cannot be told from the clouds' curves. src/sky.c, haze_scalar.
const HAZE_ACROSS = 112;
const HAZE_VERTEX = `${HEAD}${PLACE}
uniform ivec2 mesh;
uniform vec4 haze;            // is there one, heading, energy, seconds a turn
uniform float time;
out float level;
out float hue;
out vec2 at;
uint mix32(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16); }
float lattice(ivec3 p) { return float(mix32(uint(p.x) * 73856093u ^ uint(p.y) * 19349663u ^ uint(p.z) * 83492791u) & 0xffffu) / 65535.0; }
float ease(float t) { t = clamp(t, 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
float noise(vec3 p) {
    vec3 f = floor(p); ivec3 i = ivec3(f); vec3 u = p - f; u = u * u * (3.0 - 2.0 * u);
    float n[2];
    for (int k = 0; k < 2; k++) {
        float a = lattice(i + ivec3(0, 0, k)), b = lattice(i + ivec3(1, 0, k)), c = lattice(i + ivec3(0, 1, k)), d = lattice(i + ivec3(1, 1, k));
        n[k] = a + (b - a) * u.x + (c - a) * u.y + (a - b - c + d) * u.x * u.y;
    }
    return mix(n[0], n[1], u.z);
}
void main() {
    vec2 q = vec2(gl_VertexID >> 1, gl_InstanceID + (gl_VertexID & 1)) / vec2(mesh);
    float t = time;
    float flow = noise(vec3(q.x * 1.6 + haze.y * 0.01, q.y * 1.2, t * 0.04));
    float cloud = noise(vec3(q.x * 3.4 + flow * 1.4 + t * 0.02, q.y * 2.6 - t * 0.015, t * 0.07));
    float fine = noise(vec3(q.x * 7.0 - t * 0.03, q.y * 5.0, t * 0.1));
    level = haze.x * ease((0.72 * cloud + 0.28 * fine - 0.3) / 0.42) * (0.5 + 0.5 * haze.z);
    hue = flow * 0.42 + q.x * 0.2 + q.y * 0.1 + fract(t / haze.w);
    at = q * canvas;
    gl_Position = place(at, 0.95);
}`;
const HAZE_FRAGMENT = `${HEAD}${DITHER}
uniform sampler2D table;      // hues across, levels down
uniform vec3 background;
uniform bool hazy;
uniform int lights;
uniform vec4 light[${MOST_LIGHTS}];       // x, y, radius in device pixels, strength
uniform vec3 lightColor[${MOST_LIGHTS}];
in float level;
in float hue;
in vec2 at;
out vec4 color;
void main() {
    vec3 c = background;
    if (hazy) { float down = float(textureSize(table, 0).y); c = texture(table, vec2(hue, (level * (down - 1.0) + 0.5) / down)).rgb; }
    for (int i = 0; i < lights; i++) {
        float d = distance(at, light[i].xy) / light[i].z;
        if (d < 1.0) c = mix(c, lightColor[i], (1.0 - d) * (1.0 - d) * light[i].w);
    }
    color = vec4(c + grain(gl_FragCoord.xy) / 255.0, 1.0);
}`;

// A star is a point of light with the streak it leaves behind it. src/backdrop.c, generate and draw_star; the look is
// star_look of apps/kit/nk_sky.c, with a size where the cells have a choice of glyphs.
const STAR_VERTEX = `${HEAD}${PLACE}
layout(location = 0) in vec3 home;
layout(location = 1) in vec3 light;      // luminance, phase, how long its twinkle is
layout(location = 2) in float tint;
uniform mat3 view;            // rows: right, up, forward
uniform vec3 drift, streak, twinkle;
uniform float reach, longest, time, energy, tangent, nearest, pixel;
out vec2 at;
flat out vec2 head, tail;
flat out vec4 color;          // rgb, and how bright
flat out vec2 size;           // the core's radius, and how much of a four-pointed star it is
void main() {
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    vec3 p = home + drift;
    vec3 eye = vec3(dot(p, view[0]), dot(p, view[1]), dot(p, view[2]));
    if (eye.z < max(nearest, 1.2)) return;
    float focal = canvas.x / (2.0 * tangent), away = length(p);
    head = canvas * 0.5 + vec2(eye.x, -eye.y) * focal / eye.z;
    vec3 was = p - streak, e = vec3(dot(was, view[0]), dot(was, view[1]), dot(was, view[2]));
    tail = e.z > max(nearest, 1.2) ? canvas * 0.5 + vec2(e.x, -e.y) * focal / e.z : head;
    float run = distance(head, tail);
    if (run > longest) tail = head + (tail - head) * longest / run;
    float near = 1.0 - clamp(away / 90.0, 0.0, 1.0), lum = light.x;
    float alpha = clamp((0.7 + 0.6 * lum * lum) * (0.8 + 0.5 * near), 0.0, 1.0) * (0.55 + 0.45 * energy);
    float period = twinkle.x + light.z * twinkle.y, turn = fract(mod(time, period) / period + light.y);
    alpha *= twinkle.z + (1.0 - twinkle.z) * (0.5 + 0.5 * sin(6.28318530718 * turn));
    // Where the stars end, they come and go faintly, not all at once.
    alpha *= 1.0 - smoothstep(0.82, 1.0, away / reach);
    uint c = uint(tint);
    color = vec4(float((c >> 16) & 255u), float((c >> 8) & 255u), float(c & 255u), 255.0 * alpha) / 255.0;
    size = vec2((0.42 + 1.05 * lum * lum * lum) * (0.65 + 0.95 * near) * pixel, lum > 0.965 && near > 0.4 ? 1.0 : 0.0);
    float wide = size.x * (size.y > 0.0 ? 11.0 : 4.0) + 1.5;
    vec2 along = distance(head, tail) > 0.01 ? normalize(head - tail) : vec2(1.0, 0.0), side = vec2(-along.y, along.x);
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    at = mix(tail - along * wide, head + along * wide, corner.x) + side * wide * (corner.y * 2.0 - 1.0);
    gl_Position = place(at, 0.9);
}`;
const STAR_FRAGMENT = `${HEAD}
in vec2 at;
flat in vec2 head, tail;
flat in vec4 color;
flat in vec2 size;
out vec4 result;
void main() {
    vec2 run = head - tail, d = at - head;
    float length2 = dot(run, run), along = length2 > 0.01 ? clamp(dot(at - tail, run) / length2, 0.0, 1.0) : 1.0;
    float core = clamp(size.x - length(d) + 0.5, 0.0, 1.0) * min(1.0, size.x * 1.6);
    float glow = 0.30 * exp(-dot(d, d) / (size.x * size.x * 3.2));
    float thin = max(size.x * 0.62 * along, 0.35);
    float trail = length2 > 1.0 ? clamp(thin - distance(at, tail + run * along) + 0.5, 0.0, 1.0) * along * along * 0.62 : 0.0;
    if (size.y > 0.0) {
        vec2 ray = abs(d) / size.x;
        glow += 0.75 * (exp(-ray.x * 0.42 - ray.y * ray.y * 2.6) + exp(-ray.y * 0.42 - ray.x * ray.x * 2.6)) * smoothstep(10.5, 6.0, max(ray.x, ray.y));
    }
    float lit = clamp(max(core, trail) + glow, 0.0, 1.0) * color.a;
    result = vec4(color.rgb * lit, lit * 0.75);
}`;

// The word's outline, made once for a size: for every pixel near a stroke, how far it is from the nearest one and when
// the pen comes to it. Red is the distance within eight pixels of the edge, green the distance as far as the halo goes,
// blue and alpha the time.
const STROKE_VERTEX = `${HEAD}${PLACE}
layout(location = 0) in vec4 ends;
layout(location = 1) in vec3 drawn;      // of its letter: how much at either end; which letter
uniform float unit, margin;
out vec2 at;
flat out vec4 line;
flat out vec3 part;
void main() {
    line = ends * unit + margin;
    part = drawn;
    vec2 low = min(line.xy, line.zw) - margin, high = max(line.xy, line.zw) + margin;
    at = mix(low, high, vec2(gl_VertexID & 1, gl_VertexID >> 1));
    gl_Position = place(at, 0.0);
}`;
const STROKE_FRAGMENT = `${HEAD}
uniform float halfPen, margin;
uniform vec2 letter;          // when each starts after the last, how long each takes
uniform bool timed;           // the second time: where strokes cross, the first to come there says when
in vec2 at;
flat in vec4 line;
flat in vec3 part;
out vec4 result;
void main() {
    vec2 run = line.zw - line.xy;
    float u = clamp(dot(at - line.xy, run) / max(dot(run, run), 1e-6), 0.0, 1.0), d = distance(at, line.xy + run * u);
    float s = clamp(mix(part.x, part.y, u), 0.0, 1.0);
    // The pen eases in and out of a letter; this is when it has drawn s of it.
    float when = part.z * letter.x + letter.y * (0.5 - sin(asin(1.0 - 2.0 * s) / 3.0));
    float ticks = clamp(when / 4.0, 0.0, 1.0) * 65535.0;
    result = vec4(clamp(0.5 + (halfPen - d) / 16.0, 0.0, 1.0), clamp(1.0 - max(d - halfPen, 0.0) / (margin - halfPen), 0.0, 1.0),
                  floor(ticks / 256.0) / 255.0, mod(ticks, 256.0) / 255.0);
    gl_FragDepth = timed && d < halfPen + 1.0 ? clamp(when / 4.0, 0.0, 1.0) * 0.1 : 0.1 + 0.9 * clamp(d / (margin * 2.0), 0.0, 1.0);
}`;
// The word itself: fine round dots on one lattice, larger toward the middle of a stroke, so its edges are smooth at any
// angle; a thin body under them; and a halo.
const WORD_FRAGMENT = `${HEAD}
uniform sampler2D outline;
uniform vec4 rect;
uniform float pitch, pen, sweep, margin, time;
uniform bool still, drawing;
uniform vec3 first, last, bright;
in vec2 at;
out vec4 result;
float when(vec4 t) { return (floor(t.b * 255.0 + 0.5) * 256.0 + floor(t.a * 255.0 + 0.5)) / 65535.0 * 4.0; }
float random(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }
void main() {
    vec2 px = at - rect.xy, size = rect.zw - rect.xy;
    vec4 here = texelFetch(outline, ivec2(px.x, size.y - px.y), 0);
    if (here.g <= 0.0) discard;
    vec2 id = floor(px / pitch), middle = (id + 0.5) * pitch;
    vec4 dotAt = texelFetch(outline, clamp(ivec2(middle.x, size.y - middle.y), ivec2(0), ivec2(size) - 1), 0);
    float inside = (dotAt.r - 0.5) * 16.0, came = when(dotAt), there = when(here);
    float grown = smoothstep(came, came + 0.05, pen), cover = smoothstep(-0.55 * pitch, 0.75 * pitch, inside);
    float radius = pitch * 0.52 * sqrt(cover) * grown, age = max(pen - there, 0.0);
    float spot = clamp(radius - distance(px, middle) + 0.5, 0.0, 1.0) * smoothstep(0.0, 0.2, cover) * grown;
    // Where dots are only a few pixels wide the body under them carries the edge.
    float body = clamp((here.r - 0.5) * 16.0 + 0.5, 0.0, 1.0) * (still ? 1.0 : smoothstep(0.0, 0.05, age)) * mix(0.52, 0.30, smoothstep(3.0, 5.0, pitch));
    float across = (px.x - margin) / (size.x - 2.0 * margin);
    vec3 c = mix(first, last, clamp(across * 1.15 - 0.05, 0.0, 1.0));
    float light = smoothstep(0.0, 1.0, 1.0 - clamp(abs(across + px.y / size.x * 0.25 - sweep) / 0.14, 0.0, 1.0));
    float fresh = still ? 0.0 : exp(-max(pen - came, 0.0) * 2.6) * grown;
    float own = still ? 0.0 : 0.10 * sin(time * (0.8 + random(id) * 1.6) + random(id.yx) * 6.2832);
    vec3 lit = mix(c, bright, clamp(0.16 + 0.72 * light + 0.8 * fresh + own, 0.0, 1.0));
    float lit0 = still ? 0.13 : 0.13 + 0.20 * light;
    if (drawing) {
        // The halo follows the pen. Its edge is soft: it is what the places round this one have of it.
        float sum = 0.0, count = 0.001;
        for (int i = 0; i < 12; i++) {
            float turn = float(i) * 2.3999632, far = margin * 0.42 * sqrt((float(i) + 0.5) / 12.0);
            vec4 near = texelFetch(outline, clamp(ivec2(px.x + cos(turn) * far, size.y - px.y + sin(turn) * far), ivec2(0), ivec2(size) - 1), 0);
            if (near.g <= 0.0) continue;
            float past = pen - when(near);
            sum += smoothstep(0.0, 0.4, past) * (lit0 + 0.45 * exp(-max(past, 0.0) * 2.2));
            count += 1.0;
        }
        lit0 = sum / count;
    }
    float halo = here.g * here.g * here.g * lit0;
    float solid = max(spot, body);
    result = vec4(lit * solid + c * halo * (1.0 - solid), solid + halo * 0.35 * (1.0 - solid));
}`;

// The frame round a grid: a hairline whose colour runs from one corner to the other, a light that goes round it, and the
// shade the screen throws on the sky.
const FRAME_FRAGMENT = `${HEAD}
uniform vec4 box;             // the grid itself
uniform float thick, shade, alpha, lift, sheen;
uniform vec3 line, far, bright;
in vec2 at;
out vec4 result;
void main() {
    vec2 middle = (box.xy + box.zw) * 0.5, size = (box.zw - box.xy) * 0.5;
    vec2 q = abs(at - middle) - size;
    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
    if (d <= 0.0) discard;
    if (max(q.x, q.y) <= thick) {
        vec2 corner = clamp((at - box.xy) / (box.zw - box.xy), 0.0, 1.0);
        vec3 c = mix(line, mix(line, far, 0.45 + 0.4 * lift), (corner.x + corner.y) * 0.5);
        // How far round the frame this is, from the top left, clockwise.
        float w = box.z - box.x, h = box.w - box.y, round = 2.0 * (w + h);
        float along = at.y <= box.y ? corner.x * w : at.x >= box.z ? w + corner.y * h : at.y >= box.w ? w + h + (1.0 - corner.x) * w : 2.0 * w + h + (1.0 - corner.y) * h;
        float gap = abs(fract(along / round - sheen + 0.5) - 0.5);
        c = mix(c, bright, smoothstep(0.09, 0.0, gap) * (0.45 + 0.5 * lift));
        result = vec4(c, 1.0) * alpha;
        return;
    }
    vec2 low = abs(at - middle - vec2(0.0, shade * 0.22)) - size;
    float dark = 0.62 * exp(-3.4 * max(length(max(low, 0.0)) + min(max(low.x, low.y), 0.0), 0.0) / shade);
    result = vec4(vec3(0.0), dark * smoothstep(shade, shade * 0.6, d) * alpha);
}`;

const even = v => Math.max(2, 2 * Math.round(v / 2));

// Every glyph of one cell size, drawn the first time it is seen.
class Atlas {
    constructor(gl, width) {
        this.gl = gl; this.w = width; this.h = width * 2;
        this.ink = new OffscreenCanvas(2 * this.w, this.h).getContext('2d', {willReadFrequently: true});
        this.make();
    }
    make() {
        const {gl, w, h} = this;
        const limit = Math.min(2048, gl.getParameter(gl.MAX_TEXTURE_SIZE));
        this.across = Math.max(1, Math.floor(limit / (2 * w)));
        const down = Math.max(1, Math.floor(limit / h));
        this.capacity = this.across * down;
        this.places = new Map();
        this.texture = texture(gl, gl.RGBA8, this.across * 2 * w, down * h);
    }
    // Place plus one, with the top bit set for a colour glyph; 0 for an empty cell; -1 when there is no room left.
    place(scalar, flags, text) {
        if (!(flags & 1) || (flags & 2) || scalar === 32) return 0;
        const columns = Math.max(1, (flags >> 8) & 255), key = text === undefined ? scalar * 4 + columns : `${columns}:${text}`;
        let at = this.places.get(key);
        if (at !== undefined) return at;
        if (this.places.size >= this.capacity) return -1;
        at = this.places.size + 1;
        const {gl, ink, w, h} = this, s = at - 1;
        ink.clearRect(0, 0, 2 * w, h);
        ink.fillStyle = '#ffffff';
        ink.globalAlpha = 1;
        if (text !== undefined || !paintGeometric(ink, scalar, 0, 0, w, h)) {
            ink.font = `${Math.round(h * 0.7)}px ${FONT}`;
            ink.textAlign = 'center';
            ink.textBaseline = 'middle';
            ink.fillText(text ?? String.fromCodePoint(scalar), (w * columns) / 2, h / 2 + h * 0.03);
        }
        const {data} = ink.getImageData(0, 0, 2 * w, h);
        let colour = false;
        for (let k = 0; k < data.length && !colour; k += 4)
            colour = data[k + 3] > 32 && (Math.abs(data[k] - data[k + 1]) > 24 || Math.abs(data[k + 1] - data[k + 2]) > 24);
        gl.activeTexture(gl.TEXTURE0);
        gl.bindTexture(gl.TEXTURE_2D, this.texture);
        gl.texSubImage2D(gl.TEXTURE_2D, 0, (s % this.across) * 2 * w, Math.floor(s / this.across) * h, 2 * w, h, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(data.buffer));
        if (colour) at = (at | 0x80000000) >>> 0;
        this.places.set(key, at);
        return at;
    }
}

function texture(gl, format, width, height, filter = gl.NEAREST) {
    const t = gl.createTexture();
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, t);
    for (const p of [gl.TEXTURE_MIN_FILTER, gl.TEXTURE_MAG_FILTER]) gl.texParameteri(gl.TEXTURE_2D, p, filter);
    for (const p of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T]) gl.texParameteri(gl.TEXTURE_2D, p, gl.CLAMP_TO_EDGE);
    gl.texStorage2D(gl.TEXTURE_2D, 1, format, width, height);
    return t;
}

// A grid of cells that stays on the GPU. `solid` cells (a program that flattens its own colours) are opaque.
export class CellLayer {
    constructor(owner, {solid = true} = {}) {
        this.owner = owner; this.solid = solid; this.columns = 0; this.rows = 0; this.width = 0;
        this.counts = {cells: 0, bytes: 0};          // since the last time somebody asked
        owner.grids.add(this);
    }
    // Device pixels a column; a row is twice that.
    setCell(width) {
        if (width === this.width) return;
        this.width = width;
        if (this.columns) this.replace();
    }
    size(columns, rows) {
        const {gl} = this.owner, n = columns * rows;
        if (this.texture) gl.deleteTexture(this.texture);
        this.columns = columns; this.rows = rows;
        this.data = new Uint32Array(n * 4); this.scalars = new Uint32Array(n); this.texts = new Map();
        this.used = new Uint8Array(rows); this.bands = [];
        this.texture = texture(gl, gl.RGBA32UI, columns, rows);
    }
    // change: what App.changes gives: the grid's size, runs of changed cells [row, first, after the last, ...], their
    // words one run after another, and the texts of those that are more than one scalar by their index in the grid.
    apply(change) {
        if (change.columns !== this.columns || change.rows !== this.rows) this.size(change.columns, change.rows);
        const {runs, words, texts} = change, {data, scalars} = this, atlas = this.owner.atlas(this.width);
        let from = 0, full = false;
        for (let r = 0; r < runs.length; r += 3) {
            const y = runs[r];
            for (let i = y * this.columns + runs[r + 1], end = y * this.columns + runs[r + 2]; i < end; i++, from += 4) {
                const flags = words[from + 3], k = i * 4;
                scalars[i] = words[from];
                let text;
                if (flags & 4) { text = texts.get(i); this.texts.set(i, text); } else if (this.texts.size) this.texts.delete(i);
                const at = atlas.place(words[from], flags, text);
                if (at < 0) full = true;
                data[k] = at < 0 ? 0 : at;
                data[k + 1] = words[from + 1] | (this.solid ? 0xff000000 : flags & 0xff000000);
                data[k + 2] = words[from + 2] | (this.solid ? 0xff000000 : (flags & 0x00ff0000) << 8);
                data[k + 3] = flags & 0xffff;
            }
            if (!this.solid) this.look(y);
        }
        this.counts.cells += from / 4;
        if (full) { this.owner.renew(this.width); return; }
        // Runs under one another go up together where that sends little that did not change.
        let box = null;
        const send = () => { if (box) this.upload(box.x0, box.y0, box.x1, box.y1); };
        for (let r = 0; r < runs.length; r += 3) {
            const y = runs[r], x0 = runs[r + 1], x1 = runs[r + 2];
            if (box && y === box.y1) {
                const a = Math.min(box.x0, x0), b = Math.max(box.x1, x1), sum = box.sum + x1 - x0;
                if ((b - a) * (y + 1 - box.y0) <= sum * 1.4 + 16) { box = {x0: a, x1: b, y0: box.y0, y1: y + 1, sum}; continue; }
            }
            send();
            box = {x0, x1, y0: y, y1: y + 1, sum: x1 - x0};
        }
        send();
    }
    // Which rows have anything in them, and the bands they make: only those are drawn of a grid that lies over something.
    look(y) {
        let any = 0;
        for (let k = y * this.columns * 4, end = k + this.columns * 4; k < end && !any; k += 4) any = this.data[k] || this.data[k + 2] >>> 24 ? 1 : 0;
        if (this.used[y] === any) return;
        this.used[y] = any;
        this.bands = [];
        for (let i = 0; i < this.rows; i++) if (this.used[i]) {
            const last = this.bands[this.bands.length - 1];
            if (last && last[1] === i) last[1] = i + 1; else this.bands.push([i, i + 1]);
        }
    }
    upload(x0, y0, x1, y1) {
        const {gl} = this.owner;
        gl.activeTexture(gl.TEXTURE0);
        gl.bindTexture(gl.TEXTURE_2D, this.texture);
        gl.pixelStorei(gl.UNPACK_ROW_LENGTH, this.columns);
        gl.texSubImage2D(gl.TEXTURE_2D, 0, x0, y0, x1 - x0, y1 - y0, gl.RGBA_INTEGER, gl.UNSIGNED_INT, this.data, (y0 * this.columns + x0) * 4);
        gl.pixelStorei(gl.UNPACK_ROW_LENGTH, 0);
        this.counts.bytes += (x1 - x0) * (y1 - y0) * 16;
    }
    // Every glyph placed again: the atlas was begun anew, the cell has another size, or the GPU was lost.
    replace() {
        const atlas = this.owner.atlas(this.width);
        for (let i = 0; i < this.scalars.length; i++) {
            const at = atlas.place(this.scalars[i], this.data[i * 4 + 3], this.texts.get(i));
            this.data[i * 4] = at < 0 ? 0 : at;       // more glyphs than an atlas holds: those that fit are shown
        }
        this.upload(0, 0, this.columns, this.rows);
    }
    remove() {
        if (this.texture) this.owner.gl.deleteTexture(this.texture);
        this.owner.grids.delete(this);
    }
}

export class LayerCanvas {
    // null where the browser has no WebGL2.
    static create(canvas) {
        const gl = canvas.getContext('webgl2', {alpha: false, antialias: false, depth: true, stencil: false, premultipliedAlpha: false,
                                                preserveDrawingBuffer: false, powerPreference: 'high-performance'});
        if (!gl || typeof OffscreenCanvas === 'undefined') return null;
        try { return new LayerCanvas(canvas, gl); } catch (error) { console.warn('nocturne: the page draws in cells only:', error); return null; }
    }

    constructor(canvas, gl) {
        this.canvas = canvas; this.gl = gl; this.grids = new Set(); this.parts = {}; this.calls = 0;
        this.setup();
        canvas.addEventListener('webglcontextlost', event => { event.preventDefault(); this.lost = true; });
        canvas.addEventListener('webglcontextrestored', () => {
            this.lost = false;
            this.setup();
            for (const grid of this.grids) if (grid.columns) { grid.texture = texture(this.gl, this.gl.RGBA32UI, grid.columns, grid.rows); grid.replace(); }
            const parts = this.parts;
            this.parts = {};
            for (const [part, numbers] of Object.entries(parts)) this.take(Number(part), numbers);
            this.onrestored?.();
        });
    }

    setup() {
        const gl = this.gl;
        const shader = (type, source) => {
            const s = gl.createShader(type);
            gl.shaderSource(s, source);
            gl.compileShader(s);
            return s;
        };
        // Compiled side by side where the browser can: asked about only when all have been handed over.
        const programs = Object.entries({
            cells: [QUAD, CELLS], haze: [HAZE_VERTEX, HAZE_FRAGMENT], stars: [STAR_VERTEX, STAR_FRAGMENT], strokes: [STROKE_VERTEX, STROKE_FRAGMENT],
            word: [QUAD, WORD_FRAGMENT], frame: [QUAD, FRAME_FRAGMENT],
        }).map(([name, [vertex, fragment]]) => {
            const program = gl.createProgram(), parts = [shader(gl.VERTEX_SHADER, vertex), shader(gl.FRAGMENT_SHADER, fragment)];
            for (const s of parts) gl.attachShader(program, s);
            gl.linkProgram(program);
            return {name, program, parts};
        });
        this.programs = {};
        for (const {name, program, parts} of programs) {
            if (!gl.getProgramParameter(program, gl.LINK_STATUS))
                throw new Error(`${name}: ${gl.getProgramInfoLog(program)} ${parts.map(s => gl.getShaderInfoLog(s)).join(' ')}`);
            const uniforms = {};
            for (let i = 0, n = gl.getProgramParameter(program, gl.ACTIVE_UNIFORMS); i < n; i++) {
                const {name: uniform} = gl.getActiveUniform(program, i);
                uniforms[uniform.replace('[0]', '')] = gl.getUniformLocation(program, uniform);
            }
            this.programs[name] = {program, u: uniforms};
        }
        this.atlases = new Map();
        this.empty = gl.createVertexArray();
        this.stars = this.instances([[0, 3], [1, 3], [2, 1]], STAR);
        this.strokes = this.instances([[0, 4], [1, 3]], STROKE);
        this.outline = null; this.table = null;
        gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
        gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
    }
    // A buffer of floats, so many to an instance.
    instances(attributes, stride) {
        const gl = this.gl, array = gl.createVertexArray(), buffer = gl.createBuffer();
        gl.bindVertexArray(array);
        gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
        let offset = 0;
        for (const [location, floats] of attributes) {
            gl.enableVertexAttribArray(location);
            gl.vertexAttribPointer(location, floats, gl.FLOAT, false, stride * 4, offset * 4);
            gl.vertexAttribDivisor(location, 1);
            offset += floats;
        }
        gl.bindVertexArray(null);
        return {array, buffer, stride, count: 0};
    }
    fill(instances, numbers) {
        const gl = this.gl;
        gl.bindBuffer(gl.ARRAY_BUFFER, instances.buffer);
        gl.bufferData(gl.ARRAY_BUFFER, numbers, gl.STATIC_DRAW);
        instances.count = Math.floor(numbers.length / instances.stride);
    }

    atlas(width) {
        let atlas = this.atlases.get(width);
        if (!atlas) { atlas = new Atlas(this.gl, width); this.atlases.set(width, atlas); }
        return atlas;
    }
    // The atlas of that cell size is full: begun anew with what its grids show now.
    renew(width) {
        const atlas = this.atlases.get(width);
        this.gl.deleteTexture(atlas.texture);
        atlas.make();
        for (const grid of this.grids) if (grid.width === width && grid.columns) grid.replace();
    }
    // Atlases of sizes no grid has any more.
    tidy() {
        const sizes = new Set([...this.grids].map(g => g.width));
        for (const [width, atlas] of this.atlases) if (!sizes.has(width)) { this.gl.deleteTexture(atlas.texture); this.atlases.delete(width); }
    }

    // A part's numbers, when they have changed.
    take(part, numbers) {
        const gl = this.gl;
        this.parts[part] = numbers;
        if (this.lost) return;
        if (part === PART.STARS) this.fill(this.stars, numbers);
        else if (part === PART.STROKES) { this.fill(this.strokes, numbers); this.outlined = null; }
        else if (part === PART.HAZE) {
            const [hues, levels] = numbers, pixels = new Uint8Array(hues * levels * 4);
            for (let h = 0; h < hues; h++) for (let l = 0; l < levels; l++) {
                const from = 2 + (h * levels + l) * 3, to = (l * hues + h) * 4;
                for (let c = 0; c < 3; c++) pixels[to + c] = Math.round(numbers[from + c] * 255);
                pixels[to + 3] = 255;
            }
            if (this.table) gl.deleteTexture(this.table);
            this.table = texture(gl, gl.RGBA8, hues, levels, gl.LINEAR);
            gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.REPEAT);
            gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, hues, levels, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
        }
    }

    resize(width, height) {
        if (this.canvas.width === width && this.canvas.height === height) return;
        this.canvas.width = width; this.canvas.height = height;
    }

    use(name) {
        const {program, u} = this.programs[name], gl = this.gl;
        gl.useProgram(program);
        gl.uniform2f(u.canvas, this.canvas.width, this.canvas.height);
        return u;
    }
    quad(u, x0, y0, x1, y1, depth) {
        const gl = this.gl;
        gl.uniform4f(u.rect, x0, y0, x1, y1);
        if (u.depth) gl.uniform1f(u.depth, depth);
        gl.bindVertexArray(this.empty);
        gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
        this.calls++;
    }

    cells(grid, x, y, {shown = 1, ground = [0, 0, 0], alpha = 1, depth = 0.2, bands = null} = {}) {
        const gl = this.gl, u = this.use('cells'), atlas = this.atlas(grid.width), w = grid.width, h = w * 2;
        gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, grid.texture); gl.uniform1i(u.cells, 0);
        gl.activeTexture(gl.TEXTURE1); gl.bindTexture(gl.TEXTURE_2D, atlas.texture); gl.uniform1i(u.atlas, 1);
        gl.uniform2f(u.origin, x, y);
        gl.uniform2f(u.cell, w, h);
        gl.uniform2i(u.grid, grid.columns, grid.rows);
        gl.uniform1i(u.across, atlas.across);
        gl.uniform1f(u.shown, shown);
        gl.uniform3fv(u.ground, ground);
        gl.uniform1f(u.alpha, alpha);
        for (const [from, to] of bands ?? [[0, grid.rows]]) this.quad(u, x, y + from * h, x + grid.columns * w, y + to * h, depth);
    }

    // The word's outline at this size (device pixels a cell): made when the strokes or the size change, and kept.
    makeOutline(unit, width, height, pen, letter) {
        const gl = this.gl, margin = Math.max(24, Math.round(unit * 4.5));
        const key = `${unit} ${width} ${height} ${pen}`;
        if (this.outlined === key) return;
        if (this.outline) { gl.deleteTexture(this.outline.texture); gl.deleteFramebuffer(this.outline.target); }
        const w = Math.ceil(width * unit) + 2 * margin, h = Math.ceil(height * unit) + 2 * margin;
        const colour = texture(gl, gl.RGBA8, w, h), depth = gl.createRenderbuffer(), target = gl.createFramebuffer();
        gl.bindRenderbuffer(gl.RENDERBUFFER, depth);
        gl.renderbufferStorage(gl.RENDERBUFFER, gl.DEPTH_COMPONENT24, w, h);
        gl.bindFramebuffer(gl.FRAMEBUFFER, target);
        gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, colour, 0);
        gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, depth);
        gl.viewport(0, 0, w, h);
        gl.clearColor(0, 0, 0, 0);
        gl.clearDepth(1);
        gl.depthMask(true);
        gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
        gl.enable(gl.DEPTH_TEST);
        gl.depthFunc(gl.LESS);
        gl.disable(gl.BLEND);
        const {program, u} = this.programs.strokes;
        gl.useProgram(program);
        gl.uniform2f(u.canvas, w, h);
        gl.uniform1f(u.unit, unit);
        gl.uniform1f(u.margin, margin);
        gl.uniform1f(u.halfPen, pen * unit / 2);
        gl.uniform2fv(u.letter, letter);
        gl.bindVertexArray(this.strokes.array);
        for (const timed of [0, 1]) {
            gl.colorMask(!timed, !timed, !!timed, !!timed);
            gl.uniform1i(u.timed, timed);
            gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, this.strokes.count);
            this.calls++;
            gl.clear(gl.DEPTH_BUFFER_BIT);
        }
        gl.colorMask(true, true, true, true);
        gl.bindFramebuffer(gl.FRAMEBUFFER, null);
        gl.deleteRenderbuffer(depth);
        this.outline = {texture: colour, target, margin, w, h};
        this.outlined = key;
    }

    // One picture. unit: device pixels a cell of the program's own grid, whose top left is at (x, y); text: that grid;
    // pixel: device pixels a CSS pixel; screens: [{grid, x, y, seen, shown, lift, sheen, ground}], already placed.
    draw({x, y, unit, pixel, text, screens, frame}) {
        if (this.lost) return;
        const gl = this.gl, {width, height} = this.canvas, {parts} = this;
        this.calls = 0;
        const word = parts[PART.WORD], sky = parts[PART.SKY];
        if (word && this.strokes.count) this.makeOutline(unit, word[2], word[3] * 2, word[6], [word[7], word[8]]);
        gl.viewport(0, 0, width, height);
        gl.enable(gl.DEPTH_TEST);
        gl.depthFunc(gl.LEQUAL);
        gl.depthMask(true);
        gl.disable(gl.BLEND);
        if (sky) gl.clearColor(sky[28], sky[29], sky[30], 1);
        gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);

        // The screens that hide what is behind them first: the sky is not drawn there.
        const solid = screens.filter(s => s.seen >= 1), faint = screens.filter(s => s.seen < 1 && s.seen > 0);
        for (const s of solid) this.cells(s.grid, s.x, s.y, {shown: s.shown, ground: s.ground});
        gl.depthMask(false);

        if (sky) {
            const u = this.use('haze'), down = Math.max(8, Math.min(160, Math.round(HAZE_ACROSS * height / width))), lights = parts[PART.LIGHTS] ?? [];
            const count = Math.min(MOST_LIGHTS, Math.floor(lights.length / LIGHT));
            gl.uniform2i(u.mesh, HAZE_ACROSS, down);
            gl.uniform4f(u.haze, sky[24], sky[25], sky[26], sky[27]);
            gl.uniform1f(u.time, sky[19]);
            gl.uniform3f(u.background, sky[28], sky[29], sky[30]);
            gl.uniform1i(u.hazy, sky[24] && this.table ? 1 : 0);
            gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, this.table); gl.uniform1i(u.table, 0);
            gl.uniform1i(u.lights, count);
            if (count) {
                const places = new Float32Array(count * 4), colours = new Float32Array(count * 3);
                for (let i = 0; i < count; i++) {
                    places.set([x + lights[i * LIGHT] * unit, y + lights[i * LIGHT + 1] * unit * 2, lights[i * LIGHT + 2] * unit, lights[i * LIGHT + 3]], i * 4);
                    colours.set(lights.subarray(i * LIGHT + 4, i * LIGHT + 7), i * 3);
                }
                gl.uniform4fv(u.light, places);
                gl.uniform3fv(u.lightColor, colours);
            }
            gl.bindVertexArray(this.empty);
            gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 2 * (HAZE_ACROSS + 1), down);
            this.calls++;
        }
        gl.enable(gl.BLEND);
        gl.blendFunc(gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
        if (sky && this.stars.count) {
            const u = this.use('stars');
            gl.uniformMatrix3fv(u.view, false, sky.subarray(0, 9));
            gl.uniform1f(u.tangent, sky[9]);
            gl.uniform1f(u.nearest, sky[10]);
            gl.uniform3f(u.drift, sky[11], sky[12], sky[13]);
            gl.uniform3f(u.streak, sky[14], sky[15], sky[16]);
            gl.uniform1f(u.reach, sky[17]);
            gl.uniform1f(u.longest, sky[18] * unit);
            gl.uniform1f(u.time, sky[19]);
            gl.uniform1f(u.energy, sky[20]);
            gl.uniform3f(u.twinkle, sky[21], sky[22], sky[23]);
            gl.uniform1f(u.pixel, pixel);
            gl.bindVertexArray(this.stars.array);
            gl.drawArraysInstanced(gl.TRIANGLE_STRIP, 0, 4, this.stars.count);
            this.calls++;
        }
        for (const s of solid) this.frame(s, frame, pixel);
        if (word && this.outline) {
            const u = this.use('word'), {margin, w, h} = this.outline;
            const left = Math.round(x + word[0] * unit) - margin, top = Math.round(y + word[1] * unit * 2) - margin;
            gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, this.outline.texture); gl.uniform1i(u.outline, 0);
            gl.uniform1f(u.pitch, Math.max(Math.round(2.5 * pixel), Math.round(word[6] * unit / 5)));
            gl.uniform1f(u.pen, word[4]);
            gl.uniform1f(u.sweep, word[5]);
            gl.uniform1f(u.margin, margin);
            gl.uniform1f(u.time, sky ? sky[19] : 0);
            gl.uniform1i(u.still, word[10] ? 1 : 0);
            gl.uniform1i(u.drawing, !word[10] && word[4] < word[7] * (word[9] - 1) + word[8] + 2 ? 1 : 0);
            gl.uniform3fv(u.first, word.subarray(11, 14));
            gl.uniform3fv(u.last, word.subarray(14, 17));
            gl.uniform3fv(u.bright, word.subarray(17, 20));
            this.quad(u, left, top, left + w, top + h, 0.5);
        }
        gl.disable(gl.DEPTH_TEST);
        for (const s of faint) {
            this.frame(s, frame, pixel);
            this.cells(s.grid, s.x, s.y, {shown: s.shown, ground: s.ground, alpha: s.seen});
        }
        if (text.columns) this.cells(text, x, y, {bands: text.bands});
    }
    frame(s, {line, far, bright}, pixel) {
        const gl = this.gl, u = this.use('frame'), shade = Math.round(54 * pixel), right = s.x + s.grid.columns * s.grid.width, bottom = s.y + s.grid.rows * s.grid.width * 2;
        gl.uniform4f(u.box, s.x, s.y, right, bottom);
        gl.uniform1f(u.thick, Math.max(1, Math.round(pixel)));
        gl.uniform1f(u.shade, shade);
        gl.uniform1f(u.alpha, s.seen);
        gl.uniform1f(u.lift, s.lift);
        gl.uniform1f(u.sheen, s.sheen);
        gl.uniform3fv(u.line, line);
        gl.uniform3fv(u.far, far);
        gl.uniform3fv(u.bright, bright);
        this.quad(u, s.x - shade, s.y - shade, right + shade, bottom + shade, 0.4);
    }
}

// A cell's width in device pixels for a width asked for in CSS pixels. Even, so that half a cell and a quarter of a row
// are whole pixels and braille and block glyphs come out evenly.
export const cellPixels = (css, pixel) => even(css * pixel);
