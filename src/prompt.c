#include <nocturne/modal_edit.h>
#include <nocturne/prompt.h>

#include "controls_internal.h"
#include "editor_internal.h"

#include <math.h>
#include <string.h>
#include "nt_math.h"

enum { EFFECT_DEFAULT_LIMIT = 64 };

typedef struct Prompt {
    NtAllocator allocator;
    NtNodeId node;
    NtPromptOptions options;
    NtEditorKeyMap keys;
    NtEditorBinding *bindings;
    char *strings;             /* Owned copies of label text. */
    size_t strings_bytes;
    NtInputEffect *queue;      /* Ring of undrained records. */
    size_t queue_capacity, queue_first, queue_count;
    uint64_t serial;
    NtControlPress press;
} Prompt;

NT_DECLARE_ALIGNMENT(Prompt);
NT_DECLARE_ALIGNMENT(NtInputEffect);
NT_DECLARE_ALIGNMENT(NtEditorBinding);

static const NtWidthPolicy width_policy = {.ambiguous=NT_WIDTH_ONE,.emoji=NT_WIDTH_TWO};

/* One document cluster placed on the prompt's text grid. */
typedef struct Placed {
    NtByteSpan source;
    int64_t x, y;              /* Grid column and row before scrolling. */
    uint8_t columns;
    bool hard_break, control;
} Placed;
NT_DECLARE_ALIGNMENT(Placed);

typedef struct Layout {
    Placed *clusters;
    size_t count, capacity, caret_cluster;
    int64_t caret_x, caret_y, offset, top, shift, end_x, end_y;
    uint32_t columns, visible, wrapped, gutter, prefix;
    int64_t text_x, text_y;    /* Node-local origin of the text grid. */
} Layout;

static uint32_t mark_width(const NtMark *mark) { return nt_mark_columns(mark); }

static uint32_t digits(size_t value)
{
    uint32_t n = 1;
    while (value >= 10) { value /= 10; ++n; }
    return n;
}

static uint32_t gutter_columns(const NtPromptOptions *o, const NtText *text)
{
    if (!o->gutter.enabled) return 0;
    const NtByteView bytes = nt_text_bytes(text);
    size_t lines = 1;
    for (size_t i = 0; i < bytes.count; ++i) lines += bytes.data[i] == '\n';
    const uint32_t width = digits(lines) + 1;
    return width < o->gutter.min_columns ? o->gutter.min_columns : width;
}

static void release_layout(const Prompt *p, Layout *layout)
{
    if (layout->clusters)
        nt_release(&p->allocator,layout->clusters,layout->capacity*sizeof(Placed),
                   NT_ALIGNMENT(Placed));
    layout->clusters = NULL;
}

/* Place every cluster for an assigned size. Marquee clusters advance one
 * row; growing clusters wrap before any cluster that would pass the text
 * width and after every hard break. The caret keeps the last column of a
 * marquee and the visible rows of a growing prompt. */
static NtResult lay_out(const Prompt *p, NtCellSize size, Layout *out)
{
    const NtPromptOptions *o = &p->options;
    const NtText *text = nt_editor_text(o->editor);
    const NtByteView bytes = nt_text_bytes(text);
    const size_t count = nt_text_cluster_count(text);
    *out = (Layout){0};
    out->clusters = nt_allocate(&p->allocator,(count ? count : 1)*sizeof(Placed),NT_ALIGNMENT(Placed));
    if (!out->clusters) return NT_RESULT_ALLOCATION_FAILED;
    out->capacity = count ? count : 1;
    out->gutter = gutter_columns(o,text);
    out->prefix = mark_width(&o->prefix);
    const int64_t used = (int64_t)o->insets.left + o->insets.right + out->gutter + out->prefix;
    out->columns = (int64_t)size.columns > used + 1 ? (uint32_t)(size.columns - used) : 1;
    out->text_x = (int64_t)o->insets.left + out->gutter + out->prefix;
    out->text_y = o->insets.top;
    const size_t caret = nt_editor_selection(o->editor).active.offset;
    out->caret_cluster = count;
    const bool grow = o->flow != NT_PROMPT_MARQUEE, words = o->flow == NT_PROMPT_GROW_WORDS;
    int64_t x = 0, y = 0;
    size_t units = 0;
    /* Word wrapping: the first cluster of the row, the first cluster of the word being placed, and whether the
     * last cluster was a space. A row that must break moves the word to the next row if a space precedes it. */
    size_t row_first = 0, word_first = 0;
    bool after_space = true;
    for (size_t i = 0; i < count; ++i) {
        NtTextCluster cluster;
        NtResult result = nt_text_cluster(text,i,&cluster);
        if (result != NT_RESULT_OK) return result;
        const NtByteView glyph = {bytes.data + cluster.source.begin,cluster.source.end - cluster.source.begin};
        NtGlyphMetrics metrics;
        result = nt_glyph_measure(glyph,width_policy,&metrics);
        if (result != NT_RESULT_OK) return result;
        /* Scalar units split the cluster: one column per scalar. */
        size_t at = cluster.source.begin;
        do {
            size_t next = cluster.source.end;
            if (o->unit == NT_PROMPT_SCALAR) {
                uint32_t scalar;
                next = at;
                result = nt_utf8_decode(bytes,&next,&scalar);
                if (result != NT_RESULT_OK) return result;
            }
            if (units == out->capacity) {
                Placed *grown = nt_allocate(&p->allocator,2*out->capacity*sizeof(Placed),NT_ALIGNMENT(Placed));
                if (!grown) return NT_RESULT_ALLOCATION_FAILED;
                memcpy(grown,out->clusters,out->capacity*sizeof(Placed));
                nt_release(&p->allocator,out->clusters,out->capacity*sizeof(Placed),NT_ALIGNMENT(Placed));
                out->clusters = grown;
                out->capacity *= 2;
            }
            Placed *c = &out->clusters[units];
            c->source = (NtByteSpan){at,next};
            c->hard_break = metrics.presentation == NT_GLYPH_LINE_BREAK;
            c->control = metrics.presentation == NT_GLYPH_TAB || metrics.presentation == NT_GLYPH_INVISIBLE ||
                (o->unit == NT_PROMPT_SCALAR && (unsigned char)bytes.data[at] < 0x20 && !c->hard_break);
            c->columns = o->unit == NT_PROMPT_SCALAR ? 1 : metrics.columns ? metrics.columns : 1;
            const bool space = next - at == 1 && bytes.data[at] == ' ';
            if (words) {
                if (!space && !c->hard_break && after_space) word_first = units;
                if (x && x + c->columns > out->columns && !space && !c->hard_break) {
                    if (word_first > row_first) {
                        /* Break after the spaces before this word: the word moves down with what it holds so far. */
                        const int64_t shift = word_first < units ? out->clusters[word_first].x : x;
                        for (size_t k = word_first; k < units; ++k) { out->clusters[k].x -= shift; out->clusters[k].y = y + 1; }
                        x -= shift;
                        ++y;
                        row_first = word_first;
                    }
                    if (x && x + c->columns > out->columns) { ++y; x = 0; row_first = word_first = units; }
                }
            } else if (grow && x && x + c->columns > out->columns) { ++y; x = 0; }
            if (out->caret_cluster == count && at >= caret) out->caret_cluster = units;
            c->x = x;
            c->y = y;
            if (grow && c->hard_break) { ++y; x = 0; row_first = word_first = units + 1; after_space = true; }
            else { x += c->columns; after_space = space; }
            ++units;
            at = next;
        } while (at < cluster.source.end);
    }
    const size_t total = units;
    if (out->caret_cluster == count) out->caret_cluster = total;
    bool wrapped_end = false;
    if (grow && x >= out->columns) { ++y; x = 0; wrapped_end = true; }
    out->count = total;
    out->end_x = x;
    out->end_y = y;
    out->caret_x = out->caret_cluster < total ? out->clusters[out->caret_cluster].x : x;
    out->caret_y = out->caret_cluster < total ? out->clusters[out->caret_cluster].y : y;
    if (grow && out->caret_cluster < total && out->caret_x &&
        out->caret_x + out->clusters[out->caret_cluster].columns > out->columns) {
        out->caret_x = 0;
        ++out->caret_y;
    }
    out->wrapped = (uint32_t)(y + 1);
    if (o->flow == NT_PROMPT_MARQUEE) {
        out->visible = 1;
        if (o->show == NT_PROMPT_SHOW_ALL)
            out->offset = out->caret_x - (int64_t)out->columns + 1 > 0 ? out->caret_x - out->columns + 1 : 0;
        else if (o->show == NT_PROMPT_SHOW_BEFORE_CARET_TAIL)
            out->offset = out->caret_x - (int64_t)out->columns > 0 ? out->caret_x - out->columns : 0;
        else if (out->caret_x > out->columns)
            out->caret_x = out->columns;
        if (o->center) {
            const int64_t shown = o->show == NT_PROMPT_SHOW_ALL ?
                (x < out->columns ? x : out->columns) : out->caret_x - out->offset;
            out->shift = ((int64_t)out->columns - shown) / 2;
        }
    } else {
        uint64_t rows = (uint64_t)out->wrapped - (o->size_by_text_rows && wrapped_end) + o->extra_rows;
        const uint32_t low = o->min_rows ? o->min_rows : 1, high = o->max_rows ? o->max_rows : UINT32_MAX;
        rows = rows < low ? low : rows > high ? high : rows;
        out->visible = (uint32_t)(rows ? rows : 1);
        const int64_t window = (int64_t)out->visible + o->overhang_rows;
        out->top = out->caret_y - window + 1 > 0 ? out->caret_y - window + 1 : 0;
    }
    return NT_RESULT_OK;
}

/* Node-local cell of a placed grid position. */
static void grid_cell(const Layout *l, int64_t x, int64_t y, int64_t *cx, int64_t *cy)
{
    *cx = l->text_x + l->shift + x - l->offset;
    *cy = l->text_y + y - l->top;
}

static bool in_window(const Layout *l, int64_t x, int64_t y, uint8_t columns)
{
    return y >= l->top && y < l->top + (int64_t)l->visible && x >= l->offset &&
           x + columns <= l->offset + (int64_t)l->columns;
}

static NtResult measure_prompt(const void *value, NtMeasureContext *context, NtConstraints bounds,
                               NtCellSize *out)
{
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    const Prompt *p = value;
    const uint32_t columns = bounds.columns.bounded ? bounds.columns.max : 80;
    Layout layout;
    const NtResult result = lay_out(p,(NtCellSize){columns,1},&layout);
    const uint32_t rows = p->options.insets.top + layout.visible + p->options.insets.bottom;
    release_layout(p,&layout);
    if (result != NT_RESULT_OK) return result;
    *out = nt_control_fit((NtCellSize){columns,rows},bounds);
    return NT_RESULT_OK;
}

static NtByteView glyph_view(const NtGlyph *glyph, const char *fallback)
{
    return glyph->length ? (NtByteView){glyph->utf8,glyph->length} : (NtByteView){fallback,strlen(fallback)};
}

static NtResult paint_run(NtPaintContext *paint, NtByteView text, int64_t x, int64_t y, uint32_t limit,
                          NtTint ink, const NtMixOptions *mix)
{
    if (ink.alpha <= 0 || y < 0 || y > INT32_MAX) return NT_RESULT_OK;
    NtGraphemeIterator it;
    NtResult result = nt_grapheme_iterator_init(&it,text);
    uint32_t drawn = 0;
    for (; result == NT_RESULT_OK && (!limit || drawn < limit); ++drawn, ++x) {
        NtByteSpan span;
        bool more;
        result = nt_grapheme_iterator_next(&it,&span,&more);
        if (result != NT_RESULT_OK || !more) break;
        if (x < 0 || x > INT32_MAX) continue;
        result = nt_paint_mix_glyph(paint,(NtCellPoint){(int32_t)x,(int32_t)y},
                                    (NtByteView){text.data + span.begin,span.end - span.begin},ink.color,ink.alpha,mix);
    }
    return result;
}

static NtResult paint_labels(const Prompt *p, NtPaintContext *paint, NtCellSize size, bool above)
{
    for (size_t i = 0; i < p->options.label_count; ++i) {
        const NtPromptLabel *label = &p->options.labels[i];
        if (label->above != above) continue;
        const bool right = label->anchor == NT_PROMPT_TOP_RIGHT || label->anchor == NT_PROMPT_BOTTOM_RIGHT;
        const bool bottom = label->anchor == NT_PROMPT_BOTTOM_LEFT || label->anchor == NT_PROMPT_BOTTOM_RIGHT;
        const int64_t x = right ? (int64_t)size.columns - label->offset.x : label->offset.x;
        const int64_t y = bottom ? (int64_t)size.rows - label->offset.y : label->offset.y;
        const uint32_t room = x < (int64_t)size.columns ? (uint32_t)((int64_t)size.columns - (x > 0 ? x : 0)) : 0;
        const uint32_t limit = label->max_columns && label->max_columns < room ? label->max_columns : room;
        if (!limit) continue;
        NtByteView text = label->text;
        const NtModalEditor *modal = p->options.modal;
        if (modal && label->source == NT_PROMPT_LABEL_MODE) {
            text = nt_modal_editor_mode_record(modal,nt_modal_editor_mode(modal))->label;
        } else if (modal && label->source == NT_PROMPT_LABEL_STATUS) {
            if (nt_modal_editor_mode_record(modal,nt_modal_editor_mode(modal))->command_line) text = nt_modal_editor_command_line(modal);
            else if (nt_modal_editor_message(modal).count) text = nt_modal_editor_message(modal);
        }
        const NtResult result = paint_run(paint,text,x,y,limit,label->ink,&p->options.text_mix);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static NtResult paint_border(const Prompt *p, NtPaintContext *paint, NtCellSize size)
{
    const NtPromptOptions *o = &p->options;
    if (!o->framed || size.columns < 1 || size.rows < 1 || o->border_ink.alpha <= 0) return NT_RESULT_OK;
    const NtBorderGlyphs stock = nt_border_glyphs(NT_BORDER_SQUARE);
    const NtByteView h = glyph_view(o->border.horizontal.length ? &o->border.horizontal : &stock.horizontal,"-");
    const NtByteView v = glyph_view(o->border.vertical.length ? &o->border.vertical : &stock.vertical,"|");
    const NtByteView corners[4] = {
        glyph_view(o->border.top_left.length ? &o->border.top_left : &stock.top_left,"+"),
        glyph_view(o->border.top_right.length ? &o->border.top_right : &stock.top_right,"+"),
        glyph_view(o->border.bottom_left.length ? &o->border.bottom_left : &stock.bottom_left,"+"),
        glyph_view(o->border.bottom_right.length ? &o->border.bottom_right : &stock.bottom_right,"+")};
    const int32_t right = (int32_t)size.columns - 1, bottom = (int32_t)size.rows - 1;
    const NtRgba c = o->border_ink.color;
    const double a = o->border_ink.alpha;
    NtResult r = NT_RESULT_OK;
    for (int32_t x = 1; x < right && r == NT_RESULT_OK; ++x) {
        r = nt_paint_mix_glyph(paint,(NtCellPoint){x,0},h,c,a,NULL);
        if (r == NT_RESULT_OK && bottom > 0) r = nt_paint_mix_glyph(paint,(NtCellPoint){x,bottom},h,c,a,NULL);
    }
    for (int32_t y = 1; y < bottom && r == NT_RESULT_OK; ++y) {
        r = nt_paint_mix_glyph(paint,(NtCellPoint){0,y},v,c,a,NULL);
        if (r == NT_RESULT_OK && right > 0) r = nt_paint_mix_glyph(paint,(NtCellPoint){right,y},v,c,a,NULL);
    }
    if (r == NT_RESULT_OK) r = nt_paint_mix_glyph(paint,(NtCellPoint){0,0},corners[0],c,a,NULL);
    if (r == NT_RESULT_OK && right > 0) r = nt_paint_mix_glyph(paint,(NtCellPoint){right,0},corners[1],c,a,NULL);
    if (r == NT_RESULT_OK && bottom > 0) {
        r = nt_paint_mix_glyph(paint,(NtCellPoint){0,bottom},corners[2],c,a,NULL);
        if (r == NT_RESULT_OK && right > 0) r = nt_paint_mix_glyph(paint,(NtCellPoint){right,bottom},corners[3],c,a,NULL);
    }
    return r;
}

/* One sample of a prompt paint at a cell. */
static NtResult paint_at(const Prompt *p, const NtPaint *paint, int64_t x, int64_t y, double index, NtTimeUs now,
                         NtMotionPolicy motion, NtRgba *out)
{
    const NtPaintSample sample = {.x = (double)p->options.paint_origin.x + (double)x, .y = (double)p->options.paint_origin.y + (double)y,
                                  .elapsed_us = now, .motion = motion};
    return nt_paint_sample_index_rgba(paint,sample,index,(NtRgbaConversion){0},out);
}

static NtRgba ink_at(const Prompt *p, size_t cluster, int64_t x, int64_t y, NtTimeUs now, NtMotionPolicy motion, NtResult *result)
{
    NtRgba color = p->options.text.color;
    if (p->options.ink) *result = p->options.ink(p->options.ink_user,cluster,now,&color);
    else if (p->options.ink_paint)
        *result = paint_at(p,p->options.ink_paint,x,y,p->options.ink_index + p->options.ink_index_step * (double)cluster,now,motion,&color);
    return color;
}

static NtRgba solid(NtRgba color)
{
    color.alpha = 255;
    return color;
}

/* The fill paint and the stars, cell by cell, beneath everything else. */
static NtResult paint_material(const Prompt *p, NtPaintContext *paint, NtCellSize size, int64_t caret_row)
{
    const NtPromptOptions *o = &p->options;
    const NtTimeUs now = nt_paint_time(paint);
    const NtMotionPolicy motion = nt_paint_motion(paint);
    const NtTimeUs shown = motion == NT_MOTION_FULL ? now : 0;
    for (uint32_t y = 0; y < size.rows; ++y)
        for (uint32_t x = 0; x < size.columns; ++x) {
            const NtCellRect cell = {{(int32_t)x,(int32_t)y},{1,1}};
            NtResult result = NT_RESULT_OK;
            if (o->fill_paint) {
                NtRgba color;
                /* With bands, the caret's row is y = 0 of the paint, so a
                 * paint's focus on row 0 follows the caret. */
                const double index = o->fill_index_rows ? fabs((double)y - (double)caret_row) : 0;
                result = paint_at(p,o->fill_paint,x,o->fill_index_rows ? (int64_t)y - caret_row : (int64_t)y,index,now,motion,&color);
                const double alpha = (o->fill.alpha > 0 ? o->fill.alpha : 1) * color.alpha / 255.0;
                if (result == NT_RESULT_OK && alpha > 0) result = nt_paint_mix_fill(paint,cell,solid(color),alpha,&o->fill_mix);
            }
            if (result == NT_RESULT_OK && o->stars) {
                bool visible;
                uint32_t scalar;
                NtRgba color;
                double alpha;
                result = nt_cell_stars_sample(o->stars,shown,o->paint_origin.x + (int32_t)x,o->paint_origin.y + (int32_t)y,
                                              &visible,&scalar,&color,&alpha);
                if (result == NT_RESULT_OK && visible) {
                    char utf8[4];
                    size_t n = 0;
                    if (scalar < 0x80) utf8[n++] = (char)scalar;
                    else if (scalar < 0x800) { utf8[n++] = (char)(0xc0 | scalar >> 6); utf8[n++] = (char)(0x80 | (scalar & 63)); }
                    else if (scalar < 0x10000) { utf8[n++] = (char)(0xe0 | scalar >> 12); utf8[n++] = (char)(0x80 | (scalar >> 6 & 63)); utf8[n++] = (char)(0x80 | (scalar & 63)); }
                    else { utf8[n++] = (char)(0xf0 | scalar >> 18); utf8[n++] = (char)(0x80 | (scalar >> 12 & 63)); utf8[n++] = (char)(0x80 | (scalar >> 6 & 63)); utf8[n++] = (char)(0x80 | (scalar & 63)); }
                    result = nt_paint_mix_glyph(paint,cell.origin,(NtByteView){utf8,n},solid(color),alpha * color.alpha / 255.0,&o->text_mix);
                }
            }
            if (result != NT_RESULT_OK) return result;
        }
    return NT_RESULT_OK;
}

static NtResult hue_turn(NtRgba color, double turns, NtRgba *out)
{
    NtColor lab;
    NtResult r = nt_color_convert(nt_color_from_rgba(color),NT_COLOR_OKLAB,NT_GAMUT_CLIP,&lab);
    if (r != NT_RESULT_OK) return r;
    const double angle = turns * 2 * 3.14159265358979323846, a = lab.channel[1], b = lab.channel[2];
    lab.channel[1] = a * nt_cos(angle) - b * nt_sin(angle);
    lab.channel[2] = a * nt_sin(angle) + b * nt_cos(angle);
    r = nt_color_to_rgba(lab,NT_GAMUT_REDUCE_CHROMA,out);
    out->alpha = color.alpha;
    return r;
}

static NtResult paint_caret(const Prompt *p, NtPaintContext *paint, const Layout *l, NtCellSize size)
{
    const NtCaretOptions *c = &p->options.caret;
    if (p->options.modal) {
        const NtModalMode *mode = nt_modal_editor_mode_record(p->options.modal,nt_modal_editor_mode(p->options.modal));
        if (mode->own_caret) c = &mode->caret;
    }
    int64_t x, y;
    grid_cell(l,l->caret_x,l->caret_y,&x,&y);
    if (x < 0 || y < 0 || x >= size.columns || y >= size.rows || l->caret_y >= l->top + (int64_t)l->visible)
        return NT_RESULT_OK;
    const NtTimeUs now = nt_paint_time(paint);
    const NtMotionPolicy motion = nt_paint_motion(paint);
    const bool full = motion == NT_MOTION_FULL;
    NtCaretState state = {.now=now,.motion=motion,.cell={(int32_t)x,(int32_t)y},.under={0},.visible=true,.shape=c->shape,.glyph=c->glyph,.color=c->color,
                          .alpha=c->alpha ? c->alpha : 1,.tint_alpha=c->tint_alpha ? c->tint_alpha : .25};
    if (l->caret_cluster < l->count && !l->clusters[l->caret_cluster].hard_break &&
        !l->clusters[l->caret_cluster].control) {
        const Placed *under = &l->clusters[l->caret_cluster];
        state.under = (NtByteView){nt_text_bytes(nt_editor_text(p->options.editor)).data + under->source.begin,
                                   under->source.end - under->source.begin};
    }
    if (!state.glyph.length) state.glyph = nt_glyph_text("\xe2\x96\x8f");
    if (c->frames.count) {
        const uint64_t step = c->frames.step_us ? c->frames.step_us : 1;
        state.glyph = c->frames.glyphs[full ? (now / step) % c->frames.count : 0];
    }
    if (!state.color.alpha) state.color = nt_control_style_default().engaged.background;
    if (full && c->ink == NT_CARET_INK_PULSE && c->ink_period_us) {
        const double phase = (double)(now % c->ink_period_us) / c->ink_period_us;
        state.color = nt_rgba_mix(c->color,c->secondary,.5 - .5 * nt_cos(phase * 2 * 3.14159265358979323846),NULL);
    } else if (full && c->ink == NT_CARET_INK_CYCLE && c->ink_period_us) {
        const NtResult r = hue_turn(c->color,(double)(now % c->ink_period_us) / c->ink_period_us,&state.color);
        if (r != NT_RESULT_OK) return r;
    }
    if (full && c->blink_us && (double)(now % c->blink_us) >= c->blink_us * c->duty) state.visible = false;
    if (c->style) {
        const NtResult r = c->style(c->user,&state);
        if (r != NT_RESULT_OK) return r;
    }
    if (!state.visible && c->erase_hidden)
        return nt_paint_mix_glyph(paint,state.cell,(NtByteView){" ",1},state.color,1,&p->options.text_mix);
    if (!state.visible || state.shape == NT_CARET_HIDDEN) return NT_RESULT_OK;
    NtCaretShape shape = state.shape;
    if (shape == NT_CARET_GLYPH_ON_SPACE)
        shape = !state.under.count || nt_glyph_ink(state.under).decorative ? NT_CARET_GLYPH : NT_CARET_TINT;
    if (shape == NT_CARET_TINT) {
        NtMixOptions mix = p->options.fill_mix;
        mix.ink = NT_MIX_INK_TINTED;
        mix.erase = NT_MIX_ERASE_NONE;
        return nt_paint_mix_fill(paint,(NtCellRect){state.cell,{1,1}},state.color,state.tint_alpha,&mix);
    }
    return nt_paint_mix_glyph(paint,state.cell,glyph_view(&state.glyph," "),state.color,state.alpha,&p->options.text_mix);
}

static NtResult paint_prompt(const void *value, NtPaintContext *paint, NtCellSize size)
{
    const Prompt *p = value;
    const NtPromptOptions *o = &p->options;
    if (!size.columns || !size.rows) return NT_RESULT_OK;
    NtResult result = NT_RESULT_OK;
    Layout l;
    if (o->fill_paint || o->stars) {
        /* The caret's row is the focus row of a banded fill. */
        int64_t caret_row = 0;
        if (o->fill_index_rows) {
            result = lay_out(p,size,&l);
            if (result != NT_RESULT_OK) return result;
            int64_t caret_column;
            grid_cell(&l,l.caret_x,l.caret_y,&caret_column,&caret_row);
            release_layout(p,&l);
        }
        result = paint_material(p,paint,size,caret_row);
    } else if (o->fill.alpha > 0)
        result = nt_paint_mix_fill(paint,(NtCellRect){{0,0},size},o->fill.color,o->fill.alpha,&o->fill_mix);
    if (result == NT_RESULT_OK) result = paint_border(p,paint,size);
    if (result == NT_RESULT_OK) result = paint_labels(p,paint,size,false);
    if (result != NT_RESULT_OK) return result;
    result = lay_out(p,size,&l);
    const NtByteView bytes = nt_text_bytes(nt_editor_text(o->editor));
    const NtEditorSelection selection = nt_editor_selection(o->editor);
    const size_t first = selection.anchor.offset < selection.active.offset ? selection.anchor.offset :
        selection.active.offset;
    const size_t last = selection.anchor.offset < selection.active.offset ? selection.active.offset :
        selection.anchor.offset;
    const NtTimeUs now = nt_paint_time(paint);
    for (size_t i = 0; result == NT_RESULT_OK && i < l.count; ++i) {
        const Placed *c = &l.clusters[i];
        if (!in_window(&l,c->x,c->y,c->columns)) continue;
        if (o->show != NT_PROMPT_SHOW_ALL && i >= l.caret_cluster) continue;
        if (c->hard_break && (o->flow != NT_PROMPT_MARQUEE || !o->newline.length)) continue;
        int64_t x, y;
        grid_cell(&l,c->x,c->y,&x,&y);
        const NtCellPoint cell = {(int32_t)x,(int32_t)y};
        const bool chosen = (o->selection.alpha > 0 || o->selection_paint) && c->source.begin >= first && c->source.begin < last;
        NtRgba selected = o->selection.color;
        double selected_alpha = o->selection.alpha;
        if (chosen && o->selection_paint) {
            result = paint_at(p,o->selection_paint,x,y,0,now,nt_paint_motion(paint),&selected);
            if (result != NT_RESULT_OK) break;
            selected_alpha = (o->selection.alpha > 0 ? o->selection.alpha : 1) * selected.alpha / 255.0;
            selected = solid(selected);
        }
        if (chosen && !o->selection_above) {
            result = nt_paint_mix_fill(paint,(NtCellRect){cell,{c->columns,1}},selected,
                                       selected_alpha,&(NtMixOptions){.ink=NT_MIX_INK_TINTED});
            if (result != NT_RESULT_OK) break;
        }
        const NtRgba ink = ink_at(p,i,x,y,now,nt_paint_motion(paint),&result);
        if (result != NT_RESULT_OK) break;
        NtByteView glyph = {bytes.data + c->source.begin,c->source.end - c->source.begin};
        if (c->hard_break) glyph = (NtByteView){o->newline.utf8,o->newline.length};
        else if (c->control) glyph = (NtByteView){" ",1};
        /* A scalar that is a lone mark gets the dotted-circle base every
         * frame glyph needs (CONTRACTS.md). */
        char based[3 + 16];
        NtGlyphMetrics metrics;
        if (o->unit == NT_PROMPT_SCALAR && !o->bare_marks && glyph.count <= 16 &&
            nt_glyph_measure(glyph,width_policy,&metrics) == NT_RESULT_OK &&
            metrics.presentation == NT_GLYPH_PRESENTATION_ISOLATED_MARK) {
            memcpy(based,"\xe2\x97\x8c",3);
            memcpy(based + 3,glyph.data,glyph.count);
            glyph = (NtByteView){based,glyph.count + 3};
        }
        result = nt_paint_mix_cell(paint,cell,glyph,(NtTint){.color=ink,.alpha=o->text.alpha},o->text_scrim,&o->text_mix);
        if (result == NT_RESULT_OK && chosen && o->selection_above)
            result = nt_paint_mix_fill(paint,(NtCellRect){cell,{c->columns,1}},selected,
                                       selected_alpha,&(NtMixOptions){.ink=NT_MIX_INK_TINTED});
    }
    const uint32_t drawn = o->flow == NT_PROMPT_MARQUEE ? 1 :
        l.wrapped > l.top ? (l.visible < l.wrapped - (uint32_t)l.top ? l.visible : l.wrapped - (uint32_t)l.top) : 0;
    for (uint32_t row = 0; result == NT_RESULT_OK && row < drawn; ++row) {
        const int64_t y = l.text_y + row;
        if (l.gutter) {
            char number[24];
            uint64_t value = (uint64_t)l.top + row + 1;
            size_t n = 0;
            char reversed[24];
            do { reversed[n++] = (char)('0' + value % 10); value /= 10; } while (value && n < 20);
            size_t k = 0;
            const size_t width = l.gutter - 1 < 20 ? l.gutter - 1 : 20;
            if (n < width) {
                k = width - n;
                memset(number,' ',k);
            }
            while (n) number[k++] = reversed[--n];
            number[k++] = ' ';
            result = paint_run(paint,(NtByteView){number,k},l.text_x - l.prefix - l.gutter,y,0,o->gutter.ink,&o->text_mix);
        }
        if (result == NT_RESULT_OK && l.prefix && row == 0)
            result = paint_run(paint,(NtByteView){o->prefix.utf8,o->prefix.length},l.text_x - l.prefix,y,0,
                               o->prefix_ink,&o->text_mix);
    }
    if (result == NT_RESULT_OK) result = paint_caret(p,paint,&l,size);
    release_layout(p,&l);
    if (result == NT_RESULT_OK) result = paint_labels(p,paint,size,true);
    return result;
}

static NtResult update_prompt(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    const Prompt *p = value;
    const NtPromptOptions *given = &p->options;
    const NtTimeUs step = given->repaint_us ? given->repaint_us :
        given->fill_paint || given->selection_paint || given->ink_paint || given->stars ? 33333 : 0;
    if (!step || info.motion != NT_MOTION_FULL) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    const NtTimeUs wait = step - info.now % step;
    if (wait <= UINT64_MAX - info.now) reply->next = (NtDeadline){.scheduled=true,.at=info.now + wait};
    return NT_RESULT_OK;
}

static void push_effect(Prompt *p, NtInputEffect effect)
{
    if (!p->queue_capacity) return;
    effect.serial = ++p->serial;
    if (p->queue_count == p->queue_capacity) {
        p->queue_first = (p->queue_first + 1) % p->queue_capacity;
        --p->queue_count;
    }
    p->queue[(p->queue_first + p->queue_count++) % p->queue_capacity] = effect;
}

/* Report the clusters inside the inserted byte range [begin, end). */
static NtResult report(Prompt *p, NtInputEffectKind kind, size_t begin, size_t end)
{
    const NtInputEffectOptions *e = &p->options.effects;
    if (!e->enabled || (kind == NT_INPUT_PASTED && e->paste == NT_PASTE_OFF)) return NT_RESULT_OK;
    const NtTree *tree = p->node.tree;
    NtNodeGeometry geometry;
    NtResult result = nt_tree_geometry(tree,p->node,&geometry);
    if (result != NT_RESULT_OK || !geometry.placed) return NT_RESULT_OK;
    const NtCellSize frame = nt_frame_size(nt_tree_frame(tree));
    Layout l;
    result = lay_out(p,geometry.bounds.size,&l);
    if (result != NT_RESULT_OK) {
        release_layout(p,&l);
        return result;
    }
    const NtByteView bytes = nt_text_bytes(nt_editor_text(p->options.editor));
    int64_t cx, cy;
    grid_cell(&l,l.caret_x,l.caret_y,&cx,&cy);
    cx += geometry.bounds.origin.x;
    cy += geometry.bounds.origin.y;
    size_t selected[2] = {SIZE_MAX,0}, total = 0;
    for (size_t i = 0; i < l.count; ++i) {
        const Placed *c = &l.clusters[i];
        if (c->source.begin < begin || c->source.begin >= end) continue;
        if (selected[0] == SIZE_MAX) selected[0] = i;
        selected[1] = i + 1;
        ++total;
    }
    const uint32_t limit = e->limit ? e->limit : EFFECT_DEFAULT_LIMIT;
    size_t skip = total > limit ? total - limit : 0;
    if (kind == NT_INPUT_PASTED && e->paste == NT_PASTE_BURST && total) skip = total - 1;
    const NtTimeUs at = tree->watermark;
    for (size_t i = selected[0]; selected[0] != SIZE_MAX && i < selected[1]; ++i) {
        const Placed *c = &l.clusters[i];
        if (c->source.begin < begin || c->source.begin >= end) continue;
        if (skip) { --skip; continue; }
        if (c->hard_break) continue;
        int64_t x, y;
        grid_cell(&l,c->x,c->y,&x,&y);
        x += geometry.bounds.origin.x;
        y += geometry.bounds.origin.y;
        if (x < 0 || y < 0 || x >= frame.columns || y >= frame.rows) { x = cx; y = cy; }
        x = x < 0 ? 0 : x >= frame.columns ? (int64_t)frame.columns - 1 : x;
        y = y < 0 ? 0 : y >= frame.rows ? (int64_t)frame.rows - 1 : y;
        const NtGlyph text = nt_glyph_utf8((NtByteView){bytes.data + c->source.begin,c->source.end - c->source.begin});
        push_effect(p,(NtInputEffect){.serial=0,.kind=kind,.at=at,.cell={(int32_t)x,(int32_t)y},.offset=c->source.begin,.text=text,.intensity=e->intensity});
    }
    if ((kind == NT_INPUT_DELETED || kind == NT_INPUT_SUBMITTED) && begin == end) {
        cx = cx < 0 ? 0 : cx >= frame.columns ? (int64_t)frame.columns - 1 : cx;
        cy = cy < 0 ? 0 : cy >= frame.rows ? (int64_t)frame.rows - 1 : cy;
        push_effect(p,(NtInputEffect){.serial=0,.kind=kind,.at=at,.cell={(int32_t)cx,(int32_t)cy},.offset=begin,.text={.utf8={0},.length=0},.intensity=e->intensity});
    }
    release_layout(p,&l);
    return NT_RESULT_OK;
}

/* The boundary one visual row up or down: nearest row first, then nearest
 * column, then the leftmost and latest of equals. */
static NtResult prompt_row(void *user, size_t caret, int direction, size_t *out)
{
    const Prompt *p = user;
    NtNodeGeometry geometry;
    NtResult r = nt_tree_geometry(p->node.tree,p->node,&geometry);
    if (r != NT_RESULT_OK) return r;
    Layout l;
    r = lay_out(p,geometry.bounds.size,&l);
    if (r != NT_RESULT_OK) { release_layout(p,&l); return r; }
    const size_t end = nt_text_bytes(nt_editor_text(p->options.editor)).count;
    int64_t x = l.end_x, y = l.end_y;
    if (p->options.flow == NT_PROMPT_MARQUEE) {
        /* One row: a row step moves by the text width in units. */
        size_t index = 0;
        while (index < l.count && l.clusters[index].source.begin < caret) ++index;
        const int64_t target = (int64_t)index + direction * (int64_t)l.columns;
        const size_t chosen = target <= 0 ? 0 : (size_t)target >= l.count ? l.count : (size_t)target;
        *out = chosen < l.count ? l.clusters[chosen].source.begin : end;
        release_layout(p,&l);
        return NT_RESULT_OK;
    }
    for (size_t i = 0; i < l.count; ++i)
        if (l.clusters[i].source.begin >= caret) {
            x = l.clusters[i].x;
            y = l.clusters[i].y;
            break;
        }
    const int64_t want = y + direction;
    size_t best = caret;
    int64_t best_row = INT64_MAX, best_column = INT64_MAX, best_x = x;
    for (size_t i = 0; i <= l.count; ++i) {
        const int64_t cx = i < l.count ? l.clusters[i].x : l.end_x, cy = i < l.count ? l.clusters[i].y : l.end_y;
        if (direction < 0 ? cy >= y : cy <= y) continue;
        const int64_t dy = cy > want ? cy - want : want - cy, dx = cx > x ? cx - x : x - cx;
        if (dy < best_row || (dy == best_row && (dx < best_column || (dx == best_column && cx <= best_x)))) {
            best = i < l.count ? l.clusters[i].source.begin : end;
            best_row = dy;
            best_column = dx;
            best_x = cx;
        }
    }
    *out = best;
    release_layout(p,&l);
    return NT_RESULT_OK;
}

static NtResult modal_event(Prompt *p, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    NtModalEditor *modal = p->options.modal;
    const NtEditorSelection before = nt_editor_selection(p->options.editor);
    const size_t start = before.anchor.offset < before.active.offset ? before.anchor.offset : before.active.offset;
    const uint64_t serial = nt_editor_change_serial(p->options.editor);
    const uint32_t mode = nt_modal_editor_mode(modal);
    const bool inserts = nt_modal_editor_mode_record(modal,mode)->inserts;
    const NtModalView view = {.row=prompt_row,.user=p};
    bool handled;
    const NtResult result = nt_modal_editor_input(modal,event,&view,&handled);
    if (result == NT_RESULT_UNSUPPORTED_CAPABILITY || result == NT_RESULT_OUT_OF_RANGE) {
        reply->consume = true;
        return NT_RESULT_OK;
    }
    if (result != NT_RESULT_OK) return result;
    if (!handled) return NT_RESULT_OK;
    reply->consume = true;
    const bool changed = serial != nt_editor_change_serial(p->options.editor);
    reply->invalidate = changed ? NT_INVALIDATE_LAYOUT : NT_INVALIDATE_PAINT;
    if (changed) {
        const NtResult emitted = nt_control_emit(context,NT_CONTROL_EDITOR_CHANGED,0);
        if (emitted != NT_RESULT_OK) return emitted;
    }
    const size_t caret = nt_editor_selection(p->options.editor).active.offset;
    if (changed && inserts && caret > start)
        return report(p,event->kind == NT_EVENT_PASTE ? NT_INPUT_PASTED : NT_INPUT_TYPED,start,caret);
    return NT_RESULT_OK;
}

/* The document offset under a node-local cell: the cluster there, the end
 * of its row past the last cluster, or the document's ends outside it. */
static size_t offset_at(const Layout *l, size_t bytes, int64_t x, int64_t y)
{
    const int64_t gx = x - l->text_x - l->shift + l->offset, gy = y - l->text_y + l->top;
    if (gy < 0 || !l->count) return gy < 0 ? 0 : bytes;
    size_t row_end = bytes;
    bool on_row = false;
    for (size_t i = 0; i < l->count; ++i) {
        const Placed *c = &l->clusters[i];
        if (c->y > gy) return on_row ? row_end : c->source.begin;
        if (c->y < gy) continue;
        if (gx < c->x + (int64_t)c->columns) return c->source.begin;
        on_row = true;
        row_end = c->hard_break ? c->source.begin : c->source.end;
    }
    return on_row ? row_end : bytes;
}

/* Press places the caret, Shift+press and drag extend the selection. */
static NtResult prompt_pointer(Prompt *p, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    (void)nt_control_press(p->node,&p->press,event,reply);
    const bool down = event->kind == NT_EVENT_POINTER_DOWN && reply->capture == NT_CAPTURE_TAKE;
    const bool drag = event->kind == NT_EVENT_POINTER_MOVE && reply->consume;
    const bool up = event->kind == NT_EVENT_POINTER_UP && reply->capture == NT_CAPTURE_RELEASE;
    if (!down && !drag && !up) return NT_RESULT_OK;
    NtLocalPosition point;
    NtNodeGeometry geometry;
    if (!nt_component_local_position(context,&point) ||
        nt_tree_geometry(p->node.tree,p->node,&geometry) != NT_RESULT_OK || !geometry.placed) return NT_RESULT_OK;
    Layout l;
    NtResult result = lay_out(p,geometry.bounds.size,&l);
    if (result != NT_RESULT_OK) {
        release_layout(p,&l);
        return result;
    }
    const size_t bytes = nt_text_bytes(nt_editor_text(p->options.editor)).count;
    const size_t offset = offset_at(&l,bytes,point.x,point.y);
    release_layout(p,&l);
    const NtEditorSelection before = nt_editor_selection(p->options.editor);
    const bool extend = !down || (event->data.pointer.modifiers & NT_MOD_SHIFT);
    NtEditorSelection next = {.anchor = extend ? before.anchor : (NtCaret){.offset = offset}, .active = {.offset = offset}};
    if (!extend) next.anchor = next.active;
    result = nt_editor_set_selection(p->options.editor,next);
    if (result == NT_RESULT_OUT_OF_RANGE || result == NT_RESULT_INVALID_ARGUMENT) return NT_RESULT_OK;
    if (result == NT_RESULT_OK) reply->invalidate = NT_INVALIDATE_LAYOUT;
    return result;
}

static NtResult event_prompt(void *value, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    Prompt *p = value;
    if (event->kind == NT_EVENT_POINTER_DOWN || event->kind == NT_EVENT_POINTER_MOVE || event->kind == NT_EVENT_POINTER_UP ||
        event->kind == NT_EVENT_POINTER_CANCEL)
        return prompt_pointer(p,context,event,reply);
    if (event->kind != NT_EVENT_KEY && event->kind != NT_EVENT_TEXT && event->kind != NT_EVENT_PASTE)
        return NT_RESULT_OK;
    if (p->options.modal) return modal_event(p,context,event,reply);
    if (p->options.submit_on_enter && nt_control_key(event,true) == NT_KEY_ENTER) {
        reply->consume = true;
        if (event->data.key.state != NT_KEY_PRESS) return NT_RESULT_OK;
        if (p->options.effects.submissions) {
            const size_t caret = nt_editor_selection(p->options.editor).active.offset;
            const NtResult r = report(p,NT_INPUT_SUBMITTED,caret,caret);
            if (r != NT_RESULT_OK) return r;
        }
        return nt_control_emit(context,NT_CONTROL_EDITOR_SUBMITTED,0);
    }
    const NtEditorBinding *binding = event->kind == NT_EVENT_KEY ? nt_editor_match_key(&p->keys,event->data.key) : NULL;
    const bool edit = event->kind != NT_EVENT_KEY || (binding && binding->action != NT_EDITOR_ACTION_MOVE &&
                      binding->action != NT_EDITOR_ACTION_REGISTER_COPY);
    if (edit && nt_editor_is_read_only(p->options.editor)) return NT_RESULT_OK;
    if (edit) {
        const NtResult r = nt_control_emit(context,NT_CONTROL_EDITOR_CHANGED,0);
        if (r != NT_RESULT_OK) return r;
    }
    const NtEditorSelection before = nt_editor_selection(p->options.editor);
    const size_t start = before.anchor.offset < before.active.offset ? before.anchor.offset : before.active.offset;
    const uint64_t serial = nt_editor_change_serial(p->options.editor);
    bool handled;
    NtResult result = nt_editor_input(p->options.editor,event,&p->keys,&handled);
    if (result == NT_RESULT_UNSUPPORTED_CAPABILITY || result == NT_RESULT_INVALID_ARGUMENT) {
        if (edit) nt_component_discard_pending_intents(context);
        return NT_RESULT_OK;
    }
    if (result != NT_RESULT_OK) return result;
    const bool changed = serial != nt_editor_change_serial(p->options.editor);
    if (edit && !changed) nt_component_discard_pending_intents(context);
    if (!handled) return NT_RESULT_OK;
    reply->consume = true;
    reply->invalidate = changed ? NT_INVALIDATE_LAYOUT : NT_INVALIDATE_PAINT;
    if (!changed) return NT_RESULT_OK;
    const size_t caret = nt_editor_selection(p->options.editor).active.offset;
    if (event->kind == NT_EVENT_TEXT || event->kind == NT_EVENT_PASTE)
        return report(p,event->kind == NT_EVENT_PASTE ? NT_INPUT_PASTED : NT_INPUT_TYPED,start,caret);
    if (binding && (binding->action == NT_EDITOR_ACTION_DELETE_PREVIOUS ||
                    binding->action == NT_EDITOR_ACTION_DELETE_NEXT) && p->options.effects.deletions)
        return report(p,NT_INPUT_DELETED,caret,caret);
    if (binding && (binding->action == NT_EDITOR_ACTION_NEWLINE || binding->action == NT_EDITOR_ACTION_REGISTER_PASTE))
        return report(p,binding->action == NT_EDITOR_ACTION_NEWLINE ? NT_INPUT_TYPED : NT_INPUT_PASTED,start,caret);
    return NT_RESULT_OK;
}

static void release_owned(Prompt *p)
{
    if (p->bindings) nt_release(&p->allocator,p->bindings,p->keys.count*sizeof(*p->bindings),NT_ALIGNMENT(NtEditorBinding));
    if (p->strings) nt_release(&p->allocator,p->strings,p->strings_bytes,1);
    p->bindings = NULL;
    p->strings = NULL;
}

static void dispose_prompt(void *value)
{
    Prompt *p = value;
    const NtAllocator allocator = p->allocator;
    release_owned(p);
    if (p->queue) nt_release(&allocator,p->queue,p->queue_capacity*sizeof(NtInputEffect),NT_ALIGNMENT(NtInputEffect));
    nt_release(&allocator,p,sizeof(*p),NT_ALIGNMENT(Prompt));
}

static const NtComponentOps prompt_ops = {.measure=measure_prompt,.layout=nt_control_leaf,.update=update_prompt,.paint=paint_prompt,.event=event_prompt,
                                          .dispose=dispose_prompt};

static bool tint_valid(NtTint t) { return isfinite(t.alpha) && t.alpha >= 0 && t.alpha <= 1; }

static NtResult validate(const NtPromptOptions *o)
{
    if (!o || !o->editor || o->flow > NT_PROMPT_GROW_WORDS || o->unit > NT_PROMPT_SCALAR || o->label_count > NT_PROMPT_MAX_LABELS ||
        (o->min_rows && o->max_rows && o->min_rows > o->max_rows) ||
        !tint_valid(o->fill) || !tint_valid(o->border_ink) || !tint_valid(o->prefix_ink) ||
        !tint_valid(o->text) || !tint_valid(o->text_scrim) || o->show > NT_PROMPT_SHOW_BEFORE_CARET_HEAD ||
        !nt_mix_rules_valid(&o->text_mix.rules) || !tint_valid(o->selection) || !tint_valid(o->gutter.ink) ||
        o->fill_mix.ink > NT_MIX_INK_ALL || o->fill_mix.erase > NT_MIX_ERASE_ALL ||
        o->caret.shape > NT_CARET_HIDDEN || o->caret.ink > NT_CARET_INK_CYCLE ||
        !isfinite(o->caret.alpha) || o->caret.alpha < 0 || o->caret.alpha > 1 ||
        !isfinite(o->caret.tint_alpha) || o->caret.tint_alpha < 0 || o->caret.tint_alpha > 1 ||
        !isfinite(o->caret.duty) || o->caret.duty < 0 || o->caret.duty > 1 ||
        !nt_glyph_valid(o->caret.glyph) || !nt_glyph_valid(o->newline) ||
        o->caret.frames.count > NT_GLYPH_PATTERN_STEPS || o->effects.paste > NT_PASTE_OFF ||
        !isfinite(o->effects.intensity) || o->effects.intensity < 0 || o->effects.intensity > 1)
        return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < o->label_count; ++i) {
        const NtPromptLabel *l = &o->labels[i];
        if (l->anchor > NT_PROMPT_BOTTOM_RIGHT || !tint_valid(l->ink) || (l->text.count && !l->text.data) ||
            nt_utf8_validate(l->text,NULL) != NT_RESULT_OK)
            return NT_RESULT_INVALID_ARGUMENT;
    }
    for (uint8_t i = 0; i < o->caret.frames.count; ++i)
        if (!nt_glyph_valid(o->caret.frames.glyphs[i])) return NT_RESULT_INVALID_ARGUMENT;
    if (o->keys && o->keys->count && !o->keys->bindings) return NT_RESULT_INVALID_ARGUMENT;
    if ((o->stars && !nt_cell_stars_valid(o->stars)) || !isfinite(o->ink_index) || !isfinite(o->ink_index_step))
        return NT_RESULT_INVALID_ARGUMENT;
    return NT_RESULT_OK;
}

/* Copy options with owned label text and key bindings into p. */
static NtResult adopt(Prompt *p, const NtPromptOptions *options)
{
    size_t bytes = 0;
    for (size_t i = 0; i < options->label_count; ++i) bytes += options->labels[i].text.count;
    char *strings = bytes ? nt_allocate(&p->allocator,bytes,1) : NULL;
    if (bytes && !strings) return NT_RESULT_ALLOCATION_FAILED;
    const size_t keys = options->keys ? options->keys->count : 0;
    NtEditorBinding *bindings = keys ? nt_allocate(&p->allocator,keys*sizeof(*bindings),NT_ALIGNMENT(NtEditorBinding)) : NULL;
    if (keys && !bindings) {
        if (strings) nt_release(&p->allocator,strings,bytes,1);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    const uint32_t capacity = options->effects.capacity ? options->effects.capacity : EFFECT_DEFAULT_LIMIT;
    if (capacity != p->queue_capacity) {
        NtInputEffect *queue = nt_allocate(&p->allocator,capacity*sizeof(NtInputEffect),NT_ALIGNMENT(NtInputEffect));
        if (!queue) {
            if (strings) nt_release(&p->allocator,strings,bytes,1);
            if (bindings) nt_release(&p->allocator,bindings,keys*sizeof(*bindings),NT_ALIGNMENT(NtEditorBinding));
            return NT_RESULT_ALLOCATION_FAILED;
        }
        size_t kept = 0;
        for (size_t i = 0; i < p->queue_count; ++i) {
            const size_t from = p->queue_count > capacity ? p->queue_count - capacity + i : i;
            if (from >= p->queue_count || kept == capacity) break;
            queue[kept++] = p->queue[(p->queue_first + from) % p->queue_capacity];
        }
        if (p->queue) nt_release(&p->allocator,p->queue,p->queue_capacity*sizeof(NtInputEffect),NT_ALIGNMENT(NtInputEffect));
        p->queue = queue;
        p->queue_capacity = capacity;
        p->queue_first = 0;
        p->queue_count = kept;
    }
    release_owned(p);
    p->options = *options;
    size_t at = 0;
    for (size_t i = 0; i < options->label_count; ++i) {
        const NtByteView t = options->labels[i].text;
        if (t.count) memcpy(strings + at,t.data,t.count);
        p->options.labels[i].text = (NtByteView){t.count ? strings + at : NULL,t.count};
        at += t.count;
    }
    p->strings = strings;
    p->strings_bytes = bytes;
    if (keys) memcpy(bindings,options->keys->bindings,keys*sizeof(*bindings));
    p->bindings = bindings;
    p->keys = (NtEditorKeyMap){.bindings=bindings,.count=keys,.registers=options->keys ? options->keys->registers : NULL};
    p->options.keys = NULL;
    return NT_RESULT_OK;
}

NtPromptOptions nt_prompt_options_default(void)
{
    const NtControlStyle style = nt_control_style_default();
    NtPromptOptions o = {0};
    o.flow = NT_PROMPT_MARQUEE;
    o.min_rows = o.max_rows = 1;
    o.text = (NtTint){.color=style.normal.foreground,.alpha=1};
    o.caret = (NtCaretOptions){.shape=NT_CARET_TINT,.color=style.engaged.background,.alpha=1,.tint_alpha=1};
    return o;
}

NtResult nt_prompt_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                         const NtPromptOptions *options, NtNodeId *out)
{
    NtResult result = nt_control_validate_mount(tree,parent,out);
    if (result != NT_RESULT_OK) return result;
    result = validate(options);
    if (result != NT_RESULT_OK) return result;
    tree->busy = true;
    Prompt *p = nt_allocate(&tree->allocator,sizeof(*p),NT_ALIGNMENT(Prompt));
    if (!p) {
        tree->busy = false;
        return NT_RESULT_ALLOCATION_FAILED;
    }
    *p = (Prompt){.allocator=tree->allocator};
    result = adopt(p,options);
    tree->busy = false;
    if (result != NT_RESULT_OK) {
        dispose_prompt(p);
        return result;
    }
    result = nt_tree_mount(tree,parent,&prompt_ops,p,mount,&p->node);
    if (result == NT_RESULT_OK) *out = p->node;
    else dispose_prompt(p);
    return result;
}

static NtResult lookup(NtTree *tree, NtNodeId node, Prompt **out)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    void *state;
    const NtResult result = nt_control_lookup(tree,node,&prompt_ops,&state);
    if (result == NT_RESULT_OK) *out = state;
    return result;
}

NtResult nt_prompt_set(NtTree *tree, NtNodeId node, const NtPromptOptions *options)
{
    Prompt *p;
    NtResult result = lookup(tree,node,&p);
    if (result == NT_RESULT_OK) result = validate(options);
    if (result == NT_RESULT_OK) result = adopt(p,options);
    if (result == NT_RESULT_OK) nt_tree_dirty(tree,NT_INVALIDATE_LAYOUT);
    return result;
}

NtResult nt_prompt_draft(NtTree *tree, NtNodeId node, NtByteView text, size_t caret)
{
    Prompt *p;
    NtResult result = lookup(tree,node,&p);
    if (result != NT_RESULT_OK) return result;
    if ((text.count && !text.data) || nt_utf8_validate(text,NULL) != NT_RESULT_OK || caret > text.count)
        return NT_RESULT_INVALID_ARGUMENT;
    NtEditor *editor = p->options.editor;
    const NtByteView old = nt_text_bytes(nt_editor_text(editor));
    size_t prefix = 0, suffix = 0;
    while (prefix < text.count && prefix < old.count && text.data[prefix] == old.data[prefix]) ++prefix;
    while (suffix < text.count - prefix && suffix < old.count - prefix &&
           text.data[text.count - 1 - suffix] == old.data[old.count - 1 - suffix]) ++suffix;
    NtEditorSelection whole = nt_editor_selection(editor);
    whole.anchor.offset = 0;
    whole.active.offset = old.count;
    result = nt_editor_set_selection(editor,whole);
    if (result == NT_RESULT_OK) result = nt_editor_replace_selection(editor,text);
    if (result != NT_RESULT_OK) return result;
    NtEditorSelection place = nt_editor_selection(editor);
    place.anchor.offset = place.active.offset = caret;
    result = nt_editor_set_selection(editor,place);
    if (result != NT_RESULT_OK) return result;
    nt_tree_dirty(tree,NT_INVALIDATE_LAYOUT);
    return report(p,NT_INPUT_DRAFTED,prefix,text.count - suffix);
}

NtResult nt_prompt_input_effects(NtTree *tree, NtNodeId node, NtInputEffect *out, size_t capacity, size_t *count)
{
    Prompt *p;
    const NtResult result = lookup(tree,node,&p);
    if (result != NT_RESULT_OK) return result;
    if (!count || (capacity && !out)) return NT_RESULT_INVALID_ARGUMENT;
    if (!out) {
        *count = p->queue_count;
        return NT_RESULT_OK;
    }
    const size_t n = capacity < p->queue_count ? capacity : p->queue_count;
    for (size_t i = 0; i < n; ++i) out[i] = p->queue[(p->queue_first + i) % p->queue_capacity];
    p->queue_first = (p->queue_first + n) % (p->queue_capacity ? p->queue_capacity : 1);
    p->queue_count -= n;
    *count = n;
    return NT_RESULT_OK;
}
