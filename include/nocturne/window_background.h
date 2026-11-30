#ifndef NOCTURNE_WINDOW_BACKGROUND_H
#define NOCTURNE_WINDOW_BACKGROUND_H

#include <nocturne/shade.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- The window palette -------------------------------------------------
 *
 * A ramp of 2048 colors spread over up to 32 stops in OKLCH, at a locked
 * lightness and capped chroma, dimmed toward the background, plus a 360-step
 * ink wheel of text colors. Backgrounds, glass and window contents read it;
 * it is a plain record, so a caller may index the ramp itself.
 *
 * Each stop's hue blends toward the next over its share of the ramp (its
 * weight over the total), feathered by a smoothstep; a stop with chroma
 * below 0.005 takes its neighbour's hue. A ramp entry is OKLCH lightness
 * background + (lightness - background) * brightness (lightness the locked
 * value, or the stops' own blended), chroma min(blended + 0.025, chroma) *
 * brightness and the blended hue plus hue_offset, converted in fixed point
 * (thousandths of lightness, ten-thousandths of chroma, thousandths of a
 * degree) with chroma reduced into sRGB. The wheel holds the text lightness
 * and chroma at every whole degree. */
enum { NT_WINDOW_PALETTE_STOPS = 32, NT_WINDOW_PALETTE_RAMP = 2048, NT_WINDOW_PALETTE_WHEEL = 360 };

/* The members of NtWindowPaletteOptions that replace the stock value when
 * their bit is in `set`; zero is a value like any other there. */
typedef enum NtWindowPaletteSet {
    NT_WINDOW_PALETTE_SET_BACKGROUND = 1u << 0, NT_WINDOW_PALETTE_SET_INK = 1u << 1,
    NT_WINDOW_PALETTE_SET_LOCK_LIGHTNESS = 1u << 2, NT_WINDOW_PALETTE_SET_LIGHTNESS = 1u << 3,
    NT_WINDOW_PALETTE_SET_CHROMA = 1u << 4, NT_WINDOW_PALETTE_SET_BRIGHTNESS = 1u << 5,
    NT_WINDOW_PALETTE_SET_FEATHER = 1u << 6, NT_WINDOW_PALETTE_SET_TEXT_LIGHTNESS = 1u << 7,
    NT_WINDOW_PALETTE_SET_TEXT_CHROMA = 1u << 8
} NtWindowPaletteSet;

/* A zero record is the stock palette. Stock values and ranges (out of range
 * or not finite is refused):
 *   colors          0 to 32 stops (none: #647795 #af88bb #69a9a5 #b89477 #73709f)
 *   weights         one a stop, each above 0 and up to 1000 (fewer: 1 each)
 *   background      #101319; the paper backgrounds draw on
 *   ink             #dfd8cc
 *   lock_lightness  true          lightness       0.62, 0..1
 *   chroma          0.14, 0..0.4  brightness      0.28, 0..1
 *   hue_offset      0, -3600..3600 degrees        feather    1, 0..1
 *   text_lightness  0.83, 0..1    text_chroma     0.1, 0..0.4
 * Colors are read without their alpha. */
typedef struct NtWindowPaletteOptions {
    uint32_t set;                   /* NtWindowPaletteSet bits. */
    const NtRgba *colors;
    size_t color_count;
    const double *weights;
    size_t weight_count;
    NtRgba background, ink;
    bool lock_lightness;
    double lightness, chroma, brightness, hue_offset, feather, text_lightness, text_chroma;
} NtWindowPaletteOptions;

typedef struct NtWindowPalette {
    NtRgba ramp[NT_WINDOW_PALETTE_RAMP];
    NtRgba wheel[NT_WINDOW_PALETTE_WHEEL];
    double stop_total;              /* The weights' sum: one turn of the ramp. */
    NtRgba background, ink;
} NtWindowPalette;

/* Build a palette; NULL options are stock. */
NtResult nt_window_palette_prepare(const NtWindowPaletteOptions *options, NtWindowPalette *out);
/* The ramp at a phase: phase / stop_total turns, wrapping, as 2048 steps.
 * The phase is finite and phase / stop_total below 2^53 in magnitude. */
NtResult nt_window_palette_color_at(const NtWindowPalette *palette, double phase, NtRgba *out);
/* The wheel at a hue in degrees, rounded half up to a whole degree. */
NtResult nt_window_palette_ink(const NtWindowPalette *palette, double hue_degrees, NtRgba *out);

/* ---- Window backgrounds -------------------------------------------------
 *
 * 15 animated fields for a window workspace, each a scalar over the screen
 * turned by two axes and drifting with time, looked up in a palette's ramp
 * and drawn at cell, half-block or braille resolution, with a hashed few
 * cells twinkling as stars in the palette's inks. Select one by name with
 * an options record; draw it with nt_window_background_shade as any cell
 * shade (a panel's background, nt_surface_shade, nt_paint_shade or a shade
 * view), on the clock the shade is given. `warp` draws the field without
 * stars; <nocturne/window_background_warp.h> (spatial library) flies a
 * starfield over it.
 *
 * The field at a cell's subcell (nx, ny in [0,1] of the area) and time t in
 * seconds (whole milliseconds of the clock): pivot by (pivot_x, pivot_y),
 * rotate by gradient_angle + t * rotation_speed degrees, tilt the second
 * axis by axis_pitch + t * second_axis_speed, take the style's scalar p, and
 * look up (p + t * gradient_speed + gradient_phase) / gradient_screens in
 * the ramp. Sines are nt_series_sin, or nt_sin in the observatory variant. */
typedef enum NtWindowBackgroundSampling {
    NT_WINDOW_BACKGROUND_HALF, NT_WINDOW_BACKGROUND_VERTICAL, NT_WINDOW_BACKGROUND_BRAILLE, NT_WINDOW_BACKGROUND_CELL
} NtWindowBackgroundSampling;

typedef enum NtWindowBackgroundStars { NT_WINDOW_BACKGROUND_TWINKLE, NT_WINDOW_BACKGROUND_NO_STARS } NtWindowBackgroundStars;

typedef enum NtWindowBackgroundSet {
    NT_WINDOW_BACKGROUND_SET_SCREENS = 1u << 0, NT_WINDOW_BACKGROUND_SET_ANGLE = 1u << 1,
    NT_WINDOW_BACKGROUND_SET_SPEED = 1u << 2, NT_WINDOW_BACKGROUND_SET_PIVOT_X = 1u << 3,
    NT_WINDOW_BACKGROUND_SET_PIVOT_Y = 1u << 4, NT_WINDOW_BACKGROUND_SET_AXIS_PITCH = 1u << 5,
    NT_WINDOW_BACKGROUND_SET_ROTATION = 1u << 6, NT_WINDOW_BACKGROUND_SET_SECOND_AXIS = 1u << 7,
    NT_WINDOW_BACKGROUND_SET_STAR_DENSITY = 1u << 8
} NtWindowBackgroundSet;

/* Which sine the field and the twinkle use, how bright a star peaks and which
 * starfield the warp flies (<nocturne/window_background_warp.h>):
 *   WORKSPACE    nt_series_sin and nt_series_cos; stars peak at 0.7; the
 *                workspace flight.
 *   OBSERVATORY  nt_sin and nt_cos; stars peak at 0.65; the observatory
 *                flight. */
typedef enum NtWindowBackgroundVariant { NT_WINDOW_BACKGROUND_WORKSPACE, NT_WINDOW_BACKGROUND_OBSERVATORY } NtWindowBackgroundVariant;

/* The foreground of a blank cell under CELL sampling: the palette's ink, or
 * the cell's own background. */
typedef enum NtWindowBackgroundCellInk { NT_WINDOW_BACKGROUND_CELL_INK, NT_WINDOW_BACKGROUND_CELL_MATCH } NtWindowBackgroundCellInk;

/* A zero record is the stock: half-block sampling of the stock palette with
 * twinkling stars, the workspace variant. Stock values and ranges (out of
 * range or not finite is refused):
 *   gradient_screens   0.75, 0.01..100  screens one turn of the ramp spans
 *   gradient_angle     -18, degrees     gradient_speed  0.06, -100..100
 *   gradient_phase     0                pivot_x, pivot_y  0.5, -10..10
 *   axis_pitch         20, degrees      rotation_speed  4 degrees a second
 *   second_axis_speed  2 degrees a second
 *   star_density       0.035, 0..1      the share of cells that twinkle
 * Angles and speeds are finite within +-1e6. palette, when set, is copied
 * (NULL is the stock palette); its background is the paper and its ink the
 * ink of braille dots. A star cell takes a glyph of twelve (dots, middle
 * dots, braille), its own period of 2.6 to 8.4 s, and the palette ink at
 * its hashed hue at most 0.7 over the color the cell reads as. */
typedef struct NtWindowBackgroundOptions {
    uint32_t set;                   /* NtWindowBackgroundSet bits. */
    NtWindowBackgroundSampling sampling;
    NtWindowBackgroundStars stars;
    double gradient_screens, gradient_angle, gradient_speed, gradient_phase, pivot_x, pivot_y, axis_pitch;
    double rotation_speed, second_axis_speed, star_density;
    const NtWindowPalette *palette;
    NtWindowBackgroundVariant variant;
    NtWindowBackgroundCellInk cell_ink;
} NtWindowBackgroundOptions;

typedef struct NtWindowBackgroundInfo { const char *name, *description; } NtWindowBackgroundInfo;

size_t nt_window_background_count(void);
NtResult nt_window_background_info(size_t index, NtWindowBackgroundInfo *out);
NtResult nt_window_background_find(const char *name, size_t *index);

typedef struct NtWindowBackground NtWindowBackground;
NtResult nt_window_background_create(const NtAllocator *allocator, const char *name, const NtWindowBackgroundOptions *options,
                                     NtWindowBackground **out);
void nt_window_background_destroy(NtWindowBackground *background);
/* The palette the background draws with. */
const NtWindowPalette *nt_window_background_palette(const NtWindowBackground *background);
/* The ramp phase of the field at (nx, ny) at a time. */
NtResult nt_window_background_field(const NtWindowBackground *background, double nx, double ny, NtTimeUs time, double *out);
/* The NtCellShade drawing the background: context is the background, the
 * clock the sample's. It writes the background's scratch, so one background
 * is drawn by one thread at a time. */
NtResult nt_window_background_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep);

/* ---- Glass ----------------------------------------------------------------
 *
 * A translucent pane over what lies beneath, with a line of text on each of
 * its first four rows: the background mixes toward color by alpha (half
 * blocks and braille tint their ink as well), the cell is flattened to the
 * color it reads as, and the text, indented by indent columns on each side,
 * is drawn in its row's ink. Mixes are a + (b - a) * t, rounded to nearest.
 * Lines are ASCII; the record and its lines are borrowed while drawn. */
typedef struct NtWindowGlass {
    NtRgba color;
    double alpha;                   /* 0..1 */
    NtByteView lines[4];
    NtRgba ink[4];
    int32_t indent;
} NtWindowGlass;
/* The NtCellShade drawing glass: context is a const NtWindowGlass. */
NtResult nt_window_glass_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep);

#ifdef __cplusplus
}
#endif
#endif
