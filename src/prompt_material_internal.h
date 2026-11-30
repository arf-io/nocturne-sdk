#ifndef NOCTURNE_PROMPT_MATERIAL_INTERNAL_H
#define NOCTURNE_PROMPT_MATERIAL_INTERNAL_H

#include <nocturne/prompt_material.h>

/* Integer color helpers over 0xRRGGBB, shared by the material and the
 * surface. Mixes and shares are thousandths. */
int32_t nt_pm_clamp(int32_t v, int32_t lo, int32_t hi);
int32_t nt_pm_sin(int64_t phase);                    /* Q1000, 1024 steps a turn. */
uint32_t nt_pm_rgb(int32_t r, int32_t g, int32_t b);
uint32_t nt_pm_mix(uint32_t a, uint32_t b, int32_t p);
uint32_t nt_pm_of(NtRgba c);
NtRgba nt_pm_rgba(uint32_t v);
/* Text and stars replace a half block, folding its two samples. */
uint32_t nt_pm_flat(uint32_t glyph, uint32_t fg, uint32_t bg);
uint32_t nt_pm_scalar(NtByteView glyph);
/* The UTF-8 of a scalar the material draws, from static storage: ASCII,
 * box drawing and block elements, braille and the stars' dots; others are
 * '?'. */
NtByteView nt_pm_glyph(uint32_t scalar);
/* The material clock: whole milliseconds, zero with motion off or reduced. */
uint64_t nt_pm_ms(const NtPromptMaterial *m, NtTimeUs now, NtMotionPolicy motion);
/* The field, star and hue as the record resolves them (hook, paint, stock). */
NtResult nt_pm_field(const NtPromptMaterial *m, NtCellSize area, uint64_t ms, int32_t x, int32_t y, uint32_t *out);
NtResult nt_pm_star(const NtPromptMaterial *m, uint64_t ms, int32_t x, int32_t y, NtPromptMaterialStar *out);
NtResult nt_pm_hue(const NtPromptMaterial *m, uint64_t ms, int64_t index, uint32_t *out);
/* One opaque single-column cell. */
NtShadeCell nt_pm_cell(uint32_t glyph, uint32_t foreground, uint32_t background);
/* Half blocks fold half their ink, mixes truncate to thousandths. */
NtMixOptions nt_pm_mix_rules(void);

#endif
