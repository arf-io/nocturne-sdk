/* The original interface painter, applied over what is already drawn:
 * fills mix in encoded sRGB, glyphs read the color beneath a half block
 * as the average of its halves. Stock components draw panels and tools
 * into frames of their own; these shades lay them over the scene. */
#include "ui.h"
#include "old_math.h"

#include <nocturne/shade.h>

#include <string.h>

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})
static uint32_t packed(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }

/* ---- Readable panels: the original interface blend ---- */

uint32_t ui_flattened(uint32_t glyph, uint32_t fg, uint32_t bg) { return old_flattened(glyph, fg, bg); }


void ui_fill(UiCell *c, uint32_t color, double alpha)
{
    c->bg = old_lerp(c->bg, color, alpha);
    if (c->glyph == 0x2580 || c->glyph == 0x2584 || (c->glyph >= 0x2800 && c->glyph <= 0x28ff))
        c->fg = old_lerp(c->fg, color, alpha);
}

void ui_glyph(UiCell *c, uint32_t glyph, uint32_t color, double alpha)
{
    if (alpha <= 0) return;
    c->bg = ui_flattened(c->glyph, c->fg, c->bg);
    c->glyph = glyph;
    c->fg = old_lerp(c->bg, color, alpha);
}

uint32_t ui_decode(NtByteView g)
{
    const unsigned char *b = (const unsigned char *)g.data;
    if (!g.count) return 32;
    if (g.count == 1) return b[0];
    if (g.count == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
}

size_t ui_encode(uint32_t c, char out[4])
{
    if (c < 0x80) { out[0] = (char)c; return 1; }
    if (c < 0x800) { out[0] = (char)(0xc0 | (c >> 6)); out[1] = (char)(0x80 | (c & 63)); return 2; }
    out[0] = (char)(0xe0 | (c >> 12)); out[1] = (char)(0x80 | ((c >> 6) & 63)); out[2] = (char)(0x80 | (c & 63));
    return 3;
}

/* A panel frame and its tools, drawn by stock components, laid over the
 * scene: the face fill at panel opacity with a blank ink plane, the
 * frame, title and text at the readable alpha, the tool faces at .17 of
 * it. */
typedef struct Overlay {
    const NtFrame *panel, *tools;
    double panel_opacity, alpha;
    char glyph[4];
} Overlay;

static NtResult overlay_shade(void *context, const NtShadeSample *s, NtShadeCell *out, bool *keep)
{
    Overlay *o = context;
    (void)keep;
    UiCell c = {ui_decode(s->below.glyph), packed(s->below.style.foreground), packed(s->below.style.background)};
    NtCellView a, b;
    NtResult r = nt_frame_cell(o->panel, s->position, &a);
    if (r != NT_RESULT_OK) return r;
    ui_fill(&c, packed(a.style.background), o->panel_opacity);
    const uint32_t after = c.bg;
    c.bg = ui_flattened(c.glyph, c.fg, c.bg);
    c.glyph = ' ';
    c.fg = after;
    if (a.glyph.count && ui_decode(a.glyph) != ' ') ui_glyph(&c, ui_decode(a.glyph), packed(a.style.foreground), o->alpha);
    if (s->position.y == 0 && o->tools) {
        r = nt_frame_cell(o->tools, (NtCellPoint){s->position.x, 0}, &b);
        if (r != NT_RESULT_OK) return r;
        if (b.style.background.alpha) ui_fill(&c, packed(b.style.background), .17 * o->alpha);
        if (b.glyph.count && ui_decode(b.glyph) != ' ') ui_glyph(&c, ui_decode(b.glyph), packed(b.style.foreground), o->alpha);
    }
    *out = (NtShadeCell){.glyph = {o->glyph, ui_encode(c.glyph, o->glyph)}, .columns = 1, .style = {.foreground = RGB(c.fg), .background = RGB(c.bg)}};
    return NT_RESULT_OK;
}

int ui_text_lines(const char *t, int width)
{
    int line = 1, col = 0;
    for (; *t; ++t) {
        if (*t == '\n') { line++; col = 0; }
        else { if (col >= width) { line++; col = 0; } col++; }
    }
    return line;
}

int ui_longest_line(const char *t)
{
    int width = 0, col = 0;
    for (; *t; ++t) { if (*t == '\n') col = 0; else if (++col > width) width = col; }
    return width;
}


NtResult ui_overlay(NtFrame *screen, NtCellRect rect, const NtFrame *panel, const NtFrame *tools, double panel_opacity,
                    double alpha)
{
    Overlay o = {panel, tools, panel_opacity, alpha, {0}};
    NtSurfaceView root;
    const NtResult r = nt_surface_root(screen, &root);
    return r != NT_RESULT_OK ? r : nt_surface_shade(&root, rect, 0, NT_MOTION_FULL, overlay_shade, &o, 0);
}

/* ---- Dock ---- */

typedef struct Tab { const char *lines[2]; uint32_t ink[2]; char glyph[4]; } Tab;

static NtResult tab_shade(void *context, const NtShadeSample *s, NtShadeCell *out, bool *keep)
{
    Tab *t = context;
    (void)keep;
    UiCell c = {ui_decode(s->below.glyph), packed(s->below.style.foreground), packed(s->below.style.background)};
    ui_fill(&c, 0x1b2830, .95);
    const uint32_t after = c.bg;
    c.bg = ui_flattened(c.glyph, c.fg, c.bg);
    c.glyph = ' ';
    c.fg = after;
    const int col = s->position.x - 1, row = s->position.y;
    const char *line = t->lines[row];
    if (line && col >= 0 && col < (int)strlen(line) && col < (int)s->size.columns - 2)
        ui_glyph(&c, (unsigned char)line[col], t->ink[row], 1);
    *out = (NtShadeCell){.glyph = {t->glyph, ui_encode(c.glyph, t->glyph)}, .columns = 1, .style = {.foreground = RGB(c.fg), .background = RGB(c.bg)}};
    return NT_RESULT_OK;
}

NtResult ui_shade(const UiTarget *target, NtCellRect rect, NtCellShade shade, void *context)
{
    return target->paint ? nt_paint_shade(target->paint, rect, shade, context)
                         : nt_surface_shade(target->view, rect, target->now, NT_MOTION_FULL, shade, context, 0);
}

NtResult ui_meshes(const UiTarget *target, const NtPanelMesh *meshes, size_t count, NtMeshDepth *depth)
{
    return target->paint ? nt_paint_project_meshes(target->paint, meshes, count, depth)
                         : nt_surface_project_meshes(target->view, meshes, count, depth);
}

NtResult ui_splats(const UiTarget *target, const NtPanelSplat *splats, size_t count)
{
    return target->paint ? nt_paint_splat_panels(target->paint, splats, count, NULL)
                         : nt_surface_splat_panels(target->view, splats, count, NULL);
}

NtResult ui_dock_on(const UiTarget *target, const char *const *titles, size_t count, int prompt_top, int columns, int page)
{
    int slot = 18;
    for (size_t i = 0; i < count; ++i) if (ui_longest_line(titles[i]) + 2 > slot) slot = ui_longest_line(titles[i]) + 2;
    if (slot > 44) slot = 44;
    const int dock = columns - 4;
    if (!count || dock < 3) return NT_RESULT_OK;
    if (slot > dock) slot = dock;
    int per_page = dock / (slot + 1);
    if (per_page < 1) per_page = 1;
    const int pages = ((int)count + per_page - 1) / per_page, first = (page % pages) * per_page;
    NtResult r = NT_RESULT_OK;
    for (int i = first, x = 2; i < (int)count && i < first + per_page && r == NT_RESULT_OK; ++i, x += slot + 1) {
        Tab t = {{titles[i], ui_text_lines(titles[i], slot - 2) <= 1 ? "F6: full reader" : NULL},
                 {0xbad9cd, 0x8ba5b0}, {0}};
        r = ui_shade(target, (NtCellRect){{x, prompt_top - 2}, {(uint32_t)slot, 2}}, tab_shade, &t);
    }
    return r;
}

NtResult ui_dock(NtFrame *screen, const char *const *titles, size_t count, int prompt_top)
{
    NtSurfaceView root;
    NtResult r = nt_surface_root(screen, &root);
    const UiTarget target = {.view = &root};
    return r ? r : ui_dock_on(&target, titles, count, prompt_top, (int)nt_frame_size(screen).columns, 0);
}

typedef struct Glyphs { const NtFrame *frame; NtCellPoint at; double alpha; char glyph[4]; } Glyphs;

static NtResult glyphs_shade(void *context, const NtShadeSample *s, NtShadeCell *out, bool *keep)
{
    Glyphs *g = context;
    NtCellView v;
    const NtResult r = nt_frame_cell(g->frame, s->position, &v);
    if (r != NT_RESULT_OK) return r;
    if (!v.glyph.count) { *keep = false; return NT_RESULT_OK; }
    UiCell c = {ui_decode(s->below.glyph), packed(s->below.style.foreground), packed(s->below.style.background)};
    ui_glyph(&c, ui_decode(v.glyph), packed(v.style.foreground), g->alpha);
    *out = (NtShadeCell){.glyph = {g->glyph, ui_encode(c.glyph, g->glyph)}, .columns = 1, .style = {.foreground = RGB(c.fg), .background = RGB(c.bg)}};
    return NT_RESULT_OK;
}

NtResult ui_glyphs(NtFrame *screen, NtCellPoint at, const NtFrame *frame, double alpha)
{
    Glyphs g = {frame, at, alpha, {0}};
    NtSurfaceView root;
    const NtResult r = nt_surface_root(screen, &root);
    return r != NT_RESULT_OK ? r : nt_surface_shade(&root, (NtCellRect){at, nt_frame_size(frame)}, 0, NT_MOTION_FULL,
                                                    glyphs_shade, &g, 0);
}
