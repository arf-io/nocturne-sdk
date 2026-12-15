#ifndef NOCTURNE_TEXT_TRANSITION_H
#define NOCTURNE_TEXT_TRANSITION_H

#include <nocturne/text_effect.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Stock text transitions ------------------------------------------
 *
 * 36 named reveals and hides, each a complete NtTextEffect: a per-cluster
 * schedule, a pose formula (offset, glyph, opacity and hue), trails, ink,
 * rounding and mix rules. Select one by name with a seed and an options
 * record, then paint the effect nt_text_transition_effect returns with
 * nt_text_effect_paint, nt_paint_text_effect or a text effect view. Every
 * formula stays replaceable: wrap nt_text_transition_transform and
 * nt_text_transition_schedule in your own callbacks, or replace the ink
 * with ink_at.
 *
 * Each transition belongs to a profile, which sets its stock parameters
 * and how it is timed:
 *   SCATTERED  clusters start in rank order with a seeded jitter and a
 *              seeded duration variation (at least a tenth of the duration);
 *              no trails; hue steps 10 degrees a code point.
 *   SEQUENCED  clusters start in rank order without jitter; durations vary
 *              by a seeded share; two echo trails; the hue spread is a
 *              per-formula sweep.
 * Stock parameters, SCATTERED / SEQUENCED: duration 1.2 s, stagger 24 / 28
 * ms, jitter 360 / 0 ms, distance 18 / 13 cells, scatter 5 / 8 cells,
 * variation 0.4 / 0.55, wind 1.3 / 2, overshoot 0.2 / 1.2, cycles 3 / 1.5,
 * scramble 24 / 18 Hz, hue spread 10 / 110 degrees, trails 0 / 2. */
typedef enum NtTextTransitionProfile { NT_TEXT_TRANSITION_SCATTERED, NT_TEXT_TRANSITION_SEQUENCED } NtTextTransitionProfile;

/* How poses are placed and drawn.
 *   CANONICAL     offsets relative to each cluster's settled cell, rounded
 *                 half up; sines and cosines from nt_table_sin; ink is the
 *                 options' ink with the pose hue (nt_text_transition_hue);
 *                 flattened ink with the stock mix rules.
 *   SOURCE        CANONICAL, except that glyph-fall and ash-type travel away
 *                 from the settled cell whether they reveal or hide.
 *   REVERSE_SHOW  drawn as CANONICAL.
 *   SOURCE_PAINT  every glyph is stamped at an absolute cell, floored, with
 *                 sines from nt_series_sin; the ink is the hue wheel
 *                 (nt_text_transition_wheel at lightness 0.83, chroma 0.1 and
 *                 hue 13 degrees a code point plus 12 degrees a second of
 *                 start_us + elapsed, plus the pose hue); mix rounding is
 *                 WEIGHTED with HALF_BLOCKS flatten. A SEQUENCED run is laid
 *                 out in one row by columns, wrapping at the screen's columns
 *                 less ten (at least ten) with three rows a wrap, and drawn only
 *                 from row 5 to the eighth row from the screen's bottom; its
 *                 trails are middle dots drawn rising before the glyph. A
 *                 screen with a zero side neither wraps nor clips. The ink
 *                 drifts with the clock, so even a settled run changes hue. */
typedef enum NtTextTransitionModel {
    NT_TEXT_TRANSITION_CANONICAL, NT_TEXT_TRANSITION_SOURCE, NT_TEXT_TRANSITION_REVERSE_SHOW,
    NT_TEXT_TRANSITION_SOURCE_PAINT
} NtTextTransitionModel;

/* The progress easing of the pose formulas. BACK overshoots by the
 * options' overshoot. Zero is SMOOTH. */
typedef enum NtTextTransitionEasing {
    NT_TEXT_TRANSITION_EASE_SMOOTH, NT_TEXT_TRANSITION_EASE_LINEAR, NT_TEXT_TRANSITION_EASE_IN,
    NT_TEXT_TRANSITION_EASE_OUT, NT_TEXT_TRANSITION_EASE_SMOOTHER, NT_TEXT_TRANSITION_EASE_SINE,
    NT_TEXT_TRANSITION_EASE_STEP, NT_TEXT_TRANSITION_EASE_CUBIC, NT_TEXT_TRANSITION_EASE_BACK,
    NT_TEXT_TRANSITION_EASE_BOUNCE
} NtTextTransitionEasing;

/* The members of NtTextTransitionOptions that replace the profile's stock
 * value when their bit is in `set`; zero is a value like any other there. */
typedef enum NtTextTransitionSet {
    NT_TEXT_TRANSITION_SET_DURATION = 1u << 0, NT_TEXT_TRANSITION_SET_STAGGER = 1u << 1,
    NT_TEXT_TRANSITION_SET_JITTER = 1u << 2, NT_TEXT_TRANSITION_SET_DISTANCE = 1u << 3,
    NT_TEXT_TRANSITION_SET_SCATTER = 1u << 4, NT_TEXT_TRANSITION_SET_VARIATION = 1u << 5,
    NT_TEXT_TRANSITION_SET_WIND = 1u << 6, NT_TEXT_TRANSITION_SET_OVERSHOOT = 1u << 7,
    NT_TEXT_TRANSITION_SET_CYCLES = 1u << 8, NT_TEXT_TRANSITION_SET_SCRAMBLE = 1u << 9,
    NT_TEXT_TRANSITION_SET_HUE_SPREAD = 1u << 10, NT_TEXT_TRANSITION_SET_TRAILS = 1u << 11
} NtTextTransitionSet;

/* What a replacement ink receives. color and alpha arrive holding the
 * stock ink of the model, which the callback may keep or replace. */
typedef struct NtTextTransitionInkSample {
    size_t index;                   /* Code point index; a newline takes one. */
    NtTimeUs now_us;                /* start_us plus the paint's elapsed time. */
    double hue_degrees;             /* The pose hue. */
    bool trail;                     /* A SOURCE_PAINT trail glyph. */
    NtTextTransitionModel model;
} NtTextTransitionInkSample;
typedef NtResult (*NtTextTransitionInk)(void *user, const NtTextTransitionInkSample *sample, NtRgba *color, double *alpha);

/* A zero record is the transition's stock. Ranges (out of range or not
 * finite is refused):
 *   duration_us, delay_us   0..60 s        stagger_us, jitter_us  0..10 s
 *   distance                0..100 cells   scatter                0..120 cells
 *   variation               0..2           wind                   -100..100
 *   overshoot               0..3           cycles                 0..50
 *   scramble_hz             0..120         hue_spread             -360..360
 *   trail_length            0..8           batch                  0..128 (zero: 1)
 * alphabet is UTF-8 of 1 to 256 scalars that scrambles and flipboards
 * cycle through (empty: space, A-Z and 0-9). position and width are the
 * layout's origin and column bound (zero width: 100): the layout wraps at
 * width, and formulas that sweep across the run measure it. screen is the
 * frame SOURCE_PAINT wraps and clips by. hide plays the transition out.
 * reverse_order and random_order change the rank clusters start in (a
 * seeded shuffle for random). local holds every cluster settled and
 * visible, even while hiding; under the CANONICAL models echo trails still
 * draw while a cluster runs. ink is the material color (zero alpha: #71c2bc). ink_at, when
 * set, replaces the ink of every pose, with ink_user. */
typedef struct NtTextTransitionOptions {
    uint32_t set;                   /* NtTextTransitionSet bits. */
    NtTimeUs duration_us, stagger_us, jitter_us, delay_us;
    double distance, scatter, variation, wind, overshoot, cycles, scramble_hz, hue_spread;
    uint32_t trail_length, batch;
    NtTextTransitionEasing easing;
    NtByteView alphabet;
    bool hide, reverse_order, random_order, local;
    NtTextTransitionModel model;
    NtCellPoint position;
    uint32_t width;
    NtCellSize screen;
    NtTimeUs start_us;              /* Clock of the ink: SOURCE_PAINT's hue drift and ink_at's now_us. */
    NtRgba ink;
    NtTextTransitionInk ink_at;
    void *ink_user;
} NtTextTransitionOptions;

typedef struct NtTextTransitionInfo {
    const char *name, *description;
    NtTextTransitionProfile profile;
    bool trails;                    /* Draws echo trails when trail_length is nonzero. */
    bool source_travel;             /* The SOURCE model changes it. */
} NtTextTransitionInfo;

/* The transitions in a fixed order; index is below the count. */
size_t nt_text_transition_count(void);
NtResult nt_text_transition_info(size_t index, NtTextTransitionInfo *out);
/* The index of a transition by name; unknown names are INVALID_ARGUMENT. */
NtResult nt_text_transition_find(const char *name, size_t *index);

typedef struct NtTextTransition NtTextTransition;
/* One run of a transition over a text (UTF-8, at most 65536 code points),
 * which must be the text of the layout it paints. Options are copied, the
 * alphabet included; NULL options are stock. A cluster is drawn whole. The
 * marks and letters that stand in for it are as wide as it is: a wide
 * cluster takes the alphabet's wide entries, or shows itself where there
 * are none, and leaves no trail of dots. */
NtResult nt_text_transition_create(const NtAllocator *allocator, const char *name, uint32_t seed, NtByteView text,
                                   const NtTextTransitionOptions *options, NtTextTransition **out);
void nt_text_transition_destroy(NtTextTransition *transition);
/* The effect to paint: visibility, seed, trails, the transform and the
 * schedule hook with the transition as context, transform_all, flattened
 * ink, rounding and mix rules. The transition must outlive every paint of
 * it, and one transition must not be painted by two threads at once. */
NtResult nt_text_transition_effect(NtTextTransition *transition, NtTextEffect *effect);
/* The transition's own callbacks, to wrap: context is the transition. */
NtResult nt_text_transition_transform(void *context, const NtTextEffectSample *sample, NtTextPose *pose);
NtResult nt_text_transition_schedule(void *context, const NtTextEffectSample *sample, NtTextSlot *slot);

/* The CANONICAL hue: rotate OKLab a/b by degrees (nt_table_sin), reduce
 * chroma into sRGB and quantize in linear light. Zero degrees returns the
 * color unchanged. */
NtResult nt_text_transition_hue(NtRgba color, double degrees, NtRgba *out);
/* The SOURCE_PAINT hue wheel: OKLCH with hue rounded to a whole degree,
 * lightness to thousandths and chroma to ten-thousandths, converted in
 * fixed point with chroma reduced into sRGB. lightness is in [0, 1],
 * chroma in [0, 0.4] and the hue finite. */
NtResult nt_text_transition_wheel(double lightness, double chroma, double hue_degrees, NtRgba *out);

#ifdef __cplusplus
}
#endif
#endif
