/* The prompt surface: a material's field and layout painted at whatever
 * size the node is given, with the input row a stock prompt placed on its
 * row. The node paints the field and everything laid out before the row;
 * the row is its child; a second child, above the row, paints what comes
 * after it (the closing label, the modal). */
#include "prompt_material_internal.h"

#include <nocturne/text.h>

#include "controls_internal.h"
#include "heap_internal.h"

#include <stdio.h>
#include <string.h>

typedef struct Surface {
    NtAllocator allocator;
    NtPromptSurfaceOptions options;  /* material.text and .captions point into text. */
    char *text;
    NtNodeId row, overlay;
    NtPaint ink;                     /* The ribbon row's per-character hue. */
    NtGlyph scratch;                 /* The glyph a dim rewrites. */
} Surface;

/* ---- layout ---- */

typedef enum ItemKind { TEXT, BAR, RULE, FRAME, SELECTED, GRAPH, WAVE, DIM, PANEL } ItemKind;
typedef enum InkKind { INK_FIXED, INK_HUE, INK_BAR, INK_BOX } InkKind;
typedef struct Item {
    ItemKind kind;
    int32_t x, y, w, h;
    NtByteView text;
    InkKind ink;
    uint32_t color;
    int32_t scrim;                   /* Thousandths of base under each glyph. */
    int32_t value, style;            /* Bars: value and style; selection: the hue's first index. */
    bool after;                      /* Painted above the input row. */
} Item;
enum { MAX_ITEMS = 40 };
typedef struct Plan {
    Item items[MAX_ITEMS];
    size_t count;
    bool has_row, ribbon;
    NtCellRect row;
    char number[16], value[16];
} Plan;

static void add(Plan *p, Item item)
{
    if (p->count < MAX_ITEMS) p->items[p->count++] = item;
}
/* A run of text at most as many cells as it has bytes; empty draws nothing. */
static void text_item(Plan *p, int32_t x, int32_t y, NtByteView text, InkKind ink, uint32_t color, int32_t scrim, bool after)
{
    if (text.count) add(p, (Item){.kind = TEXT, .x = x, .y = y, .w = text.count > 100000 ? 100000 : (int32_t)text.count, .h = 1,
                                  .text = text, .ink = ink, .color = color, .scrim = scrim, .after = after});
}
static void label(Plan *p, int32_t x, int32_t y, NtByteView text, uint32_t color, int32_t scrim, bool after)
{
    text_item(p, x, y, text, INK_FIXED, color, scrim, after);
}
#define CAPTION(m, k) ((m)->captions[NT_PROMPT_CAPTION_##k])
static void mark(Plan *p, const NtPromptMaterial *m, int32_t x, int32_t y, bool after)
{
    text_item(p, x, y, CAPTION(m, MARK), INK_HUE, 0, 0, after);
}
static void bar(Plan *p, int32_t x, int32_t y, int32_t w, int32_t value, int32_t style, bool after)
{
    if (w >= 1) add(p, (Item){.kind = BAR, .x = x, .y = y, .w = w, .h = 1, .ink = INK_BAR, .value = value, .style = style, .after = after});
}
static void box(Plan *p, int32_t x, int32_t y, int32_t w, int32_t h, bool after)
{
    add(p, (Item){.kind = FRAME, .x = x, .y = y, .w = w, .h = h, .ink = INK_BOX, .after = after});
}
static void field(Plan *p, ItemKind kind, int32_t x, int32_t y, int32_t w, int32_t h, int32_t value, bool after)
{
    add(p, (Item){.kind = kind, .x = x, .y = y, .w = w, .h = h, .value = value, .after = after});
}
static void row(Plan *p, int32_t left, int32_t y, int32_t right, int32_t w)
{
    const int32_t columns = w - left - right;
    p->has_row = true;
    p->row = (NtCellRect){{left, y}, {columns > 0 ? (uint32_t)columns : 0, 1}};
}

static int32_t focus_row(const NtPromptMaterial *m, int32_t h)
{
    return m->focus_row < 0 ? h / 2 : nt_pm_clamp(m->focus_row, 0, h > 0 ? h - 1 : 0);
}

static void plan_prompt(const NtPromptMaterial *m, int32_t w, int32_t h, Plan *p)
{
    const int32_t f = focus_row(m, h), x = w > 12 ? 5 : 0, scrim = m->text_scrim;
    const uint32_t fg = nt_pm_of(m->foreground), muted = nt_pm_mix(nt_pm_of(m->base), fg, 420);
    if (h > 8) {
        label(p, x, 2, CAPTION(m, TITLE), muted, scrim, false);
        label(p, x, h - 3, CAPTION(m, FOOTER), muted, scrim, false);
    }
    if (f > 3) label(p, x, f - 2, CAPTION(m, ABOVE), muted, scrim, false);
    if (f + 2 < h - 2) label(p, x, f + 2, CAPTION(m, BELOW), muted, scrim, false);
    mark(p, m, x, f, false);
    row(p, x + 2, f, 2, w);
}

static void plan_controls(const NtPromptMaterial *m, int32_t w, int32_t h, Plan *p)
{
    if (w < 64 || h < 26) { plan_prompt(m, w, h, p); return; }
    const uint32_t base = nt_pm_of(m->base), fg = nt_pm_of(m->foreground), muted = nt_pm_mix(base, fg, 520);
    const int32_t scrim = m->text_scrim, split = w / 3;
    box(p, 1, 1, w - 2, h - 2, false);
    label(p, 4, 1, CAPTION(m, HEADING), fg, scrim, false);
    label(p, 4, 4, CAPTION(m, COLLECTION), muted, scrim, false);
    for (int i = 0; i < 6; i++) {
        const int32_t yy = 6 + i * 2;
        if ((uint32_t)i == m->selection) {
            field(p, SELECTED, 3, yy, split - 1 - 3, 1, 3, false);
            mark(p, m, 3, yy, false);
        }
        label(p, 5, yy, m->captions[NT_PROMPT_CAPTION_MENU + i], (uint32_t)i == m->selection ? fg : muted, scrim, false);
    }
    if (h - 7 > 3) add(p, (Item){.kind = RULE, .x = split, .y = 3, .w = 1, .h = h - 10, .ink = INK_FIXED,
                                 .color = nt_pm_mix(base, fg, 160)});
    const int32_t rx = split + 3, rw = w - rx - 5;
    label(p, rx, 4, CAPTION(m, SIGNAL), muted, scrim, false);
    const int n = snprintf(p->number, sizeof p->number, "%d", nt_pm_clamp(m->value / 10, 0, 1000000));
    label(p, rx + rw - 4, 4, (NtByteView){p->number, (size_t)n}, fg, scrim, false);
    label(p, rx + rw - 1, 4, CAPTION(m, UNIT), muted, scrim, false);
    bar(p, rx, 6, rw, m->value, 0, false);
    label(p, rx, 9, CAPTION(m, RAIL), muted, scrim, false);
    bar(p, rx, 11, rw, 780, 1, false);
    if (h >= 27) {
        label(p, rx, 14, CAPTION(m, GRAPH), muted, scrim, false);
        if (rw >= 1 && h - 24 >= 1) field(p, GRAPH, rx, 16, rw, h - 24, 0, false);
    } else bar(p, rx, 14, rw, 450, 2, false);
    box(p, 3, h - 6, w - 6, 3, false);
    mark(p, m, 5, h - 5, false);
    row(p, 7, h - 5, 5, w);
    label(p, 4, h - 2, CAPTION(m, CLOSING), muted, scrim, true);
    if (m->modal) {
        field(p, DIM, 0, 0, w, h, 0, true);
        const int32_t mw = w > 64 ? 50 : w - 10, mh = 11, mx = (w - mw) / 2, my = (h - mh) / 2;
        field(p, PANEL, mx, my, mw, mh, 0, true);
        box(p, mx, my, mw, mh, true);
        label(p, mx + 3, my + 2, CAPTION(m, MODAL_TITLE), fg, scrim, true);
        label(p, mx + 3, my + 4, CAPTION(m, MODAL_LINE), muted, scrim, true);
        bar(p, mx + 3, my + 6, mw - 6, m->value, 2, true);
        text_item(p, mx + 3, my + 8, CAPTION(m, MODAL_BUTTONS), INK_HUE, 0, scrim, true);
    }
}

static void plan_ribbon(const NtPromptMaterial *m, int32_t w, int32_t h, Plan *p)
{
    const uint32_t muted = nt_pm_mix(nt_pm_of(m->base), nt_pm_of(m->foreground), 480);
    label(p, 4, 2, CAPTION(m, RIBBON_TITLE), muted, m->text_scrim, false);
    row(p, 2, h / 2, 2, w);
    p->ribbon = true;
    if (h > 12) {
        field(p, WAVE, 4, h - 12, w - 8, 12, 0, true);
        label(p, 4, h - 3, CAPTION(m, RIBBON_FOOTER), muted, m->text_scrim, true);
    }
}

static void plan_scope(const NtPromptMaterial *m, int32_t w, int32_t h, Plan *p)
{
    if (w < 8 || h < 8) return;
    const uint32_t muted = nt_pm_mix(nt_pm_of(m->base), nt_pm_of(m->foreground), 550);
    box(p, 1, 1, w - 2, h - 2, false);
    label(p, 4, 1, CAPTION(m, SCOPE_TITLE), muted, m->text_scrim, false);
    label(p, 4, 3, CAPTION(m, SCOPE_LINE), muted, m->text_scrim, false);
    field(p, GRAPH, 4, 6, w - 8, h - 13 > 0 ? h - 13 : 1, 0, false);
    bar(p, 4, h - 5, w - 8, m->value, 0, false);
    const NtByteView caption = CAPTION(m, SCOPE_VALUE);
    label(p, 4, h - 3, caption, muted, m->text_scrim, false);
    const int n = snprintf(p->value, sizeof p->value, "%d", nt_pm_clamp(m->value, 0, 1000000));
    const int32_t after = caption.count > 1000 ? 1000 : (int32_t)caption.count;
    text_item(p, 4 + after + 1, h - 3, (NtByteView){p->value, (size_t)n}, INK_HUE, 0, m->text_scrim, false);
}

static void plan(const NtPromptMaterial *m, NtCellSize size, Plan *p)
{
    memset(p, 0, sizeof *p);
    const int32_t w = size.columns > 100000 ? 100000 : (int32_t)size.columns;
    const int32_t h = size.rows > 100000 ? 100000 : (int32_t)size.rows;
    switch (m->layout) {
        case NT_PROMPT_LAYOUT_PROMPT: plan_prompt(m, w, h, p); break;
        case NT_PROMPT_LAYOUT_CONTROLS: plan_controls(m, w, h, p); break;
        case NT_PROMPT_LAYOUT_RIBBON: plan_ribbon(m, w, h, p); break;
        case NT_PROMPT_LAYOUT_SCOPE: plan_scope(m, w, h, p); break;
        default: break;
    }
}

static bool has_row(NtPromptMaterialLayout layout)
{
    return layout == NT_PROMPT_LAYOUT_PROMPT || layout == NT_PROMPT_LAYOUT_CONTROLS || layout == NT_PROMPT_LAYOUT_RIBBON;
}

/* ---- the layout's cell formulas ---- */

typedef struct ShadeContext {
    Surface *surface;
    NtCellSize area;
    const Item *item;
} ShadeContext;

/* The menu's lit row: its own hue mixed into the background, glyphs cleared. */
static NtResult selected_shade(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)keep;
    const ShadeContext *c = user;
    const NtPromptMaterial *m = &c->surface->options.material;
    uint32_t hue;
    const NtResult r = nt_pm_hue(m, nt_pm_ms(m, sample->now, sample->motion), c->item->value + sample->position.x, &hue);
    if (r != NT_RESULT_OK) return r;
    *out = nt_pm_cell(' ', nt_pm_of(sample->below.style.foreground), nt_pm_mix(nt_pm_of(sample->below.style.background), hue, 180));
    return NT_RESULT_OK;
}

/* The modal dims everything to 0.35 of itself over base. */
static NtResult dim_shade(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)keep;
    const ShadeContext *c = user;
    const uint32_t base = nt_pm_of(c->surface->options.material.base);
    NtGlyph *glyph = &c->surface->scratch;
    *glyph = sample->below.glyph.count ? nt_glyph_utf8(sample->below.glyph) : (NtGlyph){.utf8 = {0}, .length = 0};
    *out = nt_pm_cell(' ', nt_pm_mix(nt_pm_of(sample->below.style.foreground), base, 650),
                      nt_pm_mix(nt_pm_of(sample->below.style.background), base, 650));
    if (glyph->length) out->glyph = (NtByteView){glyph->utf8, glyph->length};
    return NT_RESULT_OK;
}

/* The modal's panel: the field beneath it, at 0.45 over base. */
static NtResult panel_shade(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)keep;
    const ShadeContext *c = user;
    const NtPromptMaterial *m = &c->surface->options.material;
    uint32_t color;
    const NtResult r = nt_pm_field(m, c->area, nt_pm_ms(m, sample->now, sample->motion), (c->item->x + sample->position.x) * 1024,
                                   (c->item->y + sample->position.y) * 1024, &color);
    if (r != NT_RESULT_OK) return r;
    *out = nt_pm_cell(' ', nt_pm_of(sample->below.style.foreground), nt_pm_mix(nt_pm_of(m->base), color, 450));
    return NT_RESULT_OK;
}

/* ---- painting the layout ---- */

static NtResult ink_of(const NtPromptMaterial *m, const Item *item, size_t index, uint64_t ms, uint32_t *out)
{
    uint32_t hue;
    NtResult r = NT_RESULT_OK;
    switch (item->ink) {
        case INK_HUE: return nt_pm_hue(m, ms, 0, out);
        case INK_BOX:
            r = nt_pm_hue(m, ms, (int64_t)index, &hue);
            *out = nt_pm_mix(nt_pm_of(m->base), hue, 550);
            return r;
        case INK_BAR: {
            const int32_t filled = item->w * 8 * nt_pm_clamp(item->value, 0, 1000) / 1000;
            r = nt_pm_hue(m, ms, (int64_t)index, &hue);
            *out = filled > (int32_t)index * 8 ? hue : nt_pm_mix(nt_pm_of(m->base), hue, item->style == 2 ? 200 : 180);
            return r;
        }
        default: *out = item->color; return NT_RESULT_OK;
    }
}

/* One cluster of a run at a cell of the item, as a mixed text layer draws it. */
static NtResult cell(NtPaintContext *paint, const NtPromptMaterial *m, const Item *item, int32_t x, int32_t y,
                     NtByteView glyph, size_t index, uint64_t ms, const NtMixOptions *mix)
{
    if (x >= item->w || y >= item->h) return NT_RESULT_OK;
    uint32_t ink;
    const NtResult r = ink_of(m, item, index, ms, &ink);
    if (r != NT_RESULT_OK) return r;
    const NtTint scrim = {.color = nt_pm_rgba(nt_pm_of(m->base)), .alpha = item->scrim / 1000.0};
    return nt_paint_mix_cell(paint, (NtCellPoint){item->x + x, item->y + y}, glyph, (NtTint){.color = nt_pm_rgba(ink), .alpha = 1},
                             scrim, mix);
}

static NtResult paint_item(Surface *s, NtPaintContext *paint, NtCellSize area, const Item *item)
{
    const NtPromptMaterial *m = &s->options.material;
    const NtMixOptions mix = nt_pm_mix_rules();
    const uint64_t ms = nt_pm_ms(m, nt_paint_time(paint), nt_paint_motion(paint));
    if (item->x < 0 || item->y < 0 || item->w <= 0 || item->h <= 0) return NT_RESULT_OK;
    NtResult r = NT_RESULT_OK;
    switch (item->kind) {
        case TEXT: {
            /* As a mixed text layer: a break starts the next row, a tab is a space. */
            const NtByteView text = item->text;
            NtGraphemeIterator it;
            r = nt_grapheme_iterator_init(&it, text);
            int32_t x = 0, y = 0;
            size_t index = 0;
            NtByteSpan span;
            bool more;
            while (r == NT_RESULT_OK && (r = nt_grapheme_iterator_next(&it, &span, &more)) == NT_RESULT_OK && more) {
                const NtByteView glyph = {text.data + span.begin, span.end - span.begin};
                if (glyph.data[0] == '\n' || (glyph.count == 2 && glyph.data[0] == '\r')) { x = 0; ++y; ++index; continue; }
                r = cell(paint, m, item, x, y, glyph.data[0] == '\t' ? (NtByteView){" ", 1} : glyph, index, ms, &mix);
                ++x;
                ++index;
            }
            return r;
        }
        case BAR: {
            static const uint32_t fraction[9] = {' ', 0x258f, 0x258e, 0x258d, 0x258c, 0x258b, 0x258a, 0x2589, 0x2588};
            const int32_t filled = item->w * 8 * nt_pm_clamp(item->value, 0, 1000) / 1000;
            for (int32_t i = 0; i < item->w && r == NT_RESULT_OK; ++i) {
                const int32_t amount = nt_pm_clamp(filled - i * 8, 0, 8);
                const uint32_t g = item->style == 1 ? (amount > 0 ? 0x2584 : 0x2500) :
                    item->style == 2 && !amount ? 0xb7 : fraction[amount];
                r = cell(paint, m, item, i, 0, nt_pm_glyph(g), (size_t)i, ms, &mix);
            }
            return r;
        }
        case RULE:
            /* A vertical run: each break counts as a cluster. */
            for (int32_t y = 0; y < item->h && r == NT_RESULT_OK; ++y)
                r = cell(paint, m, item, 0, y, nt_pm_glyph(0x2502), (size_t)y * 2, ms, &mix);
            return r;
        case FRAME: {
            if (item->w < 2 || item->h < 2) return NT_RESULT_OK;
            const NtBorderGlyphs g = nt_border_glyphs(m->border);
            const NtByteView h = {g.horizontal.utf8, g.horizontal.length}, v = {g.vertical.utf8, g.vertical.length},
                             tl = {g.top_left.utf8, g.top_left.length}, tr = {g.top_right.utf8, g.top_right.length},
                             bl = {g.bottom_left.utf8, g.bottom_left.length}, br = {g.bottom_right.utf8, g.bottom_right.length};
            const int32_t w = item->w, ht = item->h;
            for (int32_t i = 0; i < w && r == NT_RESULT_OK; ++i) {
                r = cell(paint, m, item, i, 0, i == 0 ? tl : i == w - 1 ? tr : h, (size_t)i, ms, &mix);
                if (r == NT_RESULT_OK)
                    r = cell(paint, m, item, i, ht - 1, i == 0 ? bl : i == w - 1 ? br : h, (size_t)(w + ht + i), ms, &mix);
            }
            for (int32_t i = 1; i + 1 < ht && r == NT_RESULT_OK; ++i) {
                r = cell(paint, m, item, 0, i, v, (size_t)i, ms, &mix);
                if (r == NT_RESULT_OK) r = cell(paint, m, item, w - 1, i, v, (size_t)(w + i), ms, &mix);
            }
            return r;
        }
        default: {
            ShadeContext c = {s, area, item};
            const NtCellRect region = {{item->x, item->y}, {(uint32_t)item->w, (uint32_t)item->h}};
            if (item->kind == GRAPH || item->kind == WAVE) {
                const NtPromptMaterialShadeHook hook = item->kind == GRAPH ? m->graph : m->wave;
                if (hook.shade) return nt_paint_shade(paint, region, hook.shade, hook.context);
                return nt_paint_shade(paint, region, item->kind == GRAPH ? nt_prompt_material_graph : nt_prompt_material_wave, (void *)m);
            }
            const NtCellShade shade = item->kind == SELECTED ? selected_shade : item->kind == DIM ? dim_shade : panel_shade;
            return nt_paint_shade(paint, region, shade, &c);
        }
    }
}

static NtResult paint_items(Surface *s, NtPaintContext *paint, NtCellSize size, bool after)
{
    Plan p;
    plan(&s->options.material, size, &p);
    NtResult r = NT_RESULT_OK;
    for (size_t i = 0; i < p.count && r == NT_RESULT_OK; i++)
        if (p.items[i].after == after) r = paint_item(s, paint, size, &p.items[i]);
    return r;
}

/* ---- the input row ---- */

static NtResult row_ink(void *user, NtPaintSample sample, double index, NtColor *out)
{
    const Surface *s = user;
    const NtPromptMaterial *m = &s->options.material;
    uint32_t hue;
    const NtResult r = nt_pm_hue(m, nt_pm_ms(m, sample.elapsed_us, sample.motion), (int64_t)index, &hue);
    if (r == NT_RESULT_OK) *out = nt_color_from_rgba(nt_pm_rgba(hue));
    return r;
}

/* The cursor glows in hue 0 over base on a 2.4 s sine. */
static NtResult row_caret(void *user, NtCaretState *caret)
{
    const Surface *s = user;
    const NtPromptMaterial *m = &s->options.material;
    const uint64_t ms = nt_pm_ms(m, caret->now, caret->motion);
    const int32_t glow = 650 + (nt_pm_sin((int64_t)(ms % 2400) * 1024 / 2400) + 1000) * 175 / 1000;
    uint32_t hue;
    const NtResult r = nt_pm_hue(m, ms, 0, &hue);
    if (r != NT_RESULT_OK) return r;
    caret->color = nt_pm_rgba(nt_pm_mix(nt_pm_of(m->base), hue, glow));
    if (m->cursor == NT_PROMPT_CURSOR_ORBIT && !m->motion) caret->glyph = nt_glyph_utf8(nt_pm_glyph(0x2801));
    return NT_RESULT_OK;
}

static NtResult row_options(Surface *s, NtPromptOptions *out)
{
    const NtPromptMaterial *m = &s->options.material;
    const bool ribbon = m->layout == NT_PROMPT_LAYOUT_RIBBON;
    NtPromptOptions o = nt_prompt_options_default();
    o.editor = s->options.editor;
    o.unit = NT_PROMPT_SCALAR;
    o.show = ribbon ? NT_PROMPT_SHOW_BEFORE_CARET_HEAD : NT_PROMPT_SHOW_BEFORE_CARET_TAIL;
    o.center = ribbon;
    o.text = (NtTint){.color = nt_pm_rgba(nt_pm_of(m->foreground)), .alpha = 1};
    o.text_scrim = ribbon ? (NtTint){.color = {0}, .alpha = 0} :
                            (NtTint){.color = nt_pm_rgba(nt_pm_of(m->base)), .alpha = m->text_scrim / 1000.0};
    o.text_mix = nt_pm_mix_rules();
    if (ribbon) {
        s->ink = (NtPaint){.kind = NT_PAINT_SAMPLER, .content.sampler = {.sample = row_ink, .user = s}, .opacity = 1};
        o.ink_paint = &s->ink;
        o.ink_index = 0;
        o.ink_index_step = 1;
    }
    static const char *const shapes[] = {"\xe2\x96\x8c", "\xe2\x96\x81", "\xe2\x94\x82", "\xe2\xa0\x81"};
    o.caret = (NtCaretOptions){.shape = NT_CARET_GLYPH, .glyph = nt_glyph_text(shapes[m->cursor]), .alpha = 1,
                               .style = row_caret, .user = s};
    if (m->cursor == NT_PROMPT_CURSOR_ORBIT)
        o.caret.frames = nt_glyph_pattern("\xe2\xa0\x81\xe2\xa0\x88\xe2\xa0\x90\xe2\xa0\xa0\xe2\xa2\x80\xe2\xa1\x80"
                                          "\xe2\xa0\x84\xe2\xa0\x82", 100000);
    o.selection = (NtTint){.color = nt_pm_rgba(0x43637fu), .alpha = .8};
    o.selection_above = true;
    o.keys = s->options.keys;
    o.repaint_us = 16000;
    o.effects = (NtInputEffectOptions){.enabled = true, .paste = NT_PASTE_EACH, .intensity = .65};
    if (s->options.row) {
        const NtResult r = s->options.row(s->options.row_user, &o);
        if (r != NT_RESULT_OK) return NT_RESULT_CALLBACK_FAILED;
    }
    *out = o;
    return NT_RESULT_OK;
}

/* ---- the components ---- */

static NtResult measure_fill(const void *state, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    (void)state;
    const size_t children = nt_measure_child_count(context);
    for (size_t i = 0; i < children; i++) {
        NtNodeId child;
        NtCellSize ignored;
        NtResult r = nt_measure_child_at(context, i, &child);
        if (r == NT_RESULT_OK) r = nt_measure_child(context, child, bounds, &ignored);
        if (r != NT_RESULT_OK) return r;
    }
    *out = (NtCellSize){bounds.columns.bounded ? bounds.columns.max : 0, bounds.rows.bounded ? bounds.rows.max : 0};
    return NT_RESULT_OK;
}

static NtResult layout_surface(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    const Surface *s = state;
    Plan p;
    plan(&s->options.material, assigned, &p);
    NtResult r = NT_RESULT_OK;
    if (s->row.tree)
        r = nt_layout_place(context, s->row, p.has_row ? p.row : (NtCellRect){{0, 0}, {0, 0}}, 0, NULL);
    if (r == NT_RESULT_OK) r = nt_layout_place(context, s->overlay, (NtCellRect){{0, 0}, assigned}, 1, NULL);
    return r;
}

static NtResult update_surface(void *state, NtUpdateInfo info, NtUpdateReply *reply)
{
    const Surface *s = state;
    if (!s->options.material.motion || info.motion != NT_MOTION_FULL) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    const NtTimeUs wait = 16000 - info.now % 16000;
    if (wait <= UINT64_MAX - info.now) reply->next = (NtDeadline){.scheduled = true, .at = info.now + wait};
    return NT_RESULT_OK;
}

static NtResult paint_surface(const void *state, NtPaintContext *paint, NtCellSize size)
{
    Surface *s = (Surface *)state;
    if (!size.columns || !size.rows) return NT_RESULT_OK;
    const NtResult r = nt_paint_shade(paint, (NtCellRect){{0, 0}, size}, nt_prompt_material_shade, &s->options.material);
    return r == NT_RESULT_OK ? paint_items(s, paint, size, false) : r;
}

static void dispose_surface(void *state)
{
    Surface *s = state;
    const NtAllocator allocator = s->allocator;
    if (s->text) nt_heap_free(&allocator, s->text);
    nt_heap_free(&allocator, s);
}

static const NtComponentOps surface_ops = {.measure = measure_fill, .layout = layout_surface, .update = update_surface,
                                           .paint = paint_surface, .event = NULL, .dispose = dispose_surface};

/* The overlay: what the layout paints above the input row. Its state is
 * the surface, which it is disposed with. */
static NtResult paint_overlay(const void *state, NtPaintContext *paint, NtCellSize size)
{
    if (!size.columns || !size.rows) return NT_RESULT_OK;
    return paint_items((Surface *)state, paint, size, true);
}
static const NtComponentOps overlay_ops = {.measure = measure_fill, .layout = nt_control_leaf, .update = NULL,
                                           .paint = paint_overlay, .event = NULL, .dispose = NULL};

static NtResult validate(const NtPromptSurfaceOptions *o)
{
    if (!o || !nt_prompt_material_valid(&o->material)) return NT_RESULT_INVALID_ARGUMENT;
    if (has_row(o->material.layout) && !o->editor) return NT_RESULT_INVALID_ARGUMENT;
    return NT_RESULT_OK;
}

/* Adopt options: the material copied with its text. */
static NtResult adopt(Surface *s, const NtPromptSurfaceOptions *o)
{
    const NtPromptMaterial *m = &o->material;
    size_t total = m->text.count;
    for (int i = 0; i < NT_PROMPT_MATERIAL_CAPTIONS; i++) total += m->captions[i].count;
    char *text = NULL;
    if (total) {
        text = nt_heap_alloc(&s->allocator, total);
        if (!text) return NT_RESULT_ALLOCATION_FAILED;
    }
    if (s->text) nt_heap_free(&s->allocator, s->text);
    s->text = text;
    s->options = *o;
    size_t at = 0;
    if (m->text.count) memcpy(text, m->text.data, m->text.count);
    s->options.material.text = (NtByteView){m->text.count ? text : NULL, m->text.count};
    at = m->text.count;
    for (int i = 0; i < NT_PROMPT_MATERIAL_CAPTIONS; i++) {
        const NtByteView c = m->captions[i];
        if (c.count) memcpy(text + at, c.data, c.count);
        s->options.material.captions[i] = (NtByteView){c.count ? text + at : NULL, c.count};
        at += c.count;
    }
    return NT_RESULT_OK;
}

static const NtMountOptions ROW_MOUNT = {.enabled = true, .focusable = true, .hit_testable = true};
static const NtMountOptions PLAIN = {.enabled = true, .focusable = false, .hit_testable = false};

NtResult nt_prompt_surface_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                                 const NtPromptSurfaceOptions *options, NtNodeId *out)
{
    NtResult r = nt_control_validate_mount(tree, parent, out);
    if (r != NT_RESULT_OK) return r;
    if ((r = validate(options)) != NT_RESULT_OK) return r;
    tree->busy = true;
    Surface *s = nt_heap_alloc(&tree->allocator, sizeof *s);
    tree->busy = false;
    if (!s) return NT_RESULT_ALLOCATION_FAILED;
    *s = (Surface){.allocator = tree->allocator};
    if ((r = adopt(s, options)) != NT_RESULT_OK) { dispose_surface(s); return r; }
    NtPromptOptions row;
    if (has_row(s->options.material.layout) && (r = row_options(s, &row)) != NT_RESULT_OK) { dispose_surface(s); return r; }
    NtNodeId node;
    if ((r = nt_tree_mount(tree, parent, &surface_ops, s, mount, &node)) != NT_RESULT_OK) { dispose_surface(s); return r; }
    r = nt_tree_mount(tree, node, &overlay_ops, s, PLAIN, &s->overlay);
    if (r == NT_RESULT_OK && has_row(s->options.material.layout)) r = nt_prompt_mount(tree, node, ROW_MOUNT, &row, &s->row);
    if (r != NT_RESULT_OK) { nt_tree_remove(tree, node); return r; }
    *out = node;
    return NT_RESULT_OK;
}

NtResult nt_prompt_surface_set(NtTree *tree, NtNodeId node, const NtPromptSurfaceOptions *options)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    void *state;
    NtResult r = nt_control_lookup(tree, node, &surface_ops, &state);
    if (r != NT_RESULT_OK) return r;
    if ((r = validate(options)) != NT_RESULT_OK) return r;
    Surface *s = state, previous = *s;
    char *old_text = s->text;
    s->text = NULL;   /* adopt frees nothing that a failure must keep. */
    if ((r = adopt(s, options)) != NT_RESULT_OK) { *s = previous; return r; }
    NtPromptOptions row;
    const bool wants = has_row(s->options.material.layout);
    if (wants) r = row_options(s, &row);
    if (r == NT_RESULT_OK && wants && s->row.tree) r = nt_prompt_set(tree, s->row, &row);
    else if (r == NT_RESULT_OK && wants) r = nt_prompt_mount(tree, node, ROW_MOUNT, &row, &s->row);
    else if (r == NT_RESULT_OK && s->row.tree && (r = nt_tree_remove(tree, s->row)) == NT_RESULT_OK) s->row = (NtNodeId){0};
    if (r != NT_RESULT_OK) {
        if (s->text) nt_heap_free(&s->allocator, s->text);
        const NtNodeId row_node = s->row;
        *s = previous;
        s->row = row_node;
        return r;
    }
    if (old_text) nt_heap_free(&s->allocator, old_text);
    nt_tree_dirty(tree, NT_INVALIDATE_LAYOUT);
    return NT_RESULT_OK;
}

NtResult nt_prompt_surface_row(const NtTree *tree, NtNodeId node, NtNodeId *row)
{
    if (!row) return NT_RESULT_INVALID_ARGUMENT;
    void *state;
    const NtResult r = nt_control_lookup(tree, node, &surface_ops, &state);
    if (r != NT_RESULT_OK) return r;
    *row = ((const Surface *)state)->row;
    return NT_RESULT_OK;
}
