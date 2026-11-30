/* The first-prompt surfaces: a stock prompt material
 * (<nocturne/prompt_material.h>) drawn by a prompt surface over the whole
 * screen, or composited as a layer over the scene beneath it. The scene
 * name picks the material; the cursor scenes replace the material's cursor
 * through the surface's row hook. Included by main.c. */
#include <nocturne/prompt_material.h>

static uint32_t rgb_of(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }
static uint32_t scalar_of(NtByteView g)
{
    if (!g.count) return ' ';
    const unsigned char *b = (const unsigned char *)g.data;
    if (b[0] < 0x80) return b[0];
    if ((b[0] & 0xe0) == 0xc0) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if ((b[0] & 0xf0) == 0xe0) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    return ((b[0] & 7u) << 18) | ((b[1] & 63u) << 12) | ((b[2] & 63u) << 6) | (b[3] & 63u);
}
/* Every formula writes one opaque single-column cell, a space for no glyph. */
static NtResult fp_put(NtShadeCell *out, NtGlyph glyph, NtRgba foreground, NtRgba background)
{
    static NtGlyph written;
    char space[1] = {' '};
    written = glyph.length ? glyph : nt_glyph_utf8((NtByteView){space, 1});
    foreground.alpha = background.alpha = 255;
    *out = (NtShadeCell){.glyph = {written.utf8, written.length}, .columns = 1,
                         .style = {.foreground = foreground, .background = background}};
    return NT_RESULT_OK;
}
/* The glyph beneath when it is a single-column one. */
static NtGlyph fp_below(const NtShadeSample *sample)
{
    return sample->below.glyph.count ? nt_glyph_utf8(sample->below.glyph) : (NtGlyph){.utf8 = {0}, .length = 0};
}

/* A layer: the surface's rectangle composited over the scene beneath it. */
typedef struct FpLayer { bool on; int32_t x, y, w, h; double fg, bg; bool frame; } FpLayer;
static FpLayer fp_layer;
static bool fp_layer_stars;       /* The layer scene turns stars on over the material. */
static NtCellStyle fp_scene_cells[MAX_W * MAX_H];
static NtGlyph fp_scene_glyphs[MAX_W * MAX_H];

/* Record the scene beneath the rectangle before the surface paints. */
static NtResult fp_record(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)user;
    (void)out;
    const size_t i = (size_t)sample->position.y * MAX_W + (size_t)sample->position.x;
    fp_scene_cells[i] = sample->below.style;
    fp_scene_glyphs[i] = fp_below(sample);
    *keep = false;
    return NT_RESULT_OK;
}
/* The layer rule: the surface's paper mixes over the scene's background
 * (and its ink) at the background alpha; a surface glyph is drawn over that
 * at the foreground alpha, folding the scene glyph's coverage first. */
static NtResult fp_composite(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)user;
    (void)keep;
    const size_t i = (size_t)sample->position.y * MAX_W + (size_t)sample->position.x;
    const NtCellStyle *scene = &fp_scene_cells[i];
    const NtGlyph *scene_glyph = &fp_scene_glyphs[i];
    const NtRgba paper = sample->below.style.background, ink = sample->below.style.foreground;
    const uint32_t k = scalar_of(sample->below.glyph);
    NtRgba bg = nt_rgba_mix(scene->background, paper, fp_layer.bg, NULL);
    NtRgba fg = scene_glyph->length ? nt_rgba_mix(scene->foreground, paper, fp_layer.bg, NULL) : scene->foreground;
    if (k == ' ' || !sample->below.glyph.count || !(fp_layer.fg > 0)) return fp_put(out, *scene_glyph, fg, bg);
    const double cover = scene_glyph->length ? nt_glyph_ink((NtByteView){scene_glyph->utf8, scene_glyph->length}).coverage : 0;
    bg = nt_rgba_mix(bg, fg, cover, NULL);
    return fp_put(out, fp_below(sample), nt_rgba_mix(bg, ink, fp_layer.fg, NULL), bg);
}

/* The cursor scenes: a bar replaces the material's cursor; blinked off,
 * its cell is cleared. */
static bool fp_appearance;
static NtResult fp_row(void *user, NtPromptOptions *o)
{
    (void)user;
    if (fp_appearance)
        o->caret = (NtCaretOptions){.shape = NT_CARET_GLYPH, .glyph = nt_glyph_text("\xe2\x94\x82"),
                                    .color = RGB(0xa3cabeu), .alpha = 1, .blink_us = 600000, .duty = .5,
                                    .erase_hidden = true};
    return NT_RESULT_OK;
}

/* Mount a material over the whole screen, or over the layer rectangle.
 * Its text is drafted; typed keys follow on the scene clock. */
static NtResult first_prompt(Catalog *c, const char *id, const Step *typed, size_t typed_count, NtTimeUs until)
{
    NtPromptMaterial m;
    if (nt_prompt_material_stock(id, &m) != NT_RESULT_OK) return NT_RESULT_INVALID_ARGUMENT;
    if (fp_layer_stars) { m.stars = true; m.star_density = 200; }
    const int32_t x = fp_layer.on ? fp_layer.x : 0, y = fp_layer.on ? fp_layer.y : 0;
    const uint32_t w = fp_layer.on ? (uint32_t)fp_layer.w : W, h = fp_layer.on ? (uint32_t)fp_layer.h : H;
    NtNodeId slot, node, surface;
    NtResult r = NT_RESULT_OK;
    if (fp_layer.on) {
        const NtShadeViewOptions record = {.shade = fp_record, .context = NULL, .repaint_us = 16000};
        r = place(c, x, y, w, h, &slot);
        if (r == NT_RESULT_OK) r = nt_shade_view_mount(c->tree, slot, plain, &record, &node);
    }
    const NtPromptSurfaceOptions options = {.material = m, .editor = c->editor, .keys = &keymap, .row = fp_row};
    if (r == NT_RESULT_OK) r = place(c, x, y, w, h, &slot);
    if (r == NT_RESULT_OK) r = nt_prompt_surface_mount(c->tree, slot, plain, &options, &surface);
    if (r == NT_RESULT_OK) r = nt_prompt_surface_row(c->tree, surface, &c->prompt);
    if (r == NT_RESULT_OK && c->prompt.tree) {
        r = publish(c);
        if (r == NT_RESULT_OK) r = nt_tree_set_focus(c->tree, c->prompt);
    }
    if (r == NT_RESULT_OK && fp_layer.on) {
        const NtShadeViewOptions composite = {.shade = fp_composite, .context = NULL, .repaint_us = 16000};
        r = place(c, x, y, w, h, &slot);
        if (r == NT_RESULT_OK) r = nt_shade_view_mount(c->tree, slot, plain, &composite, &node);
        if (r == NT_RESULT_OK && fp_layer.frame && fp_layer.w >= 3 && fp_layer.h >= 3) {
            /* The layer's frame: a rounded box in the foreground at 0.9. */
            const NtMixFrameOptions frame = {.glyphs = nt_border_glyphs(NT_BORDER_ROUNDED),
                                             .ink = {.color = RGB(rgb_of(m.foreground)), .alpha = .9}};
            r = place(c, x, y, w, h, &slot);
            if (r == NT_RESULT_OK) r = nt_mix_frame_mount(c->tree, slot, plain, &frame, &node);
        }
    }
    if (r == NT_RESULT_OK && c->prompt.tree) {
        r = nt_prompt_draft(c->tree, c->prompt, m.text, m.text.count);
        /* The draft emits no weather: drop its records. */
        NtInputEffect ignored[64];
        size_t count = 0;
        while (r == NT_RESULT_OK && (r = nt_prompt_input_effects(c->tree, c->prompt, ignored, 64, &count)) == NT_RESULT_OK &&
               count) {}
    }
    else if (r == NT_RESULT_OK) {
        /* Layouts without an input row still hold the document. */
        r = nt_editor_replace_selection(c->editor, m.text);
    }
    return r == NT_RESULT_OK && c->prompt.tree && typed ? type(c, typed, typed_count, until) : r;
}
