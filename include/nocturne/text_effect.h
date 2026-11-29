#ifndef NOCTURNE_TEXT_EFFECT_H
#define NOCTURNE_TEXT_EFFECT_H

#include <nocturne/color.h>
#include <nocturne/mix.h>
#include <nocturne/motion.h>
#include <nocturne/paint.h>
#include <nocturne/text_paint.h>
#include <nocturne/timeline.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum NtTextEffectOrder {
    NT_TEXT_EFFECT_LOGICAL, NT_TEXT_EFFECT_REVERSE_LOGICAL,
    NT_TEXT_EFFECT_VISUAL, NT_TEXT_EFFECT_REVERSE_VISUAL
} NtTextEffectOrder;

typedef enum NtTextVisibility { NT_TEXT_REVEAL, NT_TEXT_HIDE, NT_TEXT_VISIBLE } NtTextVisibility;
typedef enum NtTextGlyphEffectKind {
    NT_TEXT_ORIGINAL_GLYPHS, NT_TEXT_SCRAMBLE, NT_TEXT_FLIPBOARD
} NtTextGlyphEffectKind;

typedef struct NtTextGlyphEffect {
    NtTextGlyphEffectKind kind;
    const NtByteView *alphabet;
    size_t count;
    NtTimeUs interval_us;
    uint32_t rotations;          /* Flipboard with zero rotations uses interval steps. */
} NtTextGlyphEffect;

typedef enum NtTextTrailMode { NT_TEXT_TRAIL_HISTORY, NT_TEXT_TRAIL_ECHO, NT_TEXT_TRAIL_ECHO_RISING } NtTextTrailMode;

/* History layer n samples the effect n * spacing_us earlier, in a pass
 * before the current one. Echo layer n is drawn at the current time just
 * before its own cluster, from count down to one, with spacing_us zero,
 * and only while the current pose is visible. ECHO_RISING draws the echo
 * layers from one up to count, whatever the current pose's opacity: the
 * transform alone decides each layer's visibility. */
typedef struct NtTextTrails {
    uint32_t count;
    NtTimeUs spacing_us;
    double decay;                /* Layer n uses opacity decay raised to n. */
    NtTextTrailMode mode;
} NtTextTrails;

/* Hue rotation of the painted foreground: HSL, or a rotation of the OKLab
 * a/b plane with lightness clamped and chroma reduced into sRGB. */
typedef enum NtTextHue { NT_TEXT_HUE_HSL, NT_TEXT_HUE_OKLAB } NtTextHue;
/* OVER composites ink over the cell's ink in linear light with byte
 * quantized opacity. FLATTEN writes opaque ink mixed from the color the
 * cell beneath flattens to, by the effect's mix rules (<nocturne/mix.h>;
 * stock: COVERAGE and ROUND_NEAREST): any positive opacity replaces the
 * glyph, the background becomes that color mixed toward the pose's
 * background, and the ink that color mixed toward the pose's foreground.
 * A cell beneath holding a wide glyph flattens to its background. */
typedef enum NtTextInk { NT_TEXT_INK_OVER, NT_TEXT_INK_FLATTEN } NtTextInk;
/* NEAREST rounds the offset half away from zero before adding the cell.
 * HALF_UP and FLOOR round the absolute frame coordinate. */
typedef enum NtTextRounding {
    NT_TEXT_ROUND_NEAREST, NT_TEXT_ROUND_HALF_UP, NT_TEXT_ROUND_FLOOR
} NtTextRounding;

typedef struct NtTextPose {
    NtByteView glyph;
    NtPoint offset;             /* Cell displacement before rounding. */
    double opacity, hue_degrees;
    bool recolor;               /* Paint color instead of the sampled style. */
    NtCellStyle color;          /* Foreground and background before hue and opacity. */
    /* offset is the cluster's place in the painted view's own cells (its
     * origin is 0, 0), not a displacement from the settled cell. */
    bool placed;
    /* FLATTEN ink: write even at zero opacity; the glyph replaces the
     * cell's and its ink is the color the cell flattened to. */
    bool stamp;
} NtTextPose;

typedef struct NtTextEffectSample {
    NtClusterView cluster;
    size_t visual_index, logical_index, rank, count;
    int32_t line_begin, line_end; /* Visual row extent, end exclusive. */
    NtTimeUs elapsed_us, local_us, duration_us;
    double progress, travel;     /* Increasing clock progress, and distance from the settled pose. */
    uint64_t seed, identity;
    NtPhase phase;               /* Reduced motion reports a finished cluster. */
    double start_us, span_us;    /* The cluster slot, unquantized. */
    double age_us;               /* Evaluation time minus start_us, signed and unquantized. */
    uint32_t trail;              /* Zero for the current pose, n for trail layer n. */
    NtMotionPolicy motion;       /* The paint's motion policy. */
} NtTextEffectSample;

typedef struct NtTextSlot { double start_us, duration_us; } NtTextSlot;
/* Called once per cluster before painting. The slot arrives holding the
 * stock schedule, including delay_us; the hook may replace it with finite
 * nonnegative values. Clock fields of the sample are zero. */
typedef NtResult (*NtTextSchedule)(void *context, const NtTextEffectSample *sample, NtTextSlot *slot);

/* Called for running clusters, including trail samples, or for every
 * cluster in every phase when transform_all is set. The callback may
 * combine arbitrary transformations. Input and output glyph bytes are
 * borrowed until painting returns. Keep both frames and inputs stable. */
typedef NtResult (*NtTextTransform)(void *context, const NtTextEffectSample *sample, NtTextPose *pose);

typedef struct NtTextEffect {
    NtTimeUs delay_us, duration_us;
    NtTrackSchedule schedule;
    NtTextEffectOrder order;
    NtTextVisibility visibility;
    NtEasing opacity_easing;
    NtTextGlyphEffect glyphs;
    uint64_t seed;
    NtTextTrails trails;
    NtTextTransform transform;
    void *context;               /* Passed to transform and schedule_hook. */
    NtTextSchedule schedule_hook;
    bool transform_all;
    NtTextHue hue;
    NtQuantize quantize;         /* Quantization of a hue-rotated foreground. */
    NtTextInk ink;
    NtTextRounding rounding;
    NtMixRules mix;              /* The flatten and mix of FLATTEN ink. */
} NtTextEffect;

typedef struct NtTextMotion {
    NtPoint travel, orbit;
    double phase_turns, cycles, rank_turns, hue_degrees;
    NtEasing easing;
    bool seeded_phase;
} NtTextMotion;

/* Add phase-driven travel, elliptical motion and hue to a pose.
 * Offsets and hue are weighted by eased travel. */
NtResult nt_text_pose_motion(const NtTextEffectSample *sample, const NtTextMotion *motion, NtTextPose *pose);
/* Add independent signed cell offsets sampled from the cluster's seeded clock.
 * Each nonnegative extent is scaled by sample.travel. */
NtResult nt_text_pose_noise(const NtTextEffectSample *sample, NtPoint extent,
                            NtTimeUs interval_us, bool smooth, NtTextPose *pose);

/* Apply an effect to an immutable layout at options->elapsed_us. The
 * destination publishes atomically. Reduced motion settles the target. */
NtResult nt_text_effect_paint(const NtSurfaceView *view, NtCellPoint position,
                              const NtTextLayout *layout, const NtTextPaintOptions *options,
                              const NtTextEffect *effect);

/* Effect placement is component-local. Uses the mounted node's owner. */
NtResult nt_paint_text_effect(NtPaintContext *paint, NtCellPoint position,
                              const NtTextLayout *layout, const NtTextPaintOptions *options,
                              const NtTextEffect *effect);

#ifdef __cplusplus
}
#endif
#endif
