#ifndef NOCTURNE_PROMPT_MATERIAL_H
#define NOCTURNE_PROMPT_MATERIAL_H

#include <nocturne/prompt.h>
#include <nocturne/shade.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Prompt materials ---------------------------------------------------
 *
 * A prompt material is a whole prompt surface as data: an animated field
 * behind everything, drawn at cell, half-block, shade or braille
 * resolution; twinkling stars over it; a layout of labels and instruments
 * around an input row; the input row's ink, scrim, selection, typing
 * effects and cursor; and a hue that steps along marks, frames, bars and
 * typed text. 16 stock materials are selected by name
 * (nt_prompt_material_stock); every member of the record may then be
 * changed, and every formula replaced (field, star, hue, the input row).
 * nt_prompt_surface_mount draws a material over a node at any size;
 * nt_prompt_material_shade draws its field and stars as any cell shade.
 *
 * The arithmetic is integer: colors are 0xRRGGBB bytes, shares are
 * thousandths (permille), times whole milliseconds, a turn of every phase
 * is 1024 steps of a pinned sine table, and a position is in 1024ths of a
 * cell. The same record therefore draws the same cells on every platform.
 *
 * The field at a point (x, y) of an area at time t (ms; zero when motion is
 * off or reduced):
 *   SOLID     base.
 *   LINEAR    u = X + p, where X = (x + origin_x) / scale steps,
 *             Y = (y + origin_y) * aspect / 1000 / scale, and p the phase:
 *             (t mod period) * 1024 / period + phase * 1024 / 360.
 *   DIAGONAL  u = (X cos a + Y sin a) + p at angle a.
 *   WAVE      u = X + sin(Y + p) * wave_amplitude / 1300 + p.
 *   ROTATION  u = X cos p + Y sin p: the gradient turns once a period.
 *   PLASMA    u = (sum of four sines of X + p, Y - p, (X + Y) / 2 + 2p and
 *             the radius of (X mod 8192, Y mod 8192) - 3p, + 4000) * 1024 /
 *             8000 + p, with an integer square root.
 * u selects a color: PALETTE wraps u through the palette's stops, mixing
 * linearly between neighbours (1024 steps a turn); HUE_WHEEL is the HSV hue
 * u * 360 / 1024 + base_hue at saturation 1 and value 0.8; RGB_SINE is
 * 30 + 95 (1 + sin(u + k)) for k = 0, 1/3, 2/3 of a turn. The color is
 * desaturated toward its luma by `saturation`, mixed over base by
 * `brightness`, and grained by a hashed -8..8 times grain / 1000 per cell.
 *
 * Bands: with `bands` set (as the stock materials drawn around a prompt
 * have it) rows fall off from the focus row: at distance d the saturation and brightness are
 * multiplied d times by row_saturation and row_brightness thousandths, and
 * the period divided d times by row_speed thousandths (so a row_speed under
 * 1000 slows the rows away from the prompt), never below 1 ms.
 *
 * Stars: a cell whose seeded hash lands under star_density thousandths
 * holds a star with its own period (star_period_ms plus a hashed share of
 * star_period_range_ms) and phase. It is lit for star_duty of the period,
 * rising over star_attack of that by a smoothstep and falling over the
 * rest; its amount is star_floor + (1000 - star_floor) * envelope, scaled
 * by star_peak, and at 8 thousandths or more it draws a glyph of its set
 * in a hashed star_palette color mixed over the cell by the amount. */

typedef enum NtPromptMaterialEffect {
    NT_PROMPT_MATERIAL_SOLID, NT_PROMPT_MATERIAL_LINEAR, NT_PROMPT_MATERIAL_DIAGONAL, NT_PROMPT_MATERIAL_WAVE,
    NT_PROMPT_MATERIAL_ROTATION, NT_PROMPT_MATERIAL_PLASMA
} NtPromptMaterialEffect;
typedef enum NtPromptMaterialColor {
    NT_PROMPT_MATERIAL_PALETTE, NT_PROMPT_MATERIAL_HUE_WHEEL, NT_PROMPT_MATERIAL_RGB_SINE
} NtPromptMaterialColor;
/* How a cell shows the field:
 *   CELL        the field at the cell's top left corner is the background.
 *   UPPER_HALF  an upper half block: the field a quarter of the way down
 *               is its ink, three quarters down its background.
 *   LEFT_HALF   the same across the cell, as a left half block.
 *   SHADE       a light or medium shade in a three-cell diagonal dither,
 *               inked with foreground mixed 130 thousandths over the field.
 *   BRAILLE     eight samples at the dots' centres; a dot is raised where
 *               the sample's mean channel exceeds base's by its threshold
 *               (5 41 / 57 21 / 29 61 / 45 13 by row, left then right),
 *               inked with foreground mixed 250 thousandths over the field
 *               at the corner, which is the background. */
typedef enum NtPromptMaterialPixels {
    NT_PROMPT_PIXELS_CELL, NT_PROMPT_PIXELS_UPPER_HALF, NT_PROMPT_PIXELS_LEFT_HALF, NT_PROMPT_PIXELS_SHADE,
    NT_PROMPT_PIXELS_BRAILLE
} NtPromptMaterialPixels;
/* What surrounds the field (nt_prompt_surface_mount):
 *   FIELD     the field alone.
 *   PROMPT    a mark and the input row on the focus row, x = 5 cells in
 *             (0 when 12 columns or fewer), with muted labels two rows
 *             above and below it and at the top and bottom when there is
 *             room (more than 8 rows).
 *   CONTROLS  a framed playground of at least 64 x 26 (smaller falls back
 *             to PROMPT): a six-row menu with the `selection` row lit in
 *             its hue, a divider, a live value as a number and an
 *             eighth-block bar, a half-cell rail, a braille interference
 *             graph (27 rows or more; a dotted bar otherwise), and a framed
 *             input row near the bottom. With `modal` everything is dimmed
 *             and a framed panel of the field holds a title, a line, a
 *             dotted bar and two buttons.
 *   RIBBON    a centred input row whose characters each take the next hue,
 *             under a title, with a hue wave of half blocks across the
 *             bottom twelve rows (more than 12 rows).
 *   SCOPE     a framed braille interference graph, a bar and the value
 *             (at least 8 x 8). No input row. */
typedef enum NtPromptMaterialLayout {
    NT_PROMPT_LAYOUT_FIELD, NT_PROMPT_LAYOUT_PROMPT, NT_PROMPT_LAYOUT_CONTROLS, NT_PROMPT_LAYOUT_RIBBON,
    NT_PROMPT_LAYOUT_SCOPE
} NtPromptMaterialLayout;
/* The input row's cursor: a left half block, a lower eighth, a vertical
 * bar, or a braille dot orbiting the cell every 100 ms (its first dot when
 * motion is off). Each glows in hue 0 mixed over base by 650 to 1000
 * thousandths on a 2.4 s sine. */
typedef enum NtPromptMaterialCursor {
    NT_PROMPT_CURSOR_BLOCK, NT_PROMPT_CURSOR_UNDERLINE, NT_PROMPT_CURSOR_BAR, NT_PROMPT_CURSOR_ORBIT
} NtPromptMaterialCursor;
/* Star glyphs: a mix of braille dots, middle dots and stars; braille
 * dots; punctuation; mathematical dots and stars; or `glyphs` (none: the
 * mix). A glyph outside ASCII, box drawing, block elements and braille,
 * other than the dots of these sets, draws as '?'. */
typedef enum NtPromptMaterialStarGlyphs {
    NT_PROMPT_STARS_MIXED, NT_PROMPT_STARS_BRAILLE, NT_PROMPT_STARS_PUNCTUATION, NT_PROMPT_STARS_MATH,
    NT_PROMPT_STARS_CUSTOM
} NtPromptMaterialStarGlyphs;

enum { NT_PROMPT_MATERIAL_COLORS = 8, NT_PROMPT_MATERIAL_GLYPHS = 32 };

/* The text a layout draws besides the input row, by layout. Each is drawn
 * as given, one line; an empty caption draws nothing. The stock materials
 * share one set (nt_prompt_material_stock fills it).
 *   PROMPT    MARK before the row; TITLE at the top, ABOVE and BELOW two
 *             rows from the row, FOOTER at the bottom.
 *   CONTROLS  HEADING on the frame, COLLECTION over six MENU rows (MENU +
 *             0..5), SIGNAL and the value's UNIT over the bar, RAIL, GRAPH,
 *             CLOSING on the bottom frame, and the modal's MODAL_TITLE,
 *             MODAL_LINE and MODAL_BUTTONS.
 *   RIBBON    RIBBON_TITLE and RIBBON_FOOTER.
 *   SCOPE     SCOPE_TITLE on the frame, SCOPE_LINE, and SCOPE_VALUE before
 *             the value. */
typedef enum NtPromptMaterialCaption {
    NT_PROMPT_CAPTION_MARK, NT_PROMPT_CAPTION_TITLE, NT_PROMPT_CAPTION_ABOVE, NT_PROMPT_CAPTION_BELOW,
    NT_PROMPT_CAPTION_FOOTER, NT_PROMPT_CAPTION_HEADING, NT_PROMPT_CAPTION_COLLECTION, NT_PROMPT_CAPTION_MENU,
    NT_PROMPT_CAPTION_SIGNAL = NT_PROMPT_CAPTION_MENU + 6, NT_PROMPT_CAPTION_UNIT, NT_PROMPT_CAPTION_RAIL,
    NT_PROMPT_CAPTION_GRAPH, NT_PROMPT_CAPTION_CLOSING, NT_PROMPT_CAPTION_MODAL_TITLE, NT_PROMPT_CAPTION_MODAL_LINE,
    NT_PROMPT_CAPTION_MODAL_BUTTONS, NT_PROMPT_CAPTION_RIBBON_TITLE, NT_PROMPT_CAPTION_RIBBON_FOOTER,
    NT_PROMPT_CAPTION_SCOPE_TITLE, NT_PROMPT_CAPTION_SCOPE_LINE, NT_PROMPT_CAPTION_SCOPE_VALUE,
    NT_PROMPT_MATERIAL_CAPTIONS
} NtPromptMaterialCaption;

typedef struct NtPromptMaterial NtPromptMaterial;

/* A point of a material's field: the drawn area, the clock in whole
 * milliseconds (zero under reduced motion or with motion off) and the
 * position in 1024ths of a cell from the area's top left. */
typedef struct NtPromptMaterialPoint {
    NtCellSize area;
    uint64_t ms;
    int32_t x, y;
} NtPromptMaterialPoint;
/* A lit star: its glyph (a Unicode scalar), ink and amount in thousandths
 * (8..1000) of the ink over the cell. */
typedef struct NtPromptMaterialStar {
    bool lit;
    uint32_t scalar;
    NtRgba ink;
    int32_t amount;
} NtPromptMaterialStar;

/* Formula hooks. Each replaces the stock formula of the same name (which a
 * hook may call). A failure fails the drawing. */
typedef struct NtPromptMaterialFieldHook {
    NtResult (*color)(void *user, const NtPromptMaterial *material, NtPromptMaterialPoint point, NtRgba *out);
    void *user;
} NtPromptMaterialFieldHook;
typedef struct NtPromptMaterialStarHook {
    NtResult (*star)(void *user, const NtPromptMaterial *material, uint64_t ms, int32_t x, int32_t y,
                     NtPromptMaterialStar *out);
    void *user;
} NtPromptMaterialStarHook;
typedef struct NtPromptMaterialHueHook {
    NtResult (*hue)(void *user, const NtPromptMaterial *material, uint64_t ms, int64_t index, NtRgba *out);
    void *user;
} NtPromptMaterialHueHook;
/* A layout region's cell formula in place of the stock one. */
typedef struct NtPromptMaterialShadeHook { NtCellShade shade; void *context; } NtPromptMaterialShadeHook;

/* The material record. Ranges (nt_prompt_material_valid refuses others):
 *   seed                 any; origin_x, origin_y  within +-1000000 cells
 *   period_ms            1..86400000   phase, angle, base_hue  +-360000 degrees
 *   scale                1..65536 cells one turn of the field spans
 *   aspect               1..100000 thousandths of a column a row counts
 *   wave_amplitude       0..100000     saturation, brightness, grain  0..1000
 *   palette_count        1..8          focus_row  -1 (the middle) ..1000000
 *   row_speed            1..1000000    row_saturation, row_brightness  0..1000
 *   star_density         0..1000       glyph_count  0..32
 *   star_period_ms       1..1000000    star_period_range_ms  0..1000000
 *   star_duty, star_attack, star_floor, star_peak  0..1000
 *   star_palette_count   1..8          hue_step, hue_speed  +-360000
 *   hue_saturation, hue_brightness, text_scrim  0..1000
 *   value                0..1000000    border  rounded, square, double, heavy
 *   text, captions       valid UTF-8 (the document the material opens with,
 *                        and the layout's captions)
 * Colors are read without their alpha. hue_speed turns the hue that many
 * degrees a second; the hue of index i is base_hue + i * hue_step plus
 * that, at hue_saturation and hue_brightness (HSV). The input row's text is
 * foreground over base mixed in at text_scrim; labels use the same scrim.
 * `paint`, when set (and there is no field hook), is the field instead of
 * the effect: any NtPaint, sampled at (x / 1024 + origin_x, y / 1024 +
 * origin_y) on the material clock, so every pixel mode, the stars and the
 * layouts draw over it. Borrowed while drawn. `graph` and `wave`, when
 * set, draw the controls and scope layouts' interference graph and the
 * ribbon's wave in place of nt_prompt_material_graph and _wave. */
struct NtPromptMaterial {
    NtPromptMaterialEffect effect;
    NtPromptMaterialColor color;
    NtPromptMaterialPixels pixels;
    NtPromptMaterialLayout layout;
    uint32_t seed;
    int32_t origin_x, origin_y;
    uint32_t period_ms;
    int32_t phase, angle, scale, aspect, wave_amplitude, base_hue;
    int32_t saturation, brightness, grain;
    NtRgba palette[NT_PROMPT_MATERIAL_COLORS];
    uint32_t palette_count;
    bool bands;
    int32_t focus_row;
    int32_t row_speed, row_saturation, row_brightness;
    bool stars;
    int32_t star_density;
    NtPromptMaterialStarGlyphs star_glyphs;
    uint32_t glyphs[NT_PROMPT_MATERIAL_GLYPHS];
    uint32_t glyph_count;
    uint32_t star_period_ms, star_period_range_ms;
    int32_t star_duty, star_attack, star_floor, star_peak;
    NtRgba star_palette[NT_PROMPT_MATERIAL_COLORS];
    uint32_t star_palette_count;
    NtRgba foreground, base;
    int32_t hue_step, hue_speed, hue_saturation, hue_brightness;
    int32_t text_scrim;
    NtPromptMaterialCursor cursor;
    bool motion;                    /* Animate; false holds every clock at zero. */
    NtBorderStyle border;
    uint32_t selection;             /* The lit menu row, 0..5; others light none. */
    int32_t value;                  /* The live value, thousandths of a bar. */
    bool modal;
    NtByteView text;
    NtByteView captions[NT_PROMPT_MATERIAL_CAPTIONS];
    const NtPaint *paint;
    NtPromptMaterialFieldHook field;
    NtPromptMaterialStarHook star;
    NtPromptMaterialHueHook hue;
    NtPromptMaterialShadeHook graph, wave;
};

typedef struct NtPromptMaterialInfo { const char *name, *description; } NtPromptMaterialInfo;

size_t nt_prompt_material_count(void);
NtResult nt_prompt_material_info(size_t index, NtPromptMaterialInfo *out);
/* The index of a material by name; unknown names are INVALID_ARGUMENT. */
NtResult nt_prompt_material_find(const char *name, size_t *index);
/* The named stock material, complete: change any member before drawing. */
NtResult nt_prompt_material_stock(const char *name, NtPromptMaterial *out);
bool nt_prompt_material_valid(const NtPromptMaterial *material);

/* The stock formulas, whatever the record's hooks: the field's color at a
 * point, a cell's star (lit false for none) and the hue of an index. */
NtResult nt_prompt_material_field(const NtPromptMaterial *material, NtPromptMaterialPoint point, NtRgba *out);
NtResult nt_prompt_material_star(const NtPromptMaterial *material, uint64_t ms, int32_t x, int32_t y,
                                 NtPromptMaterialStar *out);
NtResult nt_prompt_material_hue(const NtPromptMaterial *material, uint64_t ms, int64_t index, NtRgba *out);

/* The NtCellShade drawing a material's field in its pixel mode with its
 * stars, over the shaded region as the area: context is a const
 * NtPromptMaterial, borrowed. Every cell is written opaque. */
NtResult nt_prompt_material_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep);
/* The layouts' stock cell formulas, as cell shades over their region
 * (context a const NtPromptMaterial, borrowed): the braille interference
 * graph, two waves of the material's value as amplitude drawn in 2 x 4
 * dots in the hue of each column pair, and the ribbon's wave, a lower half
 * block a column riding a sine six rows down the region, each in the hue of
 * its column. Cells off the curve are kept. */
NtResult nt_prompt_material_graph(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep);
NtResult nt_prompt_material_wave(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep);

/* ---- A breathing cursor -------------------------------------------------
 *
 * A caret style (NtCaretOptions.style, user a const NtCaretBreath or NULL
 * for the stock record) whose tint breathes: under full motion tint_alpha
 * is base + amplitude * sin(360 * t / period_us degrees) of the caret's
 * clock t, and `still` otherwise. The stock record is base 0.25, amplitude
 * 0.15, a 4.32 s period and 0.4 still. The sine is nt_sin. */
typedef struct NtCaretBreath { double base, amplitude, still; NtTimeUs period_us; } NtCaretBreath;
NtResult nt_caret_breathe(void *user, NtCaretState *caret);

/* ---- The prompt surface -------------------------------------------------
 *
 * A node that draws a material at whatever size it is given: the field and
 * the layout, and, for layouts with one, an input row: a stock prompt
 * (<nocturne/prompt.h>) over the borrowed editor, placed on its row and
 * focusable. The row's options are the material's: one row of scalars
 * showing the text before the caret (the ribbon centred, each character in
 * the next hue), foreground ink over the text scrim, half blocks folding
 * half their ink by truncated thousandths, the cursor, a selection tint
 * of #43637f at 0.8 above the text, typing effects for each pasted
 * character at intensity 0.65, the key map given and a 16 ms repaint.
 * `row`, when set, may change any of them before the row is mounted or set.
 * Everything else the surface paints itself, so a resize lays it out again;
 * it repaints every 16 ms while the material moves. */
typedef struct NtPromptSurfaceOptions {
    NtPromptMaterial material;      /* Copied, text included. */
    NtEditor *editor;               /* Borrowed; required when the layout has an input row. */
    const NtEditorKeyMap *keys;
    NtResult (*row)(void *user, NtPromptOptions *options);
    void *row_user;
} NtPromptSurfaceOptions;

NtResult nt_prompt_surface_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                                 const NtPromptSurfaceOptions *options, NtNodeId *out);
NtResult nt_prompt_surface_set(NtTree *tree, NtNodeId node, const NtPromptSurfaceOptions *options);
/* The input row's prompt node, for drafting, focus and input effects; a
 * zero id when the layout has none. */
NtResult nt_prompt_surface_row(const NtTree *tree, NtNodeId node, NtNodeId *row);

#ifdef __cplusplus
}
#endif
#endif
