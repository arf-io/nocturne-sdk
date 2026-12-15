#include "nk.h"

#include <nocturne/panel_transform.h>
#include <nocturne/scene.h>
#include <nocturne/text.h>

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const NtWidthPolicy width_policy = {NT_WIDTH_ONE, NT_WIDTH_TWO};

NkInk nk_ink(NtPaintContext *paint, NtCellSize assigned)
{
    const NtCellRect clip = nt_paint_clip(paint);
    NkInk ink = {.paint = paint, .now = nt_paint_time(paint), .still = nt_paint_motion(paint) == NT_MOTION_REDUCED};
    ink.t = (double)ink.now / 1e6;
    ink.x0 = clip.origin.x > 0 ? clip.origin.x : 0;
    ink.y0 = clip.origin.y > 0 ? clip.origin.y : 0;
    ink.x1 = (int)assigned.columns;
    ink.y1 = (int)assigned.rows;
    const int cx1 = clip.origin.x + (int)clip.size.columns, cy1 = clip.origin.y + (int)clip.size.rows;
    if (cx1 < ink.x1) ink.x1 = cx1;
    if (cy1 < ink.y1) ink.y1 = cy1;
    return ink;
}

NkInk nk_sub(const NkInk *ink, int x, int y, int w, int h)
{
    NkInk sub = *ink;
    sub.ox = ink->ox + x;
    sub.oy = ink->oy + y;
    sub.x0 = ink->x0 - x > 0 ? ink->x0 - x : 0;
    sub.y0 = ink->y0 - y > 0 ? ink->y0 - y : 0;
    sub.x1 = ink->x1 - x < w ? ink->x1 - x : w;
    sub.y1 = ink->y1 - y < h ? ink->y1 - y : h;
    return sub;
}

int nk_w(const NkInk *ink) { return ink->x1; }
int nk_h(const NkInk *ink) { return ink->y1; }

static bool inside(const NkInk *ink, int x, int y)
{
    return x >= ink->x0 && x < ink->x1 && y >= ink->y0 && y < ink->y1;
}

/* ---- what is laid over a cell ----------------------------------------- */

static uint8_t lerp8(uint8_t a, uint8_t b, double t) { return (uint8_t)((double)a + ((double)b - (double)a) * t + 0.5); }

/* The target over the colour. Where there is none (a cell the host draws under), the target itself, that thick. */
static NtRgba toward(NtRgba c, NtRgba target, double t)
{
    if (c.alpha != 255) {
        const double rest = c.alpha / 255.0 * (1.0 - t), alpha = t + rest;
        if (alpha <= 0.0) return c;
        NtRgba over = toward((NtRgba){c.red, c.green, c.blue, 255}, target, t / alpha);
        over.alpha = (uint8_t)(alpha * 255.0 + 0.5);
        return over;
    }
    return (NtRgba){lerp8(c.red, target.red, t), lerp8(c.green, target.green, t), lerp8(c.blue, target.blue, t), 255};
}

/* Blocks, braille, the corners U+25E2 and U+25E3, octants (U+1CD00 to 1CDE5), sextants and wedges (U+1FB00 to 1FB6F) carry colour the way a background does, so
 * they take the full pull. */
static bool is_fill_glyph(NtByteView glyph)
{
    const unsigned char *at = (const unsigned char *)glyph.data;
    if (glyph.count == 3) return at[0] == 0xe2 && ((at[1] == 0x96 && at[2] >= 0x80 && at[2] <= 0x9f) || (at[1] == 0x97 && (at[2] == 0xa2 || at[2] == 0xa3)) ||
                                                   (at[1] >= 0xa0 && at[1] <= 0xa3));
    return glyph.count == 4 && at[0] == 0xf0 && ((at[1] == 0x9c && at[2] >= 0xb4 && at[2] <= 0xb7) || (at[1] == 0x9f && at[2] >= 0xac && at[2] <= 0xad));
}

/* Where a shape has come to the colour it stands on, nothing is left to draw. */
static void let_go(NtShadeCell *cell)
{
    const NtRgba a = cell->style.foreground, b = cell->style.background;
    if (abs(a.red - b.red) < 2 && abs(a.green - b.green) < 2 && abs(a.blue - b.blue) < 2 && abs(a.alpha - b.alpha) < 2)
        cell->glyph = (NtByteView){" ", 1};
}

/* A fill that is seen through goes over the characters there as it does over the background. The SDK does that to what
 * is beneath a component, and everything here is of one. */
static NtResult cover(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    const NtRgba *color = context;
    (void)sample;
    if (!(*keep = out->glyph.count != 0)) return NT_RESULT_OK;
    out->style.foreground = toward(out->style.foreground, (NtRgba){color->red, color->green, color->blue, 255}, color->alpha / 255.0);
    if (is_fill_glyph(out->glyph)) let_go(out);
    return NT_RESULT_OK;
}

void nk_fill(const NkInk *ink, int x, int y, int w, int h, NtRgba color)
{
    if (!color.alpha) return;
    int x1 = x + w, y1 = y + h;
    if (x < ink->x0) x = ink->x0;
    if (y < ink->y0) y = ink->y0;
    if (x1 > ink->x1) x1 = ink->x1;
    if (y1 > ink->y1) y1 = ink->y1;
    if (x >= x1 || y >= y1) return;
    const NtCellRect at = {{x + ink->ox, y + ink->oy}, {(uint32_t)(x1 - x), (uint32_t)(y1 - y)}};
    (void)nt_paint_fill(ink->paint, at, color);
    if (color.alpha != 255) (void)nt_paint_shade(ink->paint, at, cover, &color);
}

static void put(const NkInk *ink, int x, int y, const char *bytes, size_t count, uint8_t columns, NtRgba fg, NtRgba bg)
{
    if (!inside(ink, x, y) || x + columns > ink->x1) return;
    (void)nt_paint_glyph(ink->paint, (NtCellPoint){x + ink->ox, y + ink->oy}, (NtByteView){bytes, count}, columns,
                         (NtCellStyle){fg, bg});
}

void nk_glyph(const NkInk *ink, int x, int y, const char *glyph, NtRgba fg, NtRgba bg)
{
    put(ink, x, y, glyph, strlen(glyph), 1, fg, bg);
}

static size_t utf8(uint32_t scalar, char out[4])
{
    if (scalar < 0x80) { out[0] = (char)scalar; return 1; }
    if (scalar < 0x800) { out[0] = (char)(0xc0 | scalar >> 6); out[1] = (char)(0x80 | (scalar & 0x3f)); return 2; }
    if (scalar < 0x10000) {
        out[0] = (char)(0xe0 | scalar >> 12); out[1] = (char)(0x80 | (scalar >> 6 & 0x3f));
        out[2] = (char)(0x80 | (scalar & 0x3f));
        return 3;
    }
    out[0] = (char)(0xf0 | scalar >> 18); out[1] = (char)(0x80 | (scalar >> 12 & 0x3f));
    out[2] = (char)(0x80 | (scalar >> 6 & 0x3f)); out[3] = (char)(0x80 | (scalar & 0x3f));
    return 4;
}

void nk_scalar(const NkInk *ink, int x, int y, uint32_t scalar, NtRgba fg, NtRgba bg)
{
    char bytes[4];
    const size_t count = utf8(scalar, bytes);
    put(ink, x, y, bytes, count, 1, fg, bg);
}

/* ---- type ------------------------------------------------------------ */

typedef struct Cluster { const char *bytes; size_t count; uint8_t columns; } Cluster;

static int clusters(const char *text, Cluster *out, int capacity, int *columns)
{
    NtGraphemeIterator it;
    int n = 0, total = 0;
    const NtByteView view = {text, strlen(text)};
    if (nt_grapheme_iterator_init(&it, view) != NT_RESULT_OK) { if (columns) *columns = 0; return 0; }
    for (;;) {
        NtByteSpan span;
        bool available = false;
        if (nt_grapheme_iterator_next(&it, &span, &available) != NT_RESULT_OK || !available) break;
        NtGlyphMetrics metrics = {0};
        const NtByteView glyph = {text + span.begin, span.end - span.begin};
        if (nt_glyph_measure(glyph, width_policy, &metrics) != NT_RESULT_OK || !metrics.columns) continue;
        if (n < capacity) out[n] = (Cluster){glyph.data, glyph.count, metrics.columns};
        ++n;
        total += metrics.columns;
    }
    if (columns) *columns = total;
    return n < capacity ? n : capacity;
}

int nk_measure(const char *text, int spacing)
{
    Cluster stack[512];
    int columns = 0;
    const int n = clusters(text, stack, 512, &columns);
    return n ? columns + spacing * (n - 1) : 0;
}

int nk_type(const NkInk *ink, int x, int y, const char *text, const NkType *type)
{
    Cluster list[512];
    int columns = 0;
    int n = clusters(text, list, 512, &columns);
    if (!n) return 0;
    const int spacing = type->spacing;
    int total = columns + spacing * (n - 1);
    int limit = type->max > 0 ? type->max : ink->x1 - x;
    bool cut = false;
    if (type->max > 0 && total > limit) {
        /* Keep what fits and end in an ellipsis. */
        int used = 0, kept = 0;
        while (kept < n && used + list[kept].columns + (kept ? spacing : 0) <= limit - 1) {
            used += list[kept].columns + (kept ? spacing : 0);
            ++kept;
        }
        n = kept;
        total = used + 1;
        cut = true;
    }
    int at = x;
    if (type->max > 0 && type->align == NK_CENTER) at = x + (limit - total) / 2;
    if (type->max > 0 && type->align == NK_RIGHT) at = x + limit - total;
    const int start = at;
    const int shown = type->reveal_on ? (int)(nk_clamp(type->reveal, 0.0, 1.0) * (double)n + 0.5) : n;
    for (int i = 0; i < n; ++i) {
        if (i >= shown) break;
        NtRgba fg = type->fg;
        if (type->gradient && total > 1) fg = nk_mix(type->fg, type->fg_to, (double)(at - start) / (double)(total - 1));
        if (type->reveal_on && i == shown - 1 && shown < n) fg = nk_mix(fg, nk_now()->bright, 0.7);
        put(ink, at, y, list[i].bytes, list[i].count, list[i].columns, fg, type->bg);
        at += list[i].columns + spacing;
    }
    if (cut && shown >= n) {
        NtRgba fg = type->gradient ? type->fg_to : type->fg;
        put(ink, start + total - 1, y, "\xe2\x80\xa6", 3, 1, fg, type->bg);
    }
    return total;
}

int nk_text(const NkInk *ink, int x, int y, const char *text, NtRgba fg)
{
    const NkType type = {.fg = fg};
    return nk_type(ink, x, y, text, &type);
}

int nk_textf(const NkInk *ink, int x, int y, NtRgba fg, const char *format, ...)
{
    char buffer[512];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    return nk_text(ink, x, y, buffer, fg);
}

int nk_spaced(const NkInk *ink, int x, int y, const char *text, NtRgba fg)
{
    const NkType type = {.fg = fg, .spacing = 1};
    return nk_type(ink, x, y, text, &type);
}

/* ---- frames ---------------------------------------------------------- */

void nk_frame(const NkInk *ink, int x, int y, int w, int h, const NkFrame *frame)
{
    if (w < 2 || h < 2) return;
    static const char *const round[6] = {"\xe2\x95\xad", "\xe2\x95\xae", "\xe2\x95\xb0", "\xe2\x95\xaf", "\xe2\x94\x80", "\xe2\x94\x82"};
    static const char *const square[6] = {"\xe2\x94\x8c", "\xe2\x94\x90", "\xe2\x94\x94", "\xe2\x94\x98", "\xe2\x94\x80", "\xe2\x94\x82"};
    static const char *const heavy[6] = {"\xe2\x94\x8f", "\xe2\x94\x93", "\xe2\x94\x97", "\xe2\x94\x9b", "\xe2\x94\x81", "\xe2\x94\x83"};
    const char *const *set = frame->heavy ? heavy : frame->square ? square : round;
    /* Perimeter length in visual units: a row is about two columns tall. */
    const double perimeter = 2.0 * ((double)(w - 1) + 2.0 * (double)(h - 1));
    const double sheen_width = frame->sheen_width > 0.0 ? frame->sheen_width : 0.12;
    const NtRgba none = {0, 0, 0, 0};
    for (int j = 0; j < h; ++j) {
        for (int i = 0; i < w; ++i) {
            const bool top = j == 0, bottom = j == h - 1, left = i == 0, right = i == w - 1;
            if (!top && !bottom && !left && !right) { i = w - 2; continue; }
            const char *glyph = top && left ? set[0] : top && right ? set[1] : bottom && left ? set[2] :
                                bottom && right ? set[3] : (top || bottom) ? set[4] : set[5];
            NtRgba color = nk_mix(frame->line, frame->line_to.alpha ? frame->line_to : frame->line,
                                  ((double)i + 2.0 * (double)j) / ((double)(w - 1) + 2.0 * (double)(h - 1)));
            if (frame->sheen.alpha) {
                /* Clockwise distance from the top-left corner. */
                double d;
                if (top) d = (double)i;
                else if (right) d = (double)(w - 1) + 2.0 * (double)j;
                else if (bottom) d = (double)(w - 1) + 2.0 * (double)(h - 1) + (double)(w - 1 - i);
                else d = 2.0 * (double)(w - 1) + 2.0 * (double)(h - 1) + 2.0 * (double)(h - 1 - j);
                double delta = fabs(d / perimeter - (frame->sheen_at - floor(frame->sheen_at)));
                if (delta > 0.5) delta = 1.0 - delta;
                if (delta < sheen_width) {
                    const double k = nk_smooth(1.0 - delta / sheen_width) * (double)frame->sheen.alpha / 255.0;
                    NtRgba lit = frame->sheen;
                    lit.alpha = 255;
                    color = nk_mix(color, lit, k);
                }
            }
            nk_glyph(ink, x + i, y + j, glyph, color, none);
        }
    }
}

/* ---- glass and glow -------------------------------------------------- */

typedef struct Glass { NtRgba tint; double veil; } Glass;

static NtResult glass_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    const Glass *glass = context;
    (void)sample; (void)keep;
    out->style.background = toward(out->style.background, glass->tint, glass->veil);
    if (out->glyph.count) {
        out->style.foreground = toward(out->style.foreground, glass->tint, glass->veil);
        if (is_fill_glyph(out->glyph)) let_go(out);
    }
    return NT_RESULT_OK;
}

static bool clip_rect(const NkInk *ink, int *x, int *y, int *w, int *h)
{
    int x1 = *x + *w, y1 = *y + *h;
    if (*x < ink->x0) *x = ink->x0;
    if (*y < ink->y0) *y = ink->y0;
    if (x1 > ink->x1) x1 = ink->x1;
    if (y1 > ink->y1) y1 = ink->y1;
    *w = x1 - *x;
    *h = y1 - *y;
    return *w > 0 && *h > 0;
}

void nk_glass(const NkInk *ink, int x, int y, int w, int h, NtRgba tint, double veil)
{
    if (!clip_rect(ink, &x, &y, &w, &h)) return;
    Glass glass = {tint, nk_clamp(veil, 0.0, 1.0)};
    (void)nt_paint_shade(ink->paint, (NtCellRect){{x + ink->ox, y + ink->oy}, {(uint32_t)w, (uint32_t)h}}, glass_shade, &glass);
}

typedef struct Glow { double cx, cy, radius, strength; NtRgba color; } Glow;

static NtResult glow_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    const Glow *glow = context;
    const double dx = (double)sample->position.x + 0.5 - glow->cx;
    const double dy = ((double)sample->position.y + 0.5 - glow->cy) * 2.0;
    const double d = sqrt(dx * dx + dy * dy) / glow->radius;
    if (d >= 1.0) { *keep = false; return NT_RESULT_OK; }
    const double k = (1.0 - d) * (1.0 - d) * glow->strength;
    out->style.background = toward(out->style.background, glow->color, k);
    if (out->glyph.count) {
        const bool fill = is_fill_glyph(out->glyph);
        out->style.foreground = toward(out->style.foreground, glow->color, fill ? k : k * 0.5);
        if (fill) let_go(out);
    }
    return NT_RESULT_OK;
}

void nk_glow(const NkInk *ink, double cx, double cy, double radius, NtRgba color, double strength)
{
    if (radius <= 0.0 || strength <= 0.0) return;
    int x = (int)floor(cx - radius), y = (int)floor(cy - radius / 2.0);
    int w = (int)ceil(radius * 2.0) + 1, h = (int)ceil(radius) + 1;
    if (!clip_rect(ink, &x, &y, &w, &h)) return;
    Glow glow = {cx - (double)x, cy - (double)y, radius, strength, color};
    (void)nt_paint_shade(ink->paint, (NtCellRect){{x + ink->ox, y + ink->oy}, {(uint32_t)w, (uint32_t)h}}, glow_shade, &glow);
}

void nk_bar(const NkInk *ink, int x, int y, int w, double value, NtRgba fill, NtRgba track)
{
    static const char *const eighths[9] = {" ", "\xe2\x96\x8f", "\xe2\x96\x8e", "\xe2\x96\x8d", "\xe2\x96\x8c",
                                            "\xe2\x96\x8b", "\xe2\x96\x8a", "\xe2\x96\x89", "\xe2\x96\x88"};
    const int units = (int)(nk_clamp(value, 0.0, 1.0) * (double)w * 8.0 + 0.5);
    for (int i = 0; i < w; ++i) {
        int part = units - i * 8;
        if (part > 8) part = 8;
        if (part < 0) part = 0;
        nk_glyph(ink, x + i, y, eighths[part], fill, track);
    }
}

/* ---- braille --------------------------------------------------------- */

bool nk_dots_init(NkDots *dots, int w, int h)
{
    if (dots->bits && dots->w == w && dots->h == h) { nk_dots_clear(dots); return true; }
    nk_dots_free(dots);
    if (w <= 0 || h <= 0) return false;
    const size_t n = (size_t)w * (size_t)h;
    dots->bits = calloc(n, 1);
    dots->weight = calloc(n, 1);
    dots->color = calloc(n, sizeof *dots->color);
    if (!dots->bits || !dots->weight || !dots->color) { nk_dots_free(dots); return false; }
    dots->w = w;
    dots->h = h;
    return true;
}

void nk_dots_free(NkDots *dots)
{
    free(dots->bits);
    free(dots->weight);
    free(dots->color);
    memset(dots, 0, sizeof *dots);
}

void nk_dots_clear(NkDots *dots)
{
    if (!dots->bits) return;
    const size_t n = (size_t)dots->w * (size_t)dots->h;
    memset(dots->bits, 0, n);
    memset(dots->weight, 0, n);
}

void nk_dot(NkDots *dots, int px, int py, NtRgba color)
{
    if (px < 0 || py < 0 || px >= dots->w * 2 || py >= dots->h * 4) return;
    static const uint8_t bit[4][2] = {{0x01, 0x08}, {0x02, 0x10}, {0x04, 0x20}, {0x40, 0x80}};
    const size_t at = (size_t)(py / 4) * (size_t)dots->w + (size_t)(px / 2);
    dots->bits[at] |= bit[py % 4][px % 2];
    /* The cell takes the running average of the colours of its dots. */
    const uint8_t n = dots->weight[at];
    if (!n) dots->color[at] = color;
    else {
        NtRgba *c = &dots->color[at];
        c->red = (uint8_t)((c->red * n + color.red) / (n + 1));
        c->green = (uint8_t)((c->green * n + color.green) / (n + 1));
        c->blue = (uint8_t)((c->blue * n + color.blue) / (n + 1));
        c->alpha = (uint8_t)((c->alpha * n + color.alpha) / (n + 1));
    }
    if (n < 250) dots->weight[at] = (uint8_t)(n + 1);
}

void nk_dots_line(NkDots *dots, double x0, double y0, double x1, double y1, NtRgba color)
{
    const double dx = x1 - x0, dy = y1 - y0;
    int steps = (int)ceil(fabs(dx) > fabs(dy) ? fabs(dx) : fabs(dy));
    if (steps < 1) steps = 1;
    if (steps > 4096) steps = 4096;
    for (int i = 0; i <= steps; ++i) {
        const double t = (double)i / (double)steps;
        nk_dot(dots, (int)floor(x0 + dx * t + 0.5), (int)floor(y0 + dy * t + 0.5), color);
    }
}

void nk_dots_draw(const NkDots *dots, const NkInk *ink, int x, int y)
{
    const NtRgba none = {0, 0, 0, 0};
    for (int j = 0; j < dots->h; ++j)
        for (int i = 0; i < dots->w; ++i) {
            const size_t at = (size_t)j * (size_t)dots->w + (size_t)i;
            if (dots->bits[at]) nk_scalar(ink, x + i, y + j, 0x2800u + dots->bits[at], dots->color[at], none);
        }
}

/* ---- hits ------------------------------------------------------------ */

void nk_hits_clear(NkHits *hits) { hits->count = 0; }

void nk_hits_add(NkHits *hits, const NkInk *ink, int x, int y, int w, int h, int id, int data)
{
    if (hits->count >= (int)(sizeof hits->items / sizeof hits->items[0])) return;
    hits->items[hits->count++] = (NkHit){x + ink->ox, y + ink->oy, w, h, id, data};
}

const NkHit *nk_hits_at(const NkHits *hits, int x, int y)
{
    for (int i = hits->count - 1; i >= 0; --i) {
        const NkHit *hit = &hits->items[i];
        if (x >= hit->x && x < hit->x + hit->w && y >= hit->y && y < hit->y + hit->h) return hit;
    }
    return NULL;
}

/* ---- frames inside frames -------------------------------------------- */

static unsigned long scene_renders, scene_kept;

unsigned long nk_scene_renders(bool kept) { return kept ? scene_kept : scene_renders; }

NtResult nk_scene_render(struct NtScene *scene, NtCellSize size, const NtFrame **frame)
{
    NtTree *tree = scene ? nt_scene_tree(scene) : NULL;
    const NtFrame *before = tree ? nt_tree_frame(tree) : NULL;
    /* With nothing pending the scene would keep its frame: paint it anyway. A pending change is painted by the
     * render itself, so either way the scene is painted once. */
    if (tree && nk_app_every_frame() && nt_tree_pending(tree) == NT_INVALIDATE_NONE) {
        const NtResult result = nt_tree_publish(tree, size);
        if (result != NT_RESULT_OK) return result;
    }
    const bool pending = tree && nt_tree_pending(tree) != NT_INVALIDATE_NONE;
    const NtResult result = nt_scene_render(scene, size, frame);
    /* A scene painted whole comes back in the frame before its last one. One of which some nodes were painted comes
     * back in the same frame, as a kept one does, but something was pending. */
    if (result == NT_RESULT_OK && frame) {
        __atomic_fetch_add(&scene_renders, 1, __ATOMIC_RELAXED);   /* the Gallery renders on two threads */
        if (*frame == before && !pending) __atomic_fetch_add(&scene_kept, 1, __ATOMIC_RELAXED);
    }
    return result;
}

void nk_clear(const NkInk *ink, int x, int y, int w, int h, NtRgba color)
{
    if (!clip_rect(ink, &x, &y, &w, &h)) return;
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) (void)nt_paint_erase_glyph(ink->paint, (NtCellPoint){x + i + ink->ox, y + j + ink->oy});
    (void)nt_paint_fill(ink->paint, (NtCellRect){{x + ink->ox, y + ink->oy}, {(uint32_t)w, (uint32_t)h}}, color);
}

void nk_blit(const NkInk *ink, int x, int y, int w, int h, const NtFrame *source, double opacity)
{
    if (!source || w <= 0 || h <= 0 || opacity <= 0.0) return;
    const NtCellSize size = nt_frame_size(source);
    if ((uint32_t)w > size.columns) w = (int)size.columns;
    if ((uint32_t)h > size.rows) h = (int)size.rows;
    /* The viewport is the fixed clip; keep it inside this ink's clip. */
    int vx = x, vy = y, vw = w, vh = h;
    if (!clip_rect(ink, &vx, &vy, &vw, &vh)) return;
    const NtPanelLayer layer = {
        .source = source,
        .region = {{vx - x, vy - y}, {(uint32_t)vw, (uint32_t)vh}},
        .viewport = {{vx + ink->ox, vy + ink->oy}, {(uint32_t)vw, (uint32_t)vh}},
        .pose = {.scale = {1.0, 1.0}, .opacity = opacity > 1.0 ? 1.0 : opacity},
    };
    (void)nt_paint_project_panels(ink->paint, &layer, 1);
}

static unsigned popcount8(unsigned v) { unsigned n = 0; for (; v; v &= v - 1) ++n; return n; }

/* How much of the top and bottom half of a cell a glyph inks, roughly. */
static void glyph_cover(NtByteView glyph, double *top, double *bottom)
{
    *top = *bottom = 0.0;
    if (!glyph.count) return;
    size_t offset = 0;
    uint32_t scalar = 0;
    if (nt_utf8_decode(glyph, &offset, &scalar) != NT_RESULT_OK || scalar <= 0x20) return;
    if (scalar >= 0x2800 && scalar <= 0x28ff) {
        const unsigned bits = scalar - 0x2800;
        *top = popcount8(bits & 0x1b) / 4.0 * 0.62;
        *bottom = popcount8(bits & 0xe4) / 4.0 * 0.62;
    } else if (scalar == 0x2588) *top = *bottom = 1.0;
    else if (scalar == 0x2580) *top = 1.0;
    else if (scalar >= 0x2581 && scalar <= 0x2587) {
        const double n = (double)(scalar - 0x2580);
        *bottom = n >= 4 ? 1.0 : n / 4.0;
        *top = n > 4 ? (n - 4.0) / 4.0 : 0.0;
    } else if (scalar >= 0x2589 && scalar <= 0x258f) *top = *bottom = (double)(0x2590 - scalar) / 8.0;
    else if (scalar == 0x2590) *top = *bottom = 0.5;
    else if (scalar >= 0x2591 && scalar <= 0x2593) *top = *bottom = 0.25 * (double)(scalar - 0x2590);
    else if (scalar >= 0x2500 && scalar <= 0x257f) *top = *bottom = 0.16;
    else if (scalar >= 0x2596 && scalar <= 0x259f) *top = *bottom = 0.5;
    else *top = *bottom = scalar < 0x80 ? 0.24 : 0.30;
}

void nk_thumb(const NkInk *ink, int x, int y, int w, int h, const NtFrame *source, NtRgba fade_to, double fade)
{
    if (!source || w <= 0 || h <= 0) return;
    const NtCellSize size = nt_frame_size(source);
    const int sw = (int)size.columns, sh = (int)size.rows;
    if (sw <= 0 || sh <= 0) return;
    static uint8_t *halves;                 /* sw * sh * 2 half-cells, RGB */
    static size_t capacity;
    const size_t need = (size_t)sw * (size_t)sh * 6;
    if (need > capacity) {
        uint8_t *grown = realloc(halves, need);
        if (!grown) return;
        halves = grown;
        capacity = need;
    }
    for (int sy = 0; sy < sh; ++sy)
        for (int sx = 0; sx < sw; ++sx) {
            NtCellView cell;
            NtCellBackground background = {0};
            uint8_t *out = halves + ((size_t)sy * (size_t)sw + (size_t)sx) * 6;
            if (nt_frame_cell(source, (NtCellPoint){sx, sy}, &cell) != NT_RESULT_OK) { memset(out, 0, 6); continue; }
            (void)nt_frame_background(source, (NtCellPoint){sx, sy}, &background);
            const NtRgba bg = nk_flatten(fade_to, background.color);
            double top, bottom;
            glyph_cover(cell.style.foreground.alpha ? cell.glyph : (NtByteView){0}, &top, &bottom);
            const NtRgba fg = nk_flatten(bg, cell.style.foreground);
            out[0] = lerp8(bg.red, fg.red, top); out[1] = lerp8(bg.green, fg.green, top); out[2] = lerp8(bg.blue, fg.blue, top);
            out[3] = lerp8(bg.red, fg.red, bottom); out[4] = lerp8(bg.green, fg.green, bottom); out[5] = lerp8(bg.blue, fg.blue, bottom);
        }
    const int rows2 = sh * 2;
    for (int j = 0; j < h; ++j) {
        if (y + j < ink->y0 || y + j >= ink->y1) continue;
        for (int i = 0; i < w; ++i) {
            if (x + i < ink->x0 || x + i >= ink->x1) continue;
            int sx0 = i * sw / w, sx1 = (i + 1) * sw / w;
            if (sx1 <= sx0) sx1 = sx0 + 1;
            NtRgba pair[2];
            for (int half = 0; half < 2; ++half) {
                int r0 = (2 * j + half) * rows2 / (2 * h), r1 = (2 * j + half + 1) * rows2 / (2 * h);
                if (r1 <= r0) r1 = r0 + 1;
                unsigned sum[3] = {0, 0, 0}, count = 0;
                for (int r = r0; r < r1 && r < rows2; ++r)
                    for (int sx = sx0; sx < sx1 && sx < sw; ++sx) {
                        const uint8_t *in = halves + ((size_t)(r / 2) * (size_t)sw + (size_t)sx) * 6 + (size_t)(r % 2) * 3;
                        sum[0] += in[0]; sum[1] += in[1]; sum[2] += in[2];
                        ++count;
                    }
                if (!count) count = 1;
                const NtRgba c = {(uint8_t)(sum[0] / count), (uint8_t)(sum[1] / count), (uint8_t)(sum[2] / count), 255};
                pair[half] = fade > 0.0 ? toward(c, fade_to, fade > 1.0 ? 1.0 : fade) : c;
            }
            put(ink, x + i, y + j, "\xe2\x96\x80", 3, 1, pair[0], pair[1]);
        }
    }
}

/* ---- source text ----------------------------------------------------- */

static bool word_char(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (c >= '0' && c <= '9'); }

static bool is_keyword(const char *word, size_t n)
{
    static const char *const words[] = {"static", "const", "void", "if", "else", "for", "while", "return", "double", "int", "char",
        "fn", "let", "mut", "pub", "use", "impl", "struct", "def", "import", "from", "func", "var", "package", "type",
        "function", "export", "class", "async", "await", "bool", "true", "false", "in", "range", "self", "as"};
    for (size_t i = 0; i < sizeof words / sizeof words[0]; ++i)
        if (strlen(words[i]) == n && !strncmp(words[i], word, n)) return true;
    return false;
}

void nk_code(const NkInk *ink, int x, int y, const char *line, size_t n, int max)
{
    const NkStory *s = nk_now();
    char cell[2] = {0, 0};
    int col = 0;
    bool comment = false, string = false;
    char quote = 0;
    for (size_t i = 0; i < n && col < max; ++i) {
        const char c = line[i];
        if (!string && !comment && ((c == '/' && i + 1 < n && line[i + 1] == '/') || c == '#')) comment = true;
        NtRgba color = s->text;
        if (comment) color = s->dim;
        else if (string) { color = s->d; if (c == quote) string = false; }
        else if (c == '"' || c == '\'') { string = true; quote = c; color = s->d; }
        else if (c >= '0' && c <= '9') color = s->c;
        else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_') {
            size_t e = i;
            while (e < n && word_char(line[e])) ++e;
            const bool keyword = is_keyword(line + i, e - i);
            const bool call = e < n && line[e] == '(';
            const NtRgba word = keyword ? s->b : call ? s->c : s->text;
            for (; i < e && col < max; ++i, ++col) { cell[0] = line[i]; nk_text(ink, x + col, y, cell, word); }
            --i;
            continue;
        } else if (strchr("{}()[];,.", c)) color = s->dim;
        if (c == '\t') { col += 4 - col % 4; continue; }
        if ((unsigned char)c >= 0x20 && (unsigned char)c < 0x7f) { cell[0] = c; nk_text(ink, x + col, y, cell, color); }
        ++col;
    }
}

