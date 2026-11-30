#ifndef NOCTURNE_SKY_H
#define NOCTURNE_SKY_H

#include <nocturne/backdrop.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Skies (spatial library) ---------------------------------------------
 *
 * Six environment fields to draw behind a scene, each optionally under one
 * of two starfields, as backdrop layers (<nocturne/backdrop.h>). Select a
 * field by name with an options record; nt_sky_layers fills the layers for
 * nt_backdrop_render, nt_backdrop_mount, a layer view's backdrop or any other
 * consumer of backdrop layers. Every formula is a public callback whose user
 * is the sky, so a caller may replace any one of them in the layers it is
 * given, or assemble its own layers from them.
 *
 * The fields, over the 2 x 4 sample grid of the screen (x, y in samples) at
 * t seconds, with table sines in degrees (nt_table_sin) and Newton roots:
 *   solid     the background everywhere
 *   linear    x * 0.004 + t * 0.055: a slow horizontal sweep
 *   plasma    a quarter of four sines across x, y, the diagonal and rings
 *             around sample (180, 80), each drifting at its own rate
 *   wave      sin(0.8 x + 19 t) + sin(1.5 y + 0.5 x - 11 t)
 *   caustic   sin(2 x + 12 t) sin(2.6 y - 14 t) + sin(1.7 (x + y))
 *   contours  rings around the top-left corner drifting outward,
 *             0.02 |(x, y)| + 0.06 t
 * A value p reads entry floor(p * 63 + 128) mod 256 of a palette rebuilt for
 * each time: OKLCH lightness 0.32 + 0.13 sin(entry * 360 / 256), chroma 0.05
 * and hue 220 + 1.1 per entry + 4 a second, mixed 0.42 over the background.
 * Cells reduce by `sampling`; with braille or hybrid sampling a cell's
 * samples are dots when their luminance (0.3 R + 0.59 G + 0.11 B) exceeds the
 * cell's mean by one, and a cell has dots only when the samples' absolute
 * deviations from that mean add up to more than 12.
 *
 * The starfields:
 *   STUDY   a lattice of 50-unit cells around the camera, 1 + star_count / 125
 *           stars a cell, within star_far, drawn as braille dot fragments
 *           (owner 0x10000000, detail, priority 2). A star's color is OKLCH
 *           lightness 0.73 to 0.89, chroma 0.02 and hue 40 to 310 by its
 *           hashed luminance and hue; its exposure is 1 / (0.65 + d^2 / 1800)
 *           within [0.12, 1] at distance d, eased out over the outer fifth of
 *           the radius and the nearest 1.5 units; it twinkles by 17% at 40
 *           degrees a second from its own phase, and a nearly fully exposed
 *           star lights the sample to its right at a fifth. Stars project as
 *           nt_weather_view_project does (table sine) over the viewport,
 *           truncated to whole samples.
 *   SOURCE  a lattice of 80-unit cells within `radius`, `density` stars a
 *           cell, mirrored into -Z, drawn as glyphs on cells: a star of
 *           luminance l at distance d has alpha (1 - e^(-l exposure / (16 +
 *           d^2))) under a smoothstep fade over the outer 28% of the radius,
 *           skipped below 0.008; it is U+22C6 nearer than 18 units, U+2219
 *           nearer than 55 and U+00B7 beyond, in the ink wheel of
 *           nt_text_transition_wheel at text_lightness and text_chroma by its
 *           hue. With trail_ms the star streaks at half its alpha toward
 *           where the view's previous camera saw it, at most 30 cells; the
 *           view needs a previous camera (has_previous, or a flight with
 *           exposure_us).
 * The two looks are formulas of their own rather than NtStarStyle data: the
 * study star's color comes from its own luminance and hue in OKLCH and its
 * halo is a second mark at a threshold, and the source star's exposure law
 * and distance-chosen glyph are not a fade toward the radius. */
typedef enum NtSkyStars { NT_SKY_NO_STARS, NT_SKY_STUDY_STARS, NT_SKY_SOURCE_STARS } NtSkyStars;

/* The members of NtSkyOptions that replace the stock value when their bit
 * is in `set`; zero is a value like any other there. */
typedef enum NtSkySet {
    NT_SKY_SET_BACKGROUND = 1u << 0, NT_SKY_SET_SAMPLING = 1u << 1, NT_SKY_SET_SEED = 1u << 2,
    NT_SKY_SET_STAR_COUNT = 1u << 3, NT_SKY_SET_STAR_FAR = 1u << 4, NT_SKY_SET_DENSITY = 1u << 5,
    NT_SKY_SET_RADIUS = 1u << 6, NT_SKY_SET_EXPOSURE = 1u << 7, NT_SKY_SET_TRAIL = 1u << 8,
    NT_SKY_SET_TEXT_LIGHTNESS = 1u << 9, NT_SKY_SET_TEXT_CHROMA = 1u << 10
} NtSkySet;

/* A zero record is the field alone, stock. Stock values and ranges (out of
 * range or not finite is refused):
 *   background      #111018 (read without its alpha)
 *   sampling        hybrid; any NtSamplingMode
 *   stars           none, study or source
 *   seed            2030; any
 * The study starfield:
 *   star_count      150, 0..1000000: stars a lattice cell is 1 + star_count / 125
 *   star_far        150, 1..100000 world units
 *   viewport        the cells the stars project over; zero is the view's
 *                   columns and its rows less four (at least one)
 * The source starfield:
 *   density         9, 1..1024 stars a lattice cell
 *   radius          280, 1..100000 world units
 *   exposure        6500, 0..1e9
 *   trail_ms        100, 0..10000; zero draws no trails
 *   text_lightness  0.83, 0..1     text_chroma  0.1, 0..0.4 */
typedef struct NtSkyOptions {
    uint32_t set;                   /* NtSkySet bits. */
    NtRgba background;
    NtSamplingMode sampling;
    NtSkyStars stars;
    uint32_t seed;
    uint32_t star_count;
    double star_far;
    NtCellSize viewport;
    uint32_t density;
    double radius, exposure, trail_ms, text_lightness, text_chroma;
} NtSkyOptions;

typedef struct NtSkyInfo { const char *name, *description; } NtSkyInfo;

size_t nt_sky_count(void);
NtResult nt_sky_info(size_t index, NtSkyInfo *out);
/* The index of a field by name; unknown names are INVALID_ARGUMENT. */
NtResult nt_sky_find(const char *name, size_t *index);

typedef struct NtSky NtSky;
/* NULL options are stock. */
NtResult nt_sky_create(const NtAllocator *allocator, const char *name, const NtSkyOptions *options, NtSky **out);
void nt_sky_destroy(NtSky *sky);

/* The sky's layers: its field (SAMPLES grid, sRGB average), then its
 * starfield when it has one; count receives how many. The layers borrow
 * the sky, which must outlive them. The field keeps a palette for the last
 * time drawn, so one sky is drawn by one thread at a time. */
enum { NT_SKY_LAYERS = 2 };
NtResult nt_sky_layers(NtSky *sky, NtBackdropLayer layers[NT_SKY_LAYERS], size_t *count);

/* The formulas. user is the NtSky. */
NtResult nt_sky_field_scalar(void *user, const NtBackdropView *view, NtBackdropSample sample, double *out);
NtResult nt_sky_field_color(void *user, const NtBackdropView *view, double scalar, NtRgba *out);
NtResult nt_sky_field_contrast(void *user, const NtRgba pixels[8], unsigned *dots);
NtResult nt_sky_study_star(void *user, const NtBackdropView *view, int32_t cell_x, int32_t cell_y, int32_t cell_z,
                           uint32_t index, NtStar *out);
NtResult nt_sky_study_look(void *user, const NtBackdropView *view, const NtStar *star, double distance, double depth,
                           NtStarLook *out);
NtResult nt_sky_study_project(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world,
                              bool *visible, double *x, double *y, double *depth);
NtResult nt_sky_source_star(void *user, const NtBackdropView *view, int32_t cell_x, int32_t cell_y, int32_t cell_z,
                            uint32_t index, NtStar *out);
NtResult nt_sky_source_look(void *user, const NtBackdropView *view, const NtStar *star, double distance, double depth,
                            NtStarLook *out);

#ifdef __cplusplus
}
#endif
#endif
