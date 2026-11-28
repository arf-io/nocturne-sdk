/* Asset Lab: TheDraw lettering, TrueType type on the sample grid, named
 * palettes, the original engine's materials and its cell-art composition,
 * all through the public SDK.
 *
 *   asset_lab                                 everything, to the terminal
 *   asset_lab cell-art OPACITY [--dump PATH]  art over half blocks, braille and text
 *   asset_lab material NAME TIME_US [--palettes FILE] [--dump PATH]
 *   asset_lab tdf TEXT [--dump PATH]          TheDraw color lettering
 *   asset_lab ttf TEXT [--dump PATH]          TrueType text, braille samples
 *   asset_lab palettes FILE [--dump PATH]     swatches of a palettes.json
 *   asset_lab materials                       the material names
 *   asset_lab old SCENE ARGS...               the original engine's commands, as JSON
 *   asset_lab write-tdf PATH | write-ttf PATH the example's own font files
 *   asset_lab coverage TEXT                   per-sample TrueType coverage (x y share)
 *   asset_lab oklch                           "L C h" rows to RGB24, original conversion rule
 *
 * Scenes match parity scenes the original engine renders from the same
 * data; `old` prints those commands so both sides read one definition. */
#include "asset_lab.h"

#include <nocturne/canvas.h>
#include <nocturne/cell_art.h>
#include <nocturne/component.h>
#include <nocturne/layout.h>
#include <nocturne/material.h>
#include <nocturne/outline_font.h>
#include <nocturne/palette.h>
#include <nocturne/present.h>
#include <nocturne/prompt.h>
#include <nocturne/editor.h>
#include <nocturne/tdf.h>
#include <nocturne/widgets.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})
#define TEXT(s) ((NtByteView){(s), sizeof(s) - 1})

static const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};
/* The original engine's sine and cosine: the SDK's 4096-step table. */
static const NtMath table = {.source = NT_MATH_TABLE};

static const char *option(int argc, char **argv, const char *name);
static int tdf_art(const char *text, NtCellArt **out);

/* --- Output ------------------------------------------------------------ */

static uint32_t decode(NtByteView g)
{
    const unsigned char *b = (const unsigned char *)g.data;
    if (g.count == 1) return b[0];
    if (g.count == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if (g.count == 3) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    if (g.count == 4) return ((b[0] & 7u) << 18) | ((b[1] & 63u) << 12) | ((b[2] & 63u) << 6) | (b[3] & 63u);
    return 0xfffd;
}

static uint32_t packed(NtRgba c) { return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue; }

static NtResult file_write(void *stream, NtByteView bytes)
{
    return fwrite(bytes.data, 1, bytes.count, stream) == bytes.count ? NT_RESULT_OK : NT_RESULT_TRANSPORT_FAILED;
}

/* x y scalar fg bg per cell, like examples/widget-sheet, or the terminal. */
static int emit(const NtFrame *frame, const char *dump)
{
    const NtCellSize size = nt_frame_size(frame);
    if (dump) {
        FILE *out = fopen(dump, "w");
        int ok = out != NULL;
        for (int32_t y = 0; ok && y < (int32_t)size.rows; ++y)
            for (int32_t x = 0; ok && x < (int32_t)size.columns; ++x) {
                NtCellView cell;
                ok = nt_frame_cell(frame, (NtCellPoint){x, y}, &cell) == NT_RESULT_OK;
                if (ok) fprintf(out, "%d\t%d\t%u\t%u\t%u\n", x, y, cell.glyph.count ? decode(cell.glyph) : 32,
                                packed(cell.style.foreground), packed(cell.style.background));
            }
        if (out && fclose(out)) ok = 0;
        return ok ? 0 : 1;
    }
    NtAnsiPresenter presenter = {.capabilities = {.color = NT_COLOR_TRUECOLOR, .interactive = false, .utf8 = true,
                                                  .half_blocks = true, .braille = true,
                                                  .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}},
                                 .matte = RGB(0x0b1528), .write = file_write, .write_context = stdout};
    const NtFrameSink sink = {.context = &presenter, .present = nt_ansi_present};
    const int ok = nt_frame_present(&sink, frame, 0) == NT_RESULT_OK;
    fputs("\n", stdout);
    return ok ? 0 : 1;
}

static NtResult check(NtResult result, const char *what)
{
    if (result != NT_RESULT_OK) fprintf(stderr, "asset_lab: %s failed (%d)\n", what, (int)result);
    return result;
}

/* A screen: a full panel and a stack of positioned layers. */
typedef struct Screen { NtTree *tree; NtNodeId stack; NtCellSize size; } Screen;

static NtResult screen_open(Screen *s, NtCellSize size, NtRgba background)
{
    NtNodeId root;
    const NtPanelOptions panel = {.fill = background};
    /* A full-screen stack, so a layer can also align to the bottom edge. */
    const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_STACK,
                           .fallback = {.columns = {.min = size.columns, .max = size.columns, .bounded = true}, .rows = {.min = size.rows, .max = size.rows, .bounded = true}, .grow_columns = false, .grow_rows = false}};
    s->size = size;
    NtResult r = nt_tree_create(NULL, &s->tree);
    if (r == NT_RESULT_OK) r = nt_panel_mount(s->tree, (NtNodeId){0}, plain, &panel, &root);
    if (r == NT_RESULT_OK) r = nt_box_layout_mount(s->tree, root, plain, &stack, &s->stack);
    return r;
}

/* A layer whose content sits at (x, y) and keeps its preferred size. */
static NtResult layer(Screen *s, int32_t x, int32_t y, NtNodeId *out)
{
    const NtBoxLayout place = {.kind = NT_BOX_LAYOUT_STACK,
                           .padding = {.left = (uint32_t)x, .top = (uint32_t)y, .right = 0, .bottom = 0},
                           .fallback = {.columns = {.min = 0, .max = 0, .bounded = false}, .rows = {.min = 0, .max = 0, .bounded = false}, .grow_columns = false, .grow_rows = false}};
    return nt_box_layout_mount(s->tree, s->stack, plain, &place, out);
}

static int screen_finish(Screen *s, NtTimeUs now, const char *dump)
{
    int status = 1;
    if (check(nt_tree_tick(s->tree, now, NT_MOTION_FULL), "tick") == NT_RESULT_OK &&
        check(nt_tree_publish(s->tree, s->size), "publish") == NT_RESULT_OK)
        status = emit(nt_tree_frame(s->tree), dump);
    nt_tree_destroy(s->tree);
    return status;
}

/* --- Cell art over mixed glyph families -------------------------------- */

typedef struct ArtSpec { const char *glyphs[6]; uint32_t fg[6], bg[6]; } ArtSpec;
static const ArtSpec under_rows[2] = {
    {{"▀", "⣕", "█", "q", "▄", " "}, {0x42b8bc, 0xc586e1, 0x6f9f4a, 0xe2d9c9, 0xffca71, 0}, {0x101319, 0x221d33, 0x0b1528, 0x31354f, 0x240b15, 0x7e2244}},
    {{"⠿", "▀", "A", "█", "⡇", "▒"}, {0x8fbbde, 0xdc6470, 0x9fb9b0, 0x2857a0, 0xe5c2a9, 0x91a78e}, {0x162c58, 0x11100e, 0x504565, 0x0b111c, 0x3a2f4c, 0x101010}},
};
static const ArtSpec over_rows[2] = {
    {{"A", "R", "F", "█", "", "▓"}, {0xe2d9c9, 0xb6a4c4, 0xae7357, 0x4dab91, 0, 0x693cc7}, {0x31354f, 0x655679, 0x11100e, 0x2a2a2a, 0, 0x100e1b}},
    {{"A", "R", "F", "█", "x", ""}, {0x9fb9b0, 0xc7bca7, 0xee7f2d, 0x42aebb, 0xffffff, 0}, {0x475e55, 0x0b1528, 0x741c27, 0x153044, 0x000000, 0}},
};

static uint32_t scalar_of(const char *utf8)
{
    return *utf8 ? decode((NtByteView){utf8, strlen(utf8)}) : 0;
}

static void art_cells(const ArtSpec rows[2], NtArtCell cells[12])
{
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 6; ++c)
            cells[r * 6 + c] = (NtArtCell){.scalar = scalar_of(rows[r].glyphs[c]), .foreground = RGB(rows[r].fg[c]), .background = RGB(rows[r].bg[c])};
}

static int scene_cell_art(double opacity, const char *dump)
{
    NtArtCell under[12], over[12];
    art_cells(under_rows, under);
    art_cells(over_rows, over);
    Screen s;
    NtNodeId a, b, node;
    const NtCellArtOptions bottom = {.art = {.cells = under, .size = {6, 2}}, .opacity = 1, .mix = {.rounding = NT_MIX_ROUND_NEAREST, .flatten = NT_FLATTEN_COVERAGE}};
    const NtCellArtOptions top = {.art = {.cells = over, .size = {6, 2}}, .opacity = opacity, .mix = {.rounding = NT_MIX_ROUND_NEAREST, .flatten = NT_FLATTEN_COVERAGE}};
    if (check(screen_open(&s, (NtCellSize){40, 12}, RGB(0x0b1528)), "screen") ||
        check(layer(&s, 2, 2, &a), "layer") || check(nt_cell_art_mount(s.tree, a, plain, &bottom, &node), "under") ||
        check(layer(&s, 3, 3, &b), "layer") || check(nt_cell_art_mount(s.tree, b, plain, &top, &node), "over"))
        return 1;
    return screen_finish(&s, 0, dump);
}

static void print_art_command(int id, const NtArtCell *cells, NtCellSize size, int x, int y, double alpha, bool first,
                              const char *layer)
{
    printf("%s{\"op\": \"cell-art\", \"id\": %d, \"width\": %u, \"height\": %u, \"x\": %d, \"y\": %d, "
           "\"alpha\": %.17g, \"layer\": \"%s\", \"cells\": [", first ? "" : ", ", id, size.columns, size.rows,
           x, y, alpha, layer);
    for (size_t i = 0; i < (size_t)size.columns * size.rows; ++i)
        printf("%s[%u, %u, %u]", i ? ", " : "", cells[i].scalar, packed(cells[i].foreground),
               packed(cells[i].background));
    printf("]}");
}


/* Art beneath or above the original text widget: a 0.3-alpha fill of
 * 0x142029 and its label, over a 0x101319 screen. */
static int scene_art_widget(bool overlay, const char *dump)
{
    NtArtCell under[12];
    art_cells(under_rows, under);
    Screen s;
    NtNodeId a, place, sized, slot, node;
    const NtCellArtOptions art = {.art = {.cells = under, .size = {6, 2}}, .opacity = 1, .mix = {.rounding = NT_MIX_ROUND_NEAREST, .flatten = NT_FLATTEN_COVERAGE}};
    const NtPanelOptions panel = {.fill = {0x14, 0x20, 0x29, 77}};
    const NtBoxLayout box = {.kind = NT_BOX_LAYOUT_STACK,
                         .fallback = {.columns = {.min = 60, .max = 60, .bounded = true}, .rows = {.min = 3, .max = 3, .bounded = true}, .grow_columns = false, .grow_rows = false}};
    const NtLabelOptions label = {.text = TEXT("Text"), .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE, .align = NT_TEXT_ALIGN_START,
                                                 .direction = NT_DIRECTION_AUTO, .tab_stop = 4, .ellipsis = false, .color = {.foreground = RGB(0x71c2bc), .background = {0, 0, 0, 0}}}};
    if (check(screen_open(&s, (NtCellSize){80, 24}, RGB(0x101319)), "screen")) return 1;
    if (!overlay && (check(layer(&s, 9, 5, &a), "layer") || check(nt_cell_art_mount(s.tree, a, plain, &art, &node), "art")))
        return 1;
    /* The original widget mixes its 0.3 fill and its text over what is
     * beneath in encoded sRGB, tinting half blocks and braille. */
    static const NtMaterialMix fill_rule = {.fill_alpha = .3, .fill = {.ink = NT_MIX_INK_TINTED}};
    static const NtMaterialMix text_rule = {0};
    static NtMaterialHook fill_hook, text_hook;
    fill_hook = (NtMaterialHook){.mix = &fill_rule};
    text_hook = (NtMaterialHook){.mix = &text_rule};
    const NtPaintHook fill_paint = nt_material_hook(&fill_hook), text_paint = nt_material_hook(&text_hook);
    if (check(layer(&s, 8, 5, &place), "layer") || check(nt_box_layout_mount(s.tree, place, plain, &box, &sized), "box") ||
        check(nt_panel_mount(s.tree, sized, plain, &panel, &slot), "slot") ||
        check(nt_tree_set_paint_hook(s.tree, slot, &fill_paint), "fill rule") ||
        check(nt_label_mount(s.tree, slot, plain, &label, &node), "label") ||
        check(nt_tree_set_paint_hook(s.tree, node, &text_paint), "text rule")) return 1;
    if (overlay && (check(layer(&s, 9, 5, &a), "layer") || check(nt_cell_art_mount(s.tree, a, plain, &art, &node), "art")))
        return 1;
    return screen_finish(&s, 0, dump);
}

/* --- Cell art on a whole screen --------------------------------------- */

/* The original screen's chrome, as examples/prompt-catalog draws it: the
 * header bar on row 0 (a label over a 0.9 mix of 0x0b1118) and the stock
 * compact prompt on the bottom rows (a 0.22 tint, a breathing caret). */
static NtResult header_fill(void *user, NtPaintContext *paint, NtCellSize size)
{
    (void)user;
    return nt_paint_mix_fill(paint, (NtCellRect){{0, 0}, size}, RGB(0x0b1118u), .9, NULL);
}

static NtResult chrome_header(Screen *s)
{
    static const NtPaintHook fill = {.before = header_fill};
    const NtLabelOptions text = {.text = TEXT("NOCTURNE | F1 Help | F6 Reader"),
                                 .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE, .align = NT_TEXT_ALIGN_START,
                                  .direction = NT_DIRECTION_AUTO, .tab_stop = 4, .ellipsis = false, .color = {.foreground = RGB(0xbcc3bbu), .background = {0, 0, 0, 0}}}};
    const NtBoxLayout band = {.kind = NT_BOX_LAYOUT_STACK,
                          .fallback = {.columns = {.min = s->size.columns, .max = s->size.columns, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = false, .grow_rows = false}};
    const NtBoxLayout inset = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = 1, .top = 0, .right = 1, .bottom = 0},
                           .fallback = {.columns = {.min = 0, .max = s->size.columns - 2, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = true, .grow_rows = false}};
    NtNodeId place, sized, inner, label;
    NtResult r = layer(s, 0, 0, &place);
    if (r == NT_RESULT_OK) r = nt_box_layout_mount(s->tree, place, plain, &band, &sized);
    if (r == NT_RESULT_OK) r = nt_box_layout_mount(s->tree, sized, plain, &inset, &inner);
    if (r == NT_RESULT_OK) r = nt_tree_set_paint_hook(s->tree, inner, &fill);
    if (r == NT_RESULT_OK) r = nt_label_mount(s->tree, inner, plain, &text, &label);
    return r;
}

static NtResult breathe(void *user, NtCaretState *caret)
{
    (void)user;
    caret->tint_alpha = caret->motion == NT_MOTION_FULL ?
        .25 + .15 * sin(fmod((double)caret->now / 12000.0, 360.0) * 3.14159265358979323846 / 180.0) : .4;
    return NT_RESULT_OK;
}

static NtResult chrome_prompt(Screen *s, NtEditor *editor, NtPromptOptions *o)
{
    *o = nt_prompt_options_default();
    o->editor = editor;
    o->flow = NT_PROMPT_MARQUEE;
    o->insets = (NtBoxInsets){.left = 2, .top = 0, .right = 1, .bottom = 0};
    o->fill = (NtTint){.color = RGB(0x0b121bu), .alpha = .22};
    o->fill_mix.ink = NT_MIX_INK_TINTED;
    o->text = (NtTint){.color = RGB(0xe4dacc), .alpha = 1};
    o->selection = (NtTint){.color = RGB(0x43637fu), .alpha = .8};
    o->caret = (NtCaretOptions){.shape = NT_CARET_TINT, .color = RGB(0xaaa0a2u), .style = breathe};
    o->min_rows = 1;
    o->max_rows = 8;
    o->labels[o->label_count++] = (NtPromptLabel){.text = TEXT(">"), .anchor = NT_PROMPT_TOP_LEFT, .max_columns = 1,
                                                  .ink = {.color = RGB(0xbbd7c5u), .alpha = 1}, .above = true};
    o->repaint_us = 20000;
    const NtBoxLayout bottom = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = 0, .top = 0, .right = 0, .bottom = 2},
                            .vertical = NT_BOX_END,
                            .fallback = {.columns = {.min = s->size.columns, .max = s->size.columns, .bounded = true}, .rows = {.min = 0, .max = 0, .bounded = false}, .grow_columns = false, .grow_rows = false}};
    NtNodeId slot, prompt;
    NtResult r = nt_box_layout_mount(s->tree, s->stack, plain, &bottom, &slot);
    if (r == NT_RESULT_OK) r = nt_prompt_mount(s->tree, slot, (NtMountOptions){.enabled = true, .focusable = true, .hit_testable = true}, o, &prompt);
    if (r == NT_RESULT_OK) r = nt_tree_tick(s->tree, 0, NT_MOTION_FULL);
    if (r == NT_RESULT_OK) r = nt_tree_publish(s->tree, s->size);
    if (r == NT_RESULT_OK) r = nt_tree_set_focus(s->tree, prompt);
    return r;
}

/* Lettering and a small art block as one screen's background (or overlay)
 * layer, under the original 0.3-alpha text widget, the header and the
 * prompt. Over time the art fades and slides as the original's cell-art
 * commands would move it: alpha 1, 0.5, 0.25 and two columns per 0.6 s. */
typedef struct ArtScreen { double alpha; int32_t shift; } ArtScreen;
static ArtScreen art_screen_at(NtTimeUs now)
{
    const int step = now >= 1200000 ? 2 : now >= 600000 ? 1 : 0;
    return (ArtScreen){step == 2 ? .25 : step == 1 ? .5 : 1, 2 * step};
}

static int scene_art_screen(bool overlay, NtTimeUs now, const char *dump)
{
    NtCellArt *letters = NULL;
    if (tdf_art("NOCTURNE", &letters)) return 1;
    NtArtCell block[12];
    art_cells(under_rows, block);
    const ArtScreen at = art_screen_at(now);
    Screen s;
    NtEditor *editor = NULL;
    static NtPromptOptions prompt;
    NtNodeId a, b, node, place, sized, slot;
    const NtCellArtOptions big = {.art = nt_cell_art_view(letters), .opacity = at.alpha, .mix = {.rounding = NT_MIX_ROUND_NEAREST, .flatten = NT_FLATTEN_COVERAGE}};
    const NtCellArtOptions small = {.art = {.cells = block, .size = {6, 2}}, .opacity = at.alpha, .mix = {.rounding = NT_MIX_ROUND_NEAREST, .flatten = NT_FLATTEN_COVERAGE}};
    static const NtMaterialMix fill_rule = {.fill_alpha = .3, .fill = {.ink = NT_MIX_INK_TINTED}};
    static const NtMaterialMix text_rule = {0};
    static NtMaterialHook fill_hook, text_hook;
    fill_hook = (NtMaterialHook){.mix = &fill_rule};
    text_hook = (NtMaterialHook){.mix = &text_rule};
    const NtPaintHook fill_paint = nt_material_hook(&fill_hook), text_paint = nt_material_hook(&text_hook);
    const NtPanelOptions panel = {.fill = RGB(0x142029)};
    const NtBoxLayout box = {.kind = NT_BOX_LAYOUT_STACK,
                         .fallback = {.columns = {.min = 40, .max = 40, .bounded = true}, .rows = {.min = 5, .max = 5, .bounded = true}, .grow_columns = false, .grow_rows = false}};
    const NtLabelOptions label = {.text = TEXT("Text over art"), .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE,
                                  .align = NT_TEXT_ALIGN_START, .direction = NT_DIRECTION_AUTO, .tab_stop = 4, .ellipsis = false, .color = {.foreground = RGB(0x71c2bc), .background = {0, 0, 0, 0}}}};
    int status = 1;
    if (check(screen_open(&s, (NtCellSize){80, 24}, RGB(0x111018)), "screen") ||
        check(nt_editor_create(NULL, (NtByteView){0}, NULL, &editor), "editor")) goto done;
    if (!overlay && (check(layer(&s, 4 + at.shift, 10, &a), "layer") ||
                     check(nt_cell_art_mount(s.tree, a, plain, &big, &node), "letters") ||
                     check(layer(&s, 30 + at.shift, 20, &b), "layer") ||
                     check(nt_cell_art_mount(s.tree, b, plain, &small, &node), "block"))) goto done;
    if (check(layer(&s, 8, 9, &place), "layer") || check(nt_box_layout_mount(s.tree, place, plain, &box, &sized), "box") ||
        check(nt_panel_mount(s.tree, sized, plain, &panel, &slot), "widget") ||
        check(nt_tree_set_paint_hook(s.tree, slot, &fill_paint), "fill rule") ||
        check(nt_label_mount(s.tree, slot, plain, &label, &node), "label") ||
        check(nt_tree_set_paint_hook(s.tree, node, &text_paint), "text rule") ||
        check(chrome_prompt(&s, editor, &prompt), "prompt") || check(chrome_header(&s), "header")) goto done;
    if (overlay && (check(layer(&s, 4 + at.shift, 10, &a), "layer") ||
                    check(nt_cell_art_mount(s.tree, a, plain, &big, &node), "letters") ||
                    check(layer(&s, 30 + at.shift, 20, &b), "layer") ||
                    check(nt_cell_art_mount(s.tree, b, plain, &small, &node), "block"))) goto done;
    for (NtTimeUs t = 0; t < now; t += 100000)
        if (check(nt_tree_tick(s.tree, t, NT_MOTION_FULL), "tick") || check(nt_tree_publish(s.tree, s.size), "publish"))
            goto done;
    status = screen_finish(&s, now, dump);
    s.tree = NULL;
done:
    if (s.tree) nt_tree_destroy(s.tree);
    nt_editor_destroy(editor);
    nt_cell_art_destroy(letters);
    return status;
}

/* --- Materials --------------------------------------------------------- */

typedef struct Track { double initial, rate, min, max, step; uint32_t period_ms; int boundary, easing; uint32_t seed; } Track;
static const char *const boundaries[] = {"clamp", "loop", "reverse", "random", "smooth-random"};
static const char *const easings[] = {"linear", "ease-in", "ease-out", "smooth", "smoother", "sine", "step"};
static const NtEasing sdk_easing[] = {NT_LINEAR, NT_EASE_IN, NT_EASE_OUT, NT_SMOOTH, NT_SMOOTHER, NT_SINE, NT_STEP_END};

typedef struct Material {
    const char *name, *space;     /* The original engine's space name. */
    NtColorSpace sdk_space;
    const char *keys;             /* Channel names in order. */
    Track channel[4];
    int stop_count;
    double stops[4][3];
    Track index;
    int color_count;
    uint32_t colors[8];
    int pattern;                  /* A pattern kind, or -1. */
    const char *palette;          /* A palettes.json id for a pattern. */
} Material;

#define FIXED(v) {(v), 0, 0, 1, 0, 1000, 0, 0, 1}
static const Material materials[] = {
    {"oklch-hue", "oklch", NT_COLOR_OKLCH, "lch", {FIXED(.76), {.08, 0, 0, .5, 0, 1000, 0, 0, 1}, {190, 90, 0, 360, 0, 1000, 1, 0, 1}}, 0, {{0}}, {0}, 0, {0}, -1, NULL},
    {"oklch-breathe", "oklch", NT_COLOR_OKLCH, "lch", {{.55, .3, .45, .9, 0, 1000, 2, 4, 1}, {.12, 0, 0, .5, 0, 1000, 0, 0, 1}, {300, 0, 0, 360, 0, 1000, 0, 0, 1}}, 0, {{0}}, {0}, 0, {0}, -1, NULL},
    {"oklab", "oklab", NT_COLOR_OKLAB, "lab", {FIXED(.72), {-.1, .1, -.15, .15, 0, 1000, 2, 0, 1}, {.05, 0, -.5, .5, 0, 1000, 0, 0, 1}}, 0, {{0}}, {0}, 0, {0}, -1, NULL},
    {"hsl", "hsl", NT_COLOR_HSL, "hsl", {{30, 120, 0, 360, 0, 1000, 1, 0, 1}, FIXED(.6), FIXED(.62)}, 0, {{0}}, {0}, 0, {0}, -1, NULL},
    {"hsv", "hsb", NT_COLOR_HSV, "hsv", {{200, -60, 0, 360, 0, 1000, 1, 3, 1}, FIXED(.5), FIXED(.9)}, 0, {{0}}, {0}, 0, {0}, -1, NULL},
    {"rgb", "rgb", NT_COLOR_SRGB, "rgb", {{.2, .5, 0, 1, 0, 1000, 2, 0, 1}, FIXED(.7), {.4, .25, .2, .9, 0, 2000, 1, 2, 1}}, 0, {{0}}, {0}, 0, {0}, -1, NULL},
    {"linear-rgb", "linear-rgb", NT_COLOR_LINEAR_SRGB, "rgb", {{.05, .3, 0, 1, 0, 1000, 2, 0, 1}, FIXED(.35), FIXED(.6)}, 0, {{0}}, {0}, 0, {0}, -1, NULL},
    {"cmyk", "cmyk", NT_COLOR_CMYK, "cmyk", {FIXED(.1), {.2, .3, 0, 1, 0, 1000, 1, 0, 1}, FIXED(.5), FIXED(.1)}, 0, {{0}}, {0}, 0, {0}, -1, NULL},
    {"indexed", "indexed", NT_COLOR_SRGB, "i", {{0, 2, 0, 64, 0, 1000, 1, 0, 1}}, 0, {{0}}, {0}, 5, {0x693cc7, 0xec509d, 0xff9966, 0x42aebb, 0x8c67d8}, -1, NULL},
    {"gradient", "oklch", NT_COLOR_OKLCH, "lch", {FIXED(.7), {.1, 0, 0, .5, 0, 1000, 0, 0, 1}, {0, 0, 0, 360, 0, 1000, 0, 0, 1}}, 3, {{.78, .12, 210}, {.7, .15, 310}, {.82, .09, 40}}, {0, .25, 0, 1, 0, 1000, 1, 0, 1}, 0, {0}, -1, NULL},
    {"random", "oklch", NT_COLOR_OKLCH, "lch", {FIXED(.74), {.1, 0, 0, .5, 0, 1000, 0, 0, 1}, {0, 2, 0, 360, 0, 1000, 3, 0, 2030}}, 0, {{0}}, {0}, 0, {0}, -1, NULL},
    {"smooth-random", "oklch", NT_COLOR_OKLCH, "lch", {FIXED(.74), {.1, 0, 0, .5, 0, 1000, 0, 0, 1}, {0, 2, 0, 360, 0, 1000, 4, 0, 7}}, 0, {{0}}, {0}, 0, {0}, -1, NULL},
    {"pattern-solid", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_SOLID, "black-creme"},
    {"pattern-linear", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_LINEAR, "neon-dreams"},
    {"pattern-diagonal", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_DIAGONAL, "molten-lava"},
    {"pattern-wave", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_WAVE, "saas-blue"},
    {"pattern-rotating-linear", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_ROTATING_LINEAR, "rainbow-bright"},
    {"pattern-plasma", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_PLASMA, "smart-dark"},
    {"pattern-concentric", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_CONCENTRIC, "copper"},
    {"pattern-moire", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_MOIRE, "lavender-hush"},
    {"pattern-aurora", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_AURORA, "aurora"},
    {"pattern-interference", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_INTERFERENCE, "vapor"},
    {"pattern-chevrons", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_CHEVRONS, "primary-kitsch"},
    {"pattern-diamond", NULL, 0, NULL, {{0}}, 0, {{0}}, {0}, 0, {0}, PATTERN_DIAMOND, "gold"},
};
static const char *const pattern_names[] = {"solid", "linear", "diagonal", "wave", "rotating-linear", "plasma",
                                            "concentric", "moire", "aurora", "interference", "chevrons", "diamond"};

static const Material *find_material(const char *name)
{
    for (size_t i = 0; i < sizeof materials / sizeof *materials; ++i)
        if (!strcmp(materials[i].name, name)) return &materials[i];
    return NULL;
}

static NtPaintTrack sdk_track(Track t)
{
    return (NtPaintTrack){.initial = t.initial, .step = t.step, .rate = t.rate, .minimum = t.min, .maximum = t.max, .period_us = (NtTimeUs)t.period_ms * 1000,
                          .boundary = (NtPaintBoundary)t.boundary, .easing = sdk_easing[t.easing], .seed = t.seed, .math = &table};
}

static void print_track(Track t)
{
    printf("{\"initial\": %.17g, \"rate\": %.17g, \"min\": %.17g, \"max\": %.17g, \"step\": %.17g, \"periodMs\": %u, "
           "\"boundary\": \"%s\", \"easing\": \"%s\", \"seed\": %u}", t.initial, t.rate, t.min, t.max, t.step,
           t.period_ms, boundaries[t.boundary], easings[t.easing], t.seed);
}

/* A pattern's palette, base and ink from a named palette. */
static int load_pattern(const Material *m, const char *palettes_path, SourcePattern *out)
{
    source_pattern_defaults(out);
    out->kind = (uint32_t)m->pattern;
    out->period_ms = 3000;
    out->brightness_milli = 1000;
    out->saturation_milli = 1000;
    if (!palettes_path) {
        fputs("asset_lab: pattern materials need --palettes FILE (the original palettes.json)\n", stderr);
        return 1;
    }
    FILE *file = fopen(palettes_path, "rb");
    static char text[1 << 20];
    const size_t length = file ? fread(text, 1, sizeof text, file) : 0;
    if (file) fclose(file);
    NtPaletteSet *set = NULL;
    NtNamedPalette palette;
    if (check(nt_palette_set_decode_json((NtByteView){text, length}, NULL, NULL, &set), "palettes") ||
        check(nt_palette_set_find(set, (NtByteView){m->palette, strlen(m->palette)}, &palette), m->palette)) {
        nt_palette_set_destroy(set);
        return 1;
    }
    out->palette_count = (uint32_t)(palette.colors.count > 32 ? 32 : palette.colors.count);
    for (uint32_t i = 0; i < out->palette_count; ++i) out->palette[i] = packed(palette.colors.colors[i]);
    out->base_rgb = packed(palette.background);
    nt_palette_set_destroy(set);
    return 0;
}

static void print_material_command(const Material *m, const SourcePattern *pattern)
{
    if (m->pattern >= 0) {
        printf("{\"op\": \"material\", \"id\": 2, \"pattern\": {\"kind\": \"%s\", \"periodMs\": %u, \"baseRgb\": %u, "
               "\"brightnessMilli\": %d, \"saturationMilli\": %d, \"palette\": [", pattern_names[m->pattern],
               pattern->period_ms, pattern->base_rgb, pattern->brightness_milli, pattern->saturation_milli);
        for (uint32_t i = 0; i < pattern->palette_count; ++i) printf("%s%u", i ? ", " : "", pattern->palette[i]);
        printf("]}}");
        return;
    }
    printf("{\"op\": \"material\", \"id\": 2, \"space\": \"%s\", \"channels\": {", m->space);
    const size_t keys = strlen(m->keys);
    for (size_t k = 0; k < keys; ++k) {
        printf("%s\"%c\": ", k ? ", " : "", m->keys[k]);
        print_track(m->channel[k]);
    }
    printf("}");
    if (m->stop_count) {
        printf(", \"gradient\": [");
        for (int i = 0; i < m->stop_count; ++i)
            printf("%s[%.17g, %.17g, %.17g]", i ? ", " : "", m->stops[i][0], m->stops[i][1], m->stops[i][2]);
        printf("], \"index\": ");
        print_track(m->index);
    }
    if (m->color_count) {
        printf(", \"colors\": [");
        for (int i = 0; i < m->color_count; ++i) printf("%s%u", i ? ", " : "", m->colors[i]);
        printf("]");
    }
    printf("}");
}

/* The original widget atlas screen: 80 x 24, a 0.3-alpha widget fill. */
static const char widget_screen[] =
    "{\"op\": \"resize\", \"width\": 80, \"height\": 24}, "
    "{\"op\": \"environment\", \"style\": \"solid\", \"background\": 1053465, \"stars\": 0}";

/* The SDK's own pattern fields, set from the original pattern's
 * parameters where the field has the same geometry: solid, linear,
 * concentric (radial), diamond and chevrons. Distances become cells per
 * cycle, the 1024-step phase a looping tween and the palette a repeating
 * smoothstep ramp in encoded sRGB. Returns false for the other kinds. */
static bool pattern_as_data(const SourcePattern *c, NtPaint *paint, NtTween *phase, NtRgba colors[32])
{
    static const int kinds[] = {PATTERN_LINEAR, PATTERN_CONCENTRIC, PATTERN_DIAMOND, PATTERN_CHEVRONS};
    static const NtPaintPattern fields[] = {NT_PAINT_LINEAR, NT_PAINT_RADIAL, NT_PAINT_DIAMOND, NT_PAINT_CHEVRONS};
    if (c->kind == PATTERN_SOLID) {
        *paint = (NtPaint){.kind = NT_PAINT_SOLID, .opacity = 1};
        paint->content.solid = nt_color_from_rgba(RGB(c->base_rgb));
        return true;
    }
    int k = -1;
    for (int i = 0; i < 4; ++i) if ((int)c->kind == kinds[i]) k = i;
    if (k < 0) return false;
    for (uint32_t i = 0; i < c->palette_count; ++i) colors[i] = RGB(c->palette[i]);
    *phase = (NtTween){.from = 0, .to = 1, .duration_us = (uint64_t)c->period_ms * 1000, .delay_us = 0, .easing = NT_LINEAR, .repeat = NT_LOOP};
    const double cells = c->scale_q8 / 256.0, aspect = c->cell_aspect_milli / 1000.0;
    const bool focused = k == 1 || k == 2;
    *paint = (NtPaint){.kind = NT_PAINT_PALETTE, .opacity = 1};
    paint->field = (NtPaintField){.pattern = fields[k], .origin_x = focused ? c->focus_x_q8 / 256.0 : -c->origin_x_cells,
                                  .origin_y = focused ? c->focus_y_q8 / 256.0 : -c->origin_y_cells, .scale_x = cells, .scale_y = cells / aspect,
                                  .angle_degrees = 0, .rotation = NT_PAINT_FIXED, .rotation_period_us = 0, .swing_degrees = 0, .reverse_rotation = false, .phase = c->phase_1024 / 1024.0, .wave_amplitude = 0, .phase_track = phase};
    paint->content.palette = (NtPaletteRamp){.palette = {.colors = colors, .count = c->palette_count}, .filter = NT_PALETTE_LINEAR, .address = NT_PAINT_REPEAT,
        .interpolation = {.space = NT_COLOR_SRGB, .gamut = NT_GAMUT_CLIP, .hue = NT_HUE_SHORTER, .alpha = NT_ALPHA_STRAIGHT}, .easing = NT_SMOOTH};
    return true;
}

static int scene_material(const Material *m, bool rule, bool data, NtTimeUs now, const char *palettes,
                          const char *dump)
{
    static SourcePattern pattern;
    static NtTween phase;
    static NtRgba ramp[32];
    NtPaint paint = {.opacity = 1};
    NtColor stops[4];
    NtRgba colors[8];
    NtRgbaConversion conversion = {.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_ENCODED, .chroma_steps = 16, .math = &table};
    if (m->pattern >= 0) {
        if (load_pattern(m, palettes, &pattern)) return 1;
        paint.kind = NT_PAINT_SAMPLER;
        paint.content.sampler = (NtPaintSampler){.sample = source_pattern_paint, .user = &pattern};
        if (data && !pattern_as_data(&pattern, &paint, &phase, ramp)) {
            fprintf(stderr, "asset_lab: %s has no SDK field of the same geometry\n", m->name);
            return 2;
        }
    } else {
        paint.kind = NT_PAINT_CHANNELS;
        NtPaintChannels *c = &paint.content.channels;
        c->space = m->sdk_space;
        for (size_t k = 0; k < strlen(m->keys); ++k) c->channel[k] = sdk_track(m->channel[k]);
        if (m->stop_count) {
            for (int i = 0; i < m->stop_count; ++i)
                stops[i] = (NtColor){.space = m->sdk_space, .channel = {m->stops[i][0], m->stops[i][1], m->stops[i][2], 0}, .alpha = 1};
            c->stops = stops;
            c->stop_count = (size_t)m->stop_count;
            c->stop_position = sdk_track(m->index);
        }
        if (m->color_count) {
            for (int i = 0; i < m->color_count; ++i) colors[i] = RGB(m->colors[i]);
            c->palette = (NtPaletteView){.colors = colors, .count = (size_t)m->color_count};
        }
        /* The original engine rounded OKLab, OKLCH and linear light to the
         * nearest byte in linear light, after 16 chroma bisection steps. */
        if (m->sdk_space == NT_COLOR_OKLCH || m->sdk_space == NT_COLOR_OKLAB || m->sdk_space == NT_COLOR_LINEAR_SRGB)
            conversion.rounding = NT_QUANTIZE_LINEAR;
    }
    Screen s;
    NtNodeId place, slot, node;
    const NtRgba fill = RGB(0x11171e), ink = RGB(0x71c2bc);
    const NtPanelOptions panel = {.fill = fill};
    if (check(screen_open(&s, (NtCellSize){80, 24}, RGB(0x101319)), "screen") ||
        check(layer(&s, 8, 5, &place), "layer")) return 1;
    const NtBoxLayout box = {.kind = NT_BOX_LAYOUT_STACK,
                         .fallback = {.columns = {.min = 60, .max = 60, .bounded = true}, .rows = {.min = 3, .max = 3, .bounded = true}, .grow_columns = false, .grow_rows = false}};
    NtNodeId sized;
    if (check(nt_box_layout_mount(s.tree, place, plain, &box, &sized), "box") ||
        check(nt_panel_mount(s.tree, sized, plain, &panel, &slot), "slot")) return 1;
    static NtMaterialHook hook;
    hook = (NtMaterialHook){.ink = &paint, .origin = {8, 5}, .conversion = conversion};
    if (rule) {
        const NtRuleOptions options = {.color = {.foreground = ink, .background = fill}, .pattern = nt_glyph_pattern("─·_‾-━", 150000)};
        const NtPaintHook paint_hook = nt_material_hook(&hook);
        if (check(nt_rule_mount(s.tree, slot, plain, options, &node), "rule") ||
            check(nt_tree_set_paint_hook(s.tree, node, &paint_hook), "hook")) return 1;
    } else {
        /* The hook recolors the label's text as the tree paints it, on the
         * hook's repaint cadence: the label carries no color of its own. */
        const NtLabelOptions label = {.text = TEXT("Text"), .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE, .align = NT_TEXT_ALIGN_START,
                                                     .direction = NT_DIRECTION_AUTO, .tab_stop = 4, .ellipsis = false, .color = {.foreground = ink, .background = fill}}};
        const NtPaintHook paint_hook = nt_material_hook(&hook);
        if (check(nt_label_mount(s.tree, slot, plain, &label, &node), "label") ||
            check(nt_tree_set_paint_hook(s.tree, node, &paint_hook), "hook")) return 1;
    }
    /* Run the tree from zero, so the frame is what a live tree shows at now. */
    for (NtTimeUs t = 0; t < now; t += 100000)
        if (check(nt_tree_tick(s.tree, t, NT_MOTION_FULL), "tick") || check(nt_tree_publish(s.tree, s.size), "publish"))
            return 1;
    return screen_finish(&s, now, dump);
}

/* --- TheDraw and TrueType ---------------------------------------------- */

static unsigned char font_bytes[1 << 16];

static int tdf_art(const char *text, NtCellArt **out)
{
    const size_t n = lab_tdf_font(font_bytes, sizeof font_bytes);
    NtTdfFontSet *set;
    if (!n || check(nt_tdf_decode((NtByteView){(const char *)font_bytes, n}, NULL, &set), "tdf")) return 1;
    const NtTdfTextOptions options = {.font = 0};
    const NtResult r = nt_tdf_render(set, (NtByteView){text, strlen(text)}, &options, NULL, out);
    nt_tdf_destroy(set);
    return check(r, "lettering") != NT_RESULT_OK;
}

/* TrueType text on a braille canvas, read back as cell art. */
static const char *font_path;   /* --font: draw with this file instead of the lab font. */

static int ttf_art(const char *text, NtCanvas **keep, NtCellArt **out)
{
    size_t n = 0;
    if (font_path) {
        FILE *f = fopen(font_path, "rb");
        if (f) { n = fread(font_bytes, 1, sizeof font_bytes, f); fclose(f); }
    } else {
        n = lab_ttf_font(font_bytes, sizeof font_bytes);
    }
    NtOutlineFont *font;
    if (!n || check(nt_outline_font_decode((NtByteView){(const char *)font_bytes, n}, NULL, &font), "ttf")) return 1;
    NtOutlineTextOptions o = {.size = 32, .x = 2, .y = 34, .ink = {.color = RGB(0xe2d9c9), .owner = 1, .composite = NULL}, .kerning = true};
    double width;
    NtCanvas *canvas = NULL;
    NtFrame *frame = NULL;
    int status = 1;
    if (check(nt_outline_text_measure(font, (NtByteView){text, strlen(text)}, &o, &width), "measure") == NT_RESULT_OK &&
        check(nt_canvas_create(NULL, (NtCellSize){(uint32_t)width + 4, 40}, &canvas), "canvas") == NT_RESULT_OK &&
        check(nt_canvas_clear(canvas, RGB(0x0b1528)), "clear") == NT_RESULT_OK &&
        check(nt_outline_text_draw(font, canvas, (NtByteView){text, strlen(text)}, &o, NULL), "draw") == NT_RESULT_OK &&
        check(nt_canvas_render(canvas, NT_SAMPLE_BRAILLE, NULL, &frame), "render") == NT_RESULT_OK) {
        const NtCellSize size = nt_frame_size(frame);
        NtCellArt *art;
        if (check(nt_cell_art_create(NULL, size, &art), "art") == NT_RESULT_OK) {
            status = 0;
            for (int32_t y = 0; y < (int32_t)size.rows && !status; ++y)
                for (int32_t x = 0; x < (int32_t)size.columns && !status; ++x) {
                    NtCellView cell;
                    status = nt_frame_cell(frame, (NtCellPoint){x, y}, &cell) != NT_RESULT_OK;
                    const uint32_t scalar = cell.glyph.count ? decode(cell.glyph) : ' ';
                    NtRgba fg = cell.style.foreground, bg = cell.style.background;
                    fg.alpha = bg.alpha = 255;
                    if (!status) status = nt_cell_art_set(art, (NtCellPoint){x, y}, (NtArtCell){.scalar = scalar, .foreground = fg, .background = bg}) != NT_RESULT_OK;
                }
            if (status) nt_cell_art_destroy(art); else *out = art;
        }
    }
    nt_frame_destroy(frame);
    if (keep && !status) *keep = canvas; else nt_canvas_destroy(canvas);
    nt_outline_font_destroy(font);
    return status;
}

static int scene_art(NtCellArt *art, NtCellSize size, const char *dump)
{
    Screen s;
    NtNodeId place, node;
    const NtCellArtOptions options = {.art = nt_cell_art_view(art), .opacity = 1, .mix = {.rounding = NT_MIX_ROUND_NEAREST, .flatten = NT_FLATTEN_COVERAGE}};
    int status = 1;
    if (!check(screen_open(&s, size, RGB(0x0b1528)), "screen") && !check(layer(&s, 2, 2, &place), "layer") &&
        !check(nt_cell_art_mount(s.tree, place, plain, &options, &node), "art"))
        status = screen_finish(&s, 0, dump);
    nt_cell_art_destroy(art);
    return status;
}

static NtCellSize art_screen(const NtCellArt *art)
{
    const NtCellSize a = nt_cell_art_view(art).size;
    return (NtCellSize){a.columns + 4, a.rows + 8};   /* clear of the original's status and prompt rows */
}

/* --- Palettes ---------------------------------------------------------- */

static int scene_palettes(const char *path, const char *dump)
{
    FILE *file = fopen(path, "rb");
    static char text[1 << 20];
    const size_t length = file ? fread(text, 1, sizeof text, file) : 0;
    if (file) fclose(file);
    NtPaletteSet *set;
    if (check(nt_palette_set_decode_json((NtByteView){text, length}, NULL, NULL, &set), "palettes")) return 1;
    const size_t count = nt_palette_set_count(set);
    Screen s;
    if (check(screen_open(&s, (NtCellSize){72, (uint32_t)count + 2}, RGB(0x0b1528)), "screen")) return 1;
    for (size_t i = 0; i < count; ++i) {
        NtNamedPalette p;
        nt_palette_set_entry(set, i, &p);
        NtNodeId place, node;
        const NtLabelOptions name = {.text = p.id, .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE, .align = NT_TEXT_ALIGN_START,
                                            .direction = NT_DIRECTION_AUTO, .tab_stop = 4, .ellipsis = false, .color = {.foreground = p.ink, .background = p.background}}};
        if (check(layer(&s, 1, (int32_t)i + 1, &place), "layer") || check(nt_label_mount(s.tree, place, plain, &name, &node), "name"))
            return 1;
        for (size_t c = 0; c < p.colors.count && c < 8; ++c) {
            NtNodeId swatch;
            const NtPanelOptions fill = {.fill = p.colors.colors[c]};
            const NtBoxLayout box = {.kind = NT_BOX_LAYOUT_STACK,
                         .fallback = {.columns = {.min = 5, .max = 5, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = false, .grow_rows = false}};
            NtNodeId sized;
            if (check(layer(&s, 20 + 6 * (int32_t)c, (int32_t)i + 1, &place), "layer") ||
                check(nt_box_layout_mount(s.tree, place, plain, &box, &sized), "box") ||
                check(nt_panel_mount(s.tree, sized, plain, &fill, &swatch), "swatch")) return 1;
        }
    }
    const int status = screen_finish(&s, 0, dump);
    nt_palette_set_destroy(set);
    return status;
}

/* --- Old-engine commands ----------------------------------------------- */

static int print_old(int argc, char **argv)
{
    if (argc >= 4 && !strcmp(argv[2], "cell-art")) {
        NtArtCell under[12], over[12];
        art_cells(under_rows, under);
        art_cells(over_rows, over);
        printf("[{\"op\": \"resize\", \"width\": 40, \"height\": 12}, "
               "{\"op\": \"environment\", \"style\": \"solid\", \"background\": %u, \"stars\": 0}, ", 0x0b1528u);
        print_art_command(1, under, (NtCellSize){6, 2}, 2, 2, 1, true, "overlay");
        print_art_command(2, over, (NtCellSize){6, 2}, 3, 3, atof(argv[3]), false, "overlay");
        printf("]\n");
        return 0;
    }
    if (argc >= 5 && !strcmp(argv[2], "art-screen")) {
        const bool overlay = !strcmp(argv[3], "overlay");
        const ArtScreen at = art_screen_at((NtTimeUs)strtoull(argv[4], NULL, 10));
        NtCellArt *letters = NULL;
        if (tdf_art("NOCTURNE", &letters)) return 1;
        NtArtCell block[12];
        art_cells(under_rows, block);
        const NtCellArtView v = nt_cell_art_view(letters);
        const char *where = overlay ? "overlay" : "background";
        printf("[{\"op\": \"resize\", \"width\": 80, \"height\": 24}, "
               "{\"op\": \"environment\", \"style\": \"solid\", \"stars\": 0}, ");
        print_art_command(1, v.cells, v.size, 4 + at.shift, 10, at.alpha, true, where);
        print_art_command(2, block, (NtCellSize){6, 2}, 30 + at.shift, 20, at.alpha, false, where);
        printf(", {\"op\": \"widget\", \"id\": 1, \"kind\": \"text\", \"x\": 8, \"y\": 9, \"width\": 40, "
               "\"height\": 5, \"text\": \"Text over art\", \"alpha\": 0.3}]\n");
        nt_cell_art_destroy(letters);
        return 0;
    }
    if (argc >= 4 && !strcmp(argv[2], "art-widget")) {
        NtArtCell under[12];
        art_cells(under_rows, under);
        const bool overlay = !strcmp(argv[3], "overlay");
        printf("[%s, ", widget_screen);
        if (!overlay) print_art_command(1, under, (NtCellSize){6, 2}, 9, 5, 1, true, overlay ? "overlay" : "background"), printf(", ");
        printf("{\"op\": \"widget\", \"id\": 1, \"kind\": \"text\", \"x\": 8, \"y\": 5, \"width\": 60, \"height\": 3, "
               "\"text\": \"Text\", \"alpha\": 0.3}");
        if (overlay) printf(", "), print_art_command(1, under, (NtCellSize){6, 2}, 9, 5, 1, true, overlay ? "overlay" : "background");
        printf("]\n");
        return 0;
    }
    if (argc >= 4 && !strcmp(argv[2], "material")) {
        const Material *m = find_material(argv[3]);
        SourcePattern pattern;
        const char *palettes = option(argc, argv, "--palettes"), *widget = option(argc, argv, "--widget");
        const bool rule = widget ? !strcmp(widget, "rule") : m->pattern >= 0;
        if (!m || (m->pattern >= 0 && load_pattern(m, palettes, &pattern))) return 2;
        printf("[%s, ", widget_screen);
        print_material_command(m, &pattern);
        printf(", {\"op\": \"widget\", \"id\": 1, \"kind\": \"%s\", \"x\": 8, \"y\": 5, \"width\": 60, \"height\": 3, "
               "\"text\": \"Text\", \"value\": 0.35, \"min\": 0, \"max\": 1, \"data\": [0.15, 0.8, 0.35, 0.65], "
               "\"alpha\": 0.3}]\n", rule ? "rule" : "text");
        return 0;
    }
    if (argc >= 4 && (!strcmp(argv[2], "tdf") || !strcmp(argv[2], "ttf"))) {
        NtCellArt *art = NULL;
        if (!strcmp(argv[2], "tdf") ? tdf_art(argv[3], &art) : ttf_art(argv[3], NULL, &art)) return 1;
        const NtCellArtView v = nt_cell_art_view(art);
        const NtCellSize screen = art_screen(art);
        printf("[{\"op\": \"resize\", \"width\": %u, \"height\": %u}, "
               "{\"op\": \"environment\", \"style\": \"solid\", \"background\": %u, \"stars\": 0}, ",
               screen.columns, screen.rows, 0x0b1528u);
        print_art_command(1, v.cells, v.size, 2, 2, 1, true, "overlay");
        printf("]\n");
        nt_cell_art_destroy(art);
        return 0;
    }
    return 2;
}

static int write_file(const char *path, size_t (*build)(unsigned char *, size_t))
{
    const size_t n = build(font_bytes, sizeof font_bytes);
    FILE *f = fopen(path, "wb");
    const int ok = n && f && fwrite(font_bytes, 1, n, f) == n;
    if (f && fclose(f)) return 1;
    return ok ? 0 : 1;
}

static int coverage(const char *text)
{
    NtCanvas *canvas = NULL;
    NtCellArt *art = NULL;
    if (ttf_art(text, &canvas, &art)) return 1;
    nt_cell_art_destroy(art);
    const NtCellSize size = nt_canvas_size(canvas);
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtCanvasPixel p;
            nt_canvas_pixel(canvas, (NtCellPoint){x, y}, &p);
            if (p.covered && packed(p.color) == 0xe2d9c9) printf("%d %d\n", x, y);
        }
    nt_canvas_destroy(canvas);
    return 0;
}

static int oklch(void)
{
    double l, c, h;
    while (scanf("%lf %lf %lf", &l, &c, &h) == 3) {
        NtRgba o = {0};
        nt_color_to_rgba_with((NtColor){.space = NT_COLOR_OKLCH, .channel = {l, c, h, 0}, .alpha = 1},
                              (NtRgbaConversion){.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_LINEAR, .chroma_steps = 16, .math = &table}, &o);
        printf("%u\n", packed(o));
    }
    return 0;
}

static const char *option(int argc, char **argv, const char *name)
{
    for (int i = 1; i + 1 < argc; ++i) if (!strcmp(argv[i], name)) return argv[i + 1];
    return NULL;
}

int main(int argc, char **argv)
{
    source_pattern_init();
    font_path = option(argc, argv, "--font");
    const char *dump = option(argc, argv, "--dump"), *palettes = option(argc, argv, "--palettes");
    const char *mode = argc > 1 ? argv[1] : "all";
    if (!strcmp(mode, "art-screen") && argc >= 4)
        return scene_art_screen(!strcmp(argv[2], "overlay"), (NtTimeUs)strtoull(argv[3], NULL, 10), dump);
    if (!strcmp(mode, "art-widget") && argc >= 3) return scene_art_widget(!strcmp(argv[2], "overlay"), dump);
    if (!strcmp(mode, "cell-art") && argc >= 3) return scene_cell_art(atof(argv[2]), dump);
    if (!strcmp(mode, "material") && argc >= 4) {
        const Material *m = find_material(argv[2]);
        if (!m) { fprintf(stderr, "asset_lab: unknown material %s\n", argv[2]); return 2; }
        const char *widget = option(argc, argv, "--widget");
        const bool rule = widget ? !strcmp(widget, "rule") : m->pattern >= 0;
        bool data = false;
        for (int i = 4; i < argc; ++i) data |= !strcmp(argv[i], "--data");
        return scene_material(m, rule, data, (NtTimeUs)strtoull(argv[3], NULL, 10), palettes, dump);
    }
    if ((!strcmp(mode, "tdf") || !strcmp(mode, "ttf")) && argc >= 3) {
        NtCellArt *art = NULL;
        if (!strcmp(mode, "tdf") ? tdf_art(argv[2], &art) : ttf_art(argv[2], NULL, &art)) return 1;
        return scene_art(art, art_screen(art), dump);
    }
    if (!strcmp(mode, "palettes") && argc >= 3) return scene_palettes(argv[2], dump);
    if (!strcmp(mode, "materials")) {
        for (size_t i = 0; i < sizeof materials / sizeof *materials; ++i) puts(materials[i].name);
        return 0;
    }
    if (!strcmp(mode, "old")) return print_old(argc, argv);
    if (!strcmp(mode, "write-tdf") && argc >= 3) return write_file(argv[2], lab_tdf_font);
    if (!strcmp(mode, "write-ttf") && argc >= 3) return write_file(argv[2], lab_ttf_font);
    if (!strcmp(mode, "coverage") && argc >= 3) return coverage(argv[2]);
    if (!strcmp(mode, "oklch")) return oklch();
    if (!strcmp(mode, "all")) {
        NtCellArt *art = NULL;
        int status = tdf_art("NOCTURNE", &art) || scene_art(art, art_screen(art), NULL);
        art = NULL;
        status |= ttf_art("ARF", NULL, &art) || scene_art(art, art_screen(art), NULL);
        status |= scene_cell_art(.5, NULL);
        for (size_t i = 0; i < sizeof materials / sizeof *materials; ++i)
            if (materials[i].pattern < 0 || palettes) status |= scene_material(&materials[i], materials[i].pattern >= 0, false, 1200000, palettes, NULL);
        if (palettes) status |= scene_palettes(palettes, NULL);
        return status;
    }
    fputs("usage: asset_lab [cell-art OPACITY | material NAME TIME_US | tdf TEXT | ttf TEXT | palettes FILE |\n"
          "                  materials | old SCENE ... | write-tdf PATH | write-ttf PATH | coverage TEXT | oklch]\n"
          "                 [--palettes FILE] [--dump PATH]\n", stderr);
    return 2;
}
