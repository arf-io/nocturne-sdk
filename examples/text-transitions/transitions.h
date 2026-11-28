#ifndef TEXT_TRANSITIONS_H
#define TEXT_TRANSITIONS_H

/* The 36 named transitions as data and formulas: each run's parameters,
 * its schedule hook and its transform. Shared by the text-transitions
 * example and the scene-json runner, which registers them by name. */
#include <nocturne/text_effect.h>

#include <stdint.h>

#define MAX_TEXT 2048            /* The old engine's NR_MAX_TEXT. */

typedef struct Identity { const char *name; int profile, algorithm; } Identity;

typedef struct Glyph { char bytes[4]; uint8_t count; } Glyph;

struct Run;
/* A run's material ink: the color of code point index at absolute time
 * now_us with the pose hue in degrees, and its alpha. trail is set for a
 * source-paint trail glyph, whose material hue has no time term. NULL uses
 * the example's own: the material palette with the hue shift (canonical),
 * or the source text wheel at lightness .83, chroma .1 (source paint). */
typedef NtResult (*TtInk)(void *user, const struct Run *q, int index, int64_t now_us, int trail, double hue,
                          NtRgba *color, double *alpha);

/* Phase models: the canonical one, the source phase of glyph-fall and
 * ash-type, reverse-show (drawn as canonical) and source paint. */
enum { TT_CANONICAL, TT_SOURCE, TT_REVERSE_SHOW, TT_SOURCE_PAINT };

typedef struct Run {
    const Identity *identity;
    char text[MAX_TEXT * 4 + 1];
    size_t bytes;
    uint32_t points[MAX_TEXT];      /* Code points; '\n' takes an index. */
    int count, rank[MAX_TEXT];
    int point_at_byte[MAX_TEXT * 4 + 1];
    int x, y, width, material, easing, batch, trail_length, hide, reverse, random_order;
    uint32_t seed;
    uint64_t duration_us, stagger_us, jitter_us, delay_us;
    double distance, scatter, variation, wind, overshoot, cycles, scramble_hz, hue_spread;
    NtRgba ink;                     /* Material color. */
    Glyph alphabet[256];
    uint32_t alphabet_points[256];
    int alphabet_count;
    int phase_model, local;
    int screen_columns, screen_rows; /* The old screen: source paint's wrap and clip. */
    int64_t start_us;               /* Absolute time the run started: the ink clocks. */
    TtInk ink_fn;
    void *ink_user;
    int column[MAX_TEXT], row[MAX_TEXT]; /* The old layout of each code point. */
    Glyph shown[MAX_TEXT];          /* Source paint: each code point's glyph while painting. */
} Run;

/* The old default materials, by the run's material index. */
extern const uint32_t tt_palette[4];

Glyph tt_encode(uint32_t c);
int tt_decode(const char *s, size_t n, uint32_t *out, int capacity);
void tt_build_sine_table(void);
const Identity *tt_find_identity(const char *name);
/* Identity defaults with a seed, then old parameters by name. */
void tt_defaults(Run *q, const Identity *identity, uint32_t seed);
int tt_set_param(Run *q, const char *key, const char *value);
/* The old hue shift of a color by the table angle (nrHueShift). */
NtRgba tt_hue_shift(NtRgba color, double degrees);
/* Indices and ranks; call after the text and parameters are final. */
void tt_prepare(Run *q);
NtResult tt_schedule(void *context, const NtTextEffectSample *sample, NtTextSlot *slot);
NtResult tt_transform(void *context, const NtTextEffectSample *sample, NtTextPose *pose);
/* The effect record a run paints with: trails, ink, rounding and mix rules
 * of its phase model, with tt_transform and tt_schedule. */
NtTextEffect tt_effect(Run *q);
/* The old source-paint sine and cosine of an angle in radians (series). */
double tt_source_sin(double radians);
double tt_source_cos(double radians);

#endif
