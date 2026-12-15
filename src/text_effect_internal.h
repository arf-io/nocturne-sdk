#ifndef NOCTURNE_INTERNAL_TEXT_EFFECT_H
#define NOCTURNE_INTERNAL_TEXT_EFFECT_H

#include <nocturne/component.h>
#include <nocturne/text_effect.h>

typedef struct EffectEntry {
    NtClusterView cluster;
    size_t visual, logical, rank;
    uint64_t identity;
    NtTimeUs start, duration;
    double exact_start, exact_span; /* Used when a schedule hook ran. */
    int32_t line_begin, line_end;
    bool tab, hooked;
} EffectEntry;

typedef struct EffectGlyph { NtByteView glyph; uint8_t columns; } EffectGlyph;

typedef struct EffectWork {
    const NtTextEffect *effect;
    NtWidthPolicy width;
    EffectEntry *entries;
    size_t count;
    EffectGlyph *glyphs;
    size_t glyph_count, widths[3];
    NtTimeUs first_start, last_end;
} EffectWork;

NtResult nt_text_effect_prepare(const NtAllocator *allocator, const NtTextLayout *layout,
                                const NtTextEffect *effect, EffectWork *work);
void nt_text_effect_release(const NtAllocator *allocator, EffectWork *work);
/* A nonzero history layer contributes only while its cluster runs. */
NtResult nt_text_effect_sample(const EffectWork *work, const EffectEntry *entry,
                               NtTimeUs elapsed, NtMotionPolicy motion, uint32_t history, NtTextPose *pose);
/* Echo layer n of a visible current pose, before decay. */
NtResult nt_text_effect_echo(const EffectWork *work, const EffectEntry *entry, NtTimeUs elapsed,
                             NtMotionPolicy motion, uint32_t layer, const NtTextPose *current,
                             NtTextPose *pose);
/* The tree time from which a mounted text effect view draws its settled
 * words: the end of its last cluster, and of the trail behind it. */
NtResult nt_text_effect_view_ends_(const NtTree *tree, NtNodeId node, NtTimeUs *out);
/* Rotate hue, and for OVER ink scale both alphas by opacity. */
NtResult nt_text_effect_color(const NtTextEffect *effect, NtCellStyle *color, const NtTextPose *pose,
                              double opacity);

#endif
